// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/completion.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/list.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/gunyah.h>
#include <linux/gunyah/gh_errno.h>
#include <linux/gunyah/gh_rm_drv.h>
#include <linux/gunyah/gh_vm.h>
#include <linux/gunyah/gh_mem_notifier.h>
#include <linux/gunyah/gh_common.h>
#include <soc/qcom/secure_buffer.h>
#include <linux/slab.h>
#include <linux/notifier.h>
#include <linux/workqueue.h>
#include <trace/hooks/gunyah.h>

/* structure for storing pvmfw mem_handles associated with each supported VMs */
struct gh_fw_mem_handle {
	gh_memparcel_handle_t fw_mem_handle;
	struct gunyah_vm *vm;
};

/**
 * PVM context(HLOS)
 *
 * @fw_handles: maintains memparcel handles for supported VMs
 * @vm_status_nb: subscribes to VM status notifications to share PVMFW mem handle when OS is up
 * @mem_notifier_cookie: subscribes to MEM_RELEASED notification to reclaim PVMFW mem
 */
struct pvm_ctx {
	struct gh_fw_mem_handle fw_handles[GH_VM_MAX];
	struct notifier_block vm_status_nb;
	struct notifier_block vm_exit_nb;
	void *mem_notifier_cookie;
};

/**
 * SVM context
 * @fw_mem_handle: PVMFW mem handle received via MEM_SHARED notification
 * @mem_notifier_cookie: subscribes to MEM_SHARED notification
 */
struct svm_ctx {
	gh_memparcel_handle_t fw_mem_handle;
	struct work_struct release_work;
	void *mem_notifier_cookie;
};

static struct pvm_ctx pvm;
static struct svm_ctx svm;

/**
 * Resolve a Gunyah VMID to the corresponding gh_vm_names index for
 * VMs supported by this driver. For unsupported VMs, returns -ENOENT.
 */
static inline int vmid_to_idx(gh_vmid_t vmid, enum gh_vm_names *idx)
{
	enum gh_vm_names name;
	int ret = gh_rm_get_vm_name(vmid, &name);

	if (ret)
		return ret;

	if (name != GH_TRUSTED_VM && name != GH_OEM_VM)
		return -ENOENT;

	*idx = name;
	return 0;
}

static int gh_pvm_vm_exit_notifier(struct notifier_block *nb,
			unsigned long state, void *data)
{
	enum gh_vm_names idx;
	gh_vmid_t vmid;

	if (!data)
		return NOTIFY_DONE;

	vmid = *((gh_vmid_t *)data);

	if (state != GH_VM_EXITED)
		return NOTIFY_DONE;

	if (vmid_to_idx(vmid, &idx))
		return NOTIFY_DONE;

	/*
	 * VM teardown can race with MEM_RELEASED notifications. The reclaim
	 * path uses the cached `struct gunyah_vm *` to call into
	 * gunyah_reclaim_fw_parcel(), which may be freed in the cleanup path.
	 *
	 * Once we are notified that the VM has exited, the VM cleanup path will
	 * reclaim its parcels anyway; clear the cached handles to prevent
	 * use-after-free if MEM_RELEASED arrives after teardown.
	 */
	pvm.fw_handles[idx].fw_mem_handle = 0;
	pvm.fw_handles[idx].vm = NULL;

	return NOTIFY_DONE;
}

#ifdef CONFIG_ANDROID_VENDOR_HOOKS
/**
 * vendor hook to receive the gunyah_vm handle, vmid and firmware memparcel
 * handle for a VM.
 */
static void android_rvh_gh_note_fw_parcel(void *unused,
	struct gunyah_vm *ghvm, gh_vmid_t ghvm_vmid,
	gh_memparcel_handle_t fw_mem_handle)
{
	enum gh_vm_names idx;

	if (!vmid_to_idx(ghvm_vmid, &idx)) {
		pr_info("Received mem handle (%u) for VMID (%u)\n", fw_mem_handle, ghvm_vmid);
		pvm.fw_handles[idx].fw_mem_handle = fw_mem_handle;
		pvm.fw_handles[idx].vm = ghvm;
	}
}

static void gh_register_hooks(void)
{
	register_trace_android_rvh_gh_note_fw_parcel(android_rvh_gh_note_fw_parcel, NULL);
}
#else
static void gh_register_hooks(void) {}
#endif

/**
 * When a supported VM transitions to STATUS_RUNNING and its OS is ready,
 * share the PVMFW mem handle with that VM.
 */
static int gh_pvm_memshare_rm_notifier(struct notifier_block *this,
					unsigned long cmd, void *data)
{
	struct gh_rm_notif_vm_status_payload *vm_status_payload = data;
	struct gh_notify_vmid_desc *vmid_desc;
	enum gh_vm_names idx;
	int ret;

	if (cmd != GH_RM_NOTIF_VM_STATUS)
		return NOTIFY_DONE;

	/*
	 * Listen to STATUS_RUNNING notification from RM.
	 * These notifications come from RM after VM has started.
	 */
	if (vm_status_payload->vm_status != GH_RM_VM_STATUS_RUNNING)
		return NOTIFY_DONE;

	if (!vm_status_payload->os_status)
		return NOTIFY_DONE;

	ret = vmid_to_idx(vm_status_payload->vmid, &idx);
	if (ret)
		return NOTIFY_DONE;

	/* VM booted without PVMFW */
	if (!(pvm.fw_handles[idx].vm))
		return NOTIFY_DONE;

	vmid_desc = kzalloc(offsetof(struct gh_notify_vmid_desc,
				vmid_entries[1]), GFP_KERNEL);
	if (!vmid_desc) {
		pr_err("Failed to setup VMID descriptors\n");
		return NOTIFY_DONE;
	}

	vmid_desc->n_vmid_entries = 1;
	vmid_desc->vmid_entries[0].vmid = vm_status_payload->vmid;

	ret = gh_rm_mem_notify(pvm.fw_handles[idx].fw_mem_handle,
			GH_RM_MEM_NOTIFY_RECIPIENT_SHARED,
			GH_MEM_NOTIFIER_TAG_PVMFW, vmid_desc);
	if (ret)
		pr_err("Failed to notify about the PVMFW mem_handle rc:%d\n", ret);

	kfree(vmid_desc);
	return NOTIFY_DONE;
}

/* HLOS reclaiming the PVMFW memory */
static int gh_pvmfw_mem_reclaim(enum gh_vm_names idx)
{
	int rc;

	rc = gunyah_reclaim_fw_parcel(pvm.fw_handles[idx].vm,
				      pvm.fw_handles[idx].fw_mem_handle);
	if (rc)
		pr_err("PVMFW mem reclaim failed rc:%d\n", rc);
	else
		pr_info("PVMFW mem reclaim succeeded for idx (%d) handle (%u)\n", idx, pvm.fw_handles[idx].fw_mem_handle);
	pvm.fw_handles[idx].fw_mem_handle = 0;
	pvm.fw_handles[idx].vm = NULL;

	return rc;
}

/* Notifier callback on PVM waiting for MEM_RELEASED notification from SVM */
static void __maybe_unused gh_pvm_mem_notification_handler(enum gh_mem_notifier_tag tag,
		unsigned long notif_type, void *entry_data, void *notif_msg)
{
	struct gh_rm_notif_mem_released_payload *release_payload;
	enum gh_vm_names idx;
	int ret;

	if (notif_type != GH_RM_NOTIF_MEM_RELEASED) {
		pr_err("Unexpected notification (%lu) received\n", notif_type);
		return;
	}
	if (tag != GH_MEM_NOTIFIER_TAG_PVMFW) {
		pr_err("Unexpected mem notifier tag (%d)\n", tag);
		return;
	}
	if (!notif_msg) {
		pr_err("Expected notif msg but missing\n");
		return;
	}

	release_payload = notif_msg;

	ret = vmid_to_idx(release_payload->participant_vmid, &idx);
	if (ret)
		return;

	/* mem is already reclaimed in the VM teardown path */
	if (!(pvm.fw_handles[idx].vm))
		return;

	if (release_payload->mem_handle != pvm.fw_handles[idx].fw_mem_handle) {
		pr_err("Expected mem handle %u, but received %u\n", pvm.fw_handles[idx].fw_mem_handle, release_payload->mem_handle);
		return;
	}
	gh_pvmfw_mem_reclaim(idx);
}

/* SVM doing mem release (pvmfw) */
static int gh_svm_fw_mem_handle_release(u32 vm_mem_handle)
{
	int rc;

	rc = gh_rm_mem_release(vm_mem_handle, 0);
	if (rc) {
		pr_err("VM mem release failed rc:%d\n", rc);
		return rc;
	}

	rc = gh_rm_mem_notify(vm_mem_handle,
			      GH_RM_MEM_NOTIFY_OWNER_RELEASED,
			      GH_MEM_NOTIFIER_TAG_PVMFW, 0);
	if (rc)
		pr_err("Failed to notify mem release to PVM rc:%d\n", rc);


	pr_info("PVMFW mem release notification sent to PVM for handle (%u)\n", vm_mem_handle);

	svm.fw_mem_handle = 0;
	return rc;
}

static void gh_svm_mem_handle_fn(struct work_struct *notify_work)
{
	gh_svm_fw_mem_handle_release(svm.fw_mem_handle);
}

/* Notifier callback on SVM waiting for MEM_SHARED notification */
static void __maybe_unused gh_svm_receive_pvmfw_mem_handler(enum gh_mem_notifier_tag tag,
		unsigned long notif_type, void *entry_data, void *notif_msg)
{
	struct gh_rm_notif_mem_shared_payload *payload;

	if (notif_type != GH_RM_NOTIF_MEM_SHARED) {
		pr_err("Invalid notification type\n");
		return;
	}
	if (tag != GH_MEM_NOTIFIER_TAG_PVMFW) {
		pr_err("Invalid tag\n");
		return;
	}
	if (!notif_msg) {
		pr_err("Invalid data or notification message\n");
		return;
	}

	payload = (struct gh_rm_notif_mem_shared_payload *)notif_msg;
	if (payload && payload->mem_info_tag == GH_MEM_NOTIFIER_TAG_PVMFW) {
		svm.fw_mem_handle = payload->mem_handle;
		if (!svm.fw_mem_handle) {
			pr_err("Invalid memory handle\n");
			return;
		}
		schedule_work(&svm.release_work);
	}
}

static int gh_register_pvm_notifiers(void)
{
	int ret;

	/*
	 * PVM workflow:
	 *
	 * - Android vendor hooks are set up to receive the PVMFW memory handle from
	 * the ACK driver when an SVM is booted with PVMFW.
	 *
	 * - When RM notifies that a VM has successfully booted (via vm->status
	 * callback), the PVM sends the corresponding PVMFW memory handle to the SVM.
	 *
	 * - PVM then waits for the SVM to release the PVMFW memory. Once released,
	 * the PVM's memory notification handler is triggered, and the memory is
	 * reclaimed.
	 *
	 * - The SVM does not know its PVMFW memory handle by default, so PVM must
	 * explicitly send it to allow the SVM to perform the release.
	 *
	 * Note: This flow currently supports QTVM and OEMVM only.
	 */
	pvm.mem_notifier_cookie = gh_mem_notifier_register(
			GH_MEM_NOTIFIER_TAG_PVMFW,
			gh_pvm_mem_notification_handler, NULL);
	if (IS_ERR(pvm.mem_notifier_cookie)) {
		pr_err("Failed to register mem notifier%ld\n",
				PTR_ERR(pvm.mem_notifier_cookie));
		return PTR_ERR(pvm.mem_notifier_cookie);
	}

	pvm.vm_status_nb.notifier_call = gh_pvm_memshare_rm_notifier;
	pvm.vm_status_nb.priority = INT_MAX;

	ret = gh_rm_register_notifier(&pvm.vm_status_nb);
	if (ret) {
		gh_mem_notifier_unregister(pvm.mem_notifier_cookie);
		return ret;
	}

	/*
	 * Register for QTVM lifecycle notifications so we can invalidate the
	 * cached firmware mem-handle when the VM is exiting.
	 */
	pvm.vm_exit_nb.notifier_call = gh_pvm_vm_exit_notifier;
	pvm.vm_exit_nb.priority = INT_MAX;
	ret = gunyah_qtvm_register_notifier(&pvm.vm_exit_nb);
	if (ret) {
		pr_err("Failed to register VM notifier: %d\n", ret);
		gh_rm_unregister_notifier(&pvm.vm_status_nb);
		gh_mem_notifier_unregister(pvm.mem_notifier_cookie);
		return ret;
	}

	/* Register vendor hook to receive VM handle and firmware parcel handle */
	gh_register_hooks();

	return 0;
}

static int gh_register_svm_notifiers(void)
{

	/* SVM workflow:
	 *
	 * - The SVM registers a memory notifier that listens for PVM-to-SVM memory
	 *   share notifications tagged with the PVMFW tag.
	 *
	 * - The notifier waits for a MEM_SHARED event. Upon receiving this event,
	 * the SVM releases the PVMFW memory by notifying RM.
	 *
	 * - After release by SVM, the PVM can reclaim this memory.
	 */

	INIT_WORK(&svm.release_work, gh_svm_mem_handle_fn);
	svm.mem_notifier_cookie = gh_mem_notifier_register(
			GH_MEM_NOTIFIER_TAG_PVMFW,
			gh_svm_receive_pvmfw_mem_handler, NULL);
	if (IS_ERR(svm.mem_notifier_cookie)) {
		pr_err("Failed to register mem notifier%ld\n",
				PTR_ERR(svm.mem_notifier_cookie));
		return PTR_ERR(svm.mem_notifier_cookie);
	}

	pr_info("Registered mem share notifier on the VM\n");

	return 0;
}

static int __init gh_pvmfw_reclaim_init(void)
{
	gh_vmid_t self_vmid;
	int ret;

	ret = gh_rm_get_this_vmid(&self_vmid);
	if (ret) {
		pr_err("Failed to retrieve VMID with err: %d\n", ret);
		return ret;
	}

	if (self_vmid == VMID_HLOS)
		ret = gh_register_pvm_notifiers();
	else
		ret = gh_register_svm_notifiers();

	return ret;
}
module_init(gh_pvmfw_reclaim_init);

static __exit void gh_pvmfw_reclaim_exit(void)
{
	gh_vmid_t self_vmid;
	int ret;

	ret = gh_rm_get_this_vmid(&self_vmid);
	if (ret) {
		pr_err("Failed to retrieve VMID with err: %d\n", ret);
		return;
	}

	if (self_vmid == VMID_HLOS) {
		gunyah_qtvm_unregister_notifier(&pvm.vm_exit_nb);
		gh_mem_notifier_unregister(pvm.mem_notifier_cookie);
		gh_rm_unregister_notifier(&pvm.vm_status_nb);
	} else {
		gh_mem_notifier_unregister(svm.mem_notifier_cookie);
	}
}
module_exit(gh_pvmfw_reclaim_exit);

MODULE_SOFTDEP("post: gh_guest_pops");
MODULE_DESCRIPTION("Qualcomm Technologies, Inc. reclaim PVMFW memory");
MODULE_LICENSE("GPL");
