// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "Minidump-RM-SHM: " fmt

#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_reserved_mem.h>
#include <linux/platform_device.h>
#include <linux/dma-direct.h>
#include <linux/dma-mapping.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/completion.h>
#include <linux/gunyah/gh_rm_drv.h>
#include <linux/gunyah/gh_vm.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <soc/qcom/secure_buffer.h>

#define MD_RMM_SHM_BACKUP_TIMEOUT_MS	5000

/**
 * struct md_rm_shm_data - per-device driver state
 * @dev:          platform device
 * @res:          shared memory resource (phys addr + size)
 * @base:         virtual address of the CMA-allocated shared memory
 * @size:         size of the shared memory in bytes
 * @memparcel:    Gunyah memparcel handle returned by ghd_rm_mem_share
 * @label:        Gunyah label used to identify the shared memory region
 * @peer_name:    Gunyah VM name of the peer (SVM)
 * @vm_nb:        VM lifecycle notifier block
 * @snapshot_buf:   devm-allocated buffer holding a copy of CMA contents after poweroff
 * @snapshot_ready:  completion signalled once snapshot_buf has been populated
 */
struct md_rm_shm_data {
	struct device		*dev;
	struct resource		res;
	void			*base;
	dma_addr_t		dma_handle;
	u64			size;
	u32			memparcel;
	u32			label;
	u32			peer_name;
	struct notifier_block	vm_nb;
	struct miscdevice	miscdev;
	void			*snapshot_buf;
	struct completion	snapshot_ready;
};

static ssize_t md_rm_shm_read(struct file *file, char __user *buf,
			      size_t count, loff_t *ppos)
{
	struct miscdevice *miscdev = file->private_data;
	struct md_rm_shm_data *mpd =
		container_of(miscdev, struct md_rm_shm_data, miscdev);
	long ret;

	ret = wait_for_completion_interruptible_timeout(
			&mpd->snapshot_ready,
			msecs_to_jiffies(MD_RMM_SHM_BACKUP_TIMEOUT_MS));
	if (ret == 0)
		return -ETIMEDOUT;
	if (ret < 0)
		return -ERESTARTSYS;

	if (*ppos >= mpd->size)
		return 0;

	count = min_t(size_t, count, mpd->size - *ppos);

	if (copy_to_user(buf, mpd->snapshot_buf + *ppos, count))
		return -EFAULT;

	*ppos += count;

	return count;
}

static const struct file_operations md_rm_shm_fops = {
	.owner		= THIS_MODULE,
	.read		= md_rm_shm_read,
};

static int md_rm_shm_misc_register(struct md_rm_shm_data *mpd)
{
	int ret;

	mpd->miscdev.name	= "vm_md_shm";
	mpd->miscdev.minor	= MISC_DYNAMIC_MINOR;
	mpd->miscdev.fops	= &md_rm_shm_fops;
	mpd->miscdev.parent	= mpd->dev;

	ret = misc_register(&mpd->miscdev);
	if (ret)
		dev_err(mpd->dev,
			"Failed to register minidump_shm miscdev: %d\n", ret);

	return ret;
}

static void md_rm_shm_misc_unregister(struct md_rm_shm_data *mpd)
{
	misc_deregister(&mpd->miscdev);
}

static int md_rm_shm_map_memory(struct md_rm_shm_data *mpd)
{
	struct device *dev = mpd->dev;
	u32 size = 0;
	int ret;

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(64));
	if (ret) {
		dev_err(dev, "%s: dma_set_mask_and_coherent failed\n", __func__);
		return ret;
	}

	ret = of_reserved_mem_device_init_by_idx(dev, dev->of_node, 0);
	if (ret) {
		dev_err(dev, "%s: Failed to initialize CMA mem, ret %d\n",
			__func__, ret);
		return ret;
	}

	ret = of_property_read_u32(dev->of_node, "shared-buffer-size", &size);
	if (ret) {
		dev_err(dev, "%s: Failed to get shared memory size, ret %d\n",
			__func__, ret);
		return ret;
	}

	mpd->size = size;

	return 0;
}

static int md_rm_shm_share_mem(struct md_rm_shm_data *mpd, gh_vmid_t self,
				    gh_vmid_t peer)
{
	struct qcom_scm_vmperm dst_vmlist[] = {
		{self, PERM_READ | PERM_WRITE},
		{peer, PERM_READ | PERM_WRITE},
	};
	struct qcom_scm_vmperm src_vmlist[] = {
		{self, PERM_READ | PERM_WRITE | PERM_EXEC},
	};
	u64 dst_vmid = BIT(dst_vmlist[0].vmid) | BIT(dst_vmlist[1].vmid);
	u64 src_vmid = BIT(src_vmlist[0].vmid);
	struct gh_acl_desc *acl;
	struct gh_sgl_desc *sgl;
	resource_size_t shm_size = resource_size(&mpd->res);
	int ret, assign_ret;

	acl = kzalloc(offsetof(struct gh_acl_desc, acl_entries[2]), GFP_KERNEL);
	if (!acl)
		return -ENOMEM;

	sgl = kzalloc(offsetof(struct gh_sgl_desc, sgl_entries[1]), GFP_KERNEL);
	if (!sgl) {
		kfree(acl);
		return -ENOMEM;
	}

	acl->n_acl_entries = 2;
	acl->acl_entries[0].vmid = (u16)self;
	acl->acl_entries[0].perms = GH_RM_ACL_R | GH_RM_ACL_W;
	acl->acl_entries[1].vmid = (u16)peer;
	acl->acl_entries[1].perms = GH_RM_ACL_R | GH_RM_ACL_W;

	sgl->n_sgl_entries = 1;
	sgl->sgl_entries[0].ipa_base = mpd->res.start;
	sgl->sgl_entries[0].size = shm_size;

	ret = qcom_scm_assign_mem(mpd->res.start, shm_size,
				  &src_vmid, dst_vmlist,
				  ARRAY_SIZE(dst_vmlist));
	if (ret) {
		dev_err(mpd->dev,
			"qcom_scm_assign_mem addr=%llx size=%llu failed: %d\n",
			(u64)mpd->res.start, (u64)shm_size, ret);
		kfree(acl);
		kfree(sgl);
		return ret;
	}

	ret = ghd_rm_mem_share(GH_RM_MEM_TYPE_NORMAL, 0, mpd->label,
			       acl, sgl, NULL, &mpd->memparcel);
	if (ret) {
		dev_err(mpd->dev,
			"Gunyah mem share addr=%llx size=%llu failed: %d\n",
			(u64)mpd->res.start, (u64)shm_size, ret);
		assign_ret = qcom_scm_assign_mem(mpd->res.start, shm_size,
						 &dst_vmid, src_vmlist,
						 ARRAY_SIZE(src_vmlist));
		if (assign_ret)
			dev_err(mpd->dev,
				"qcom_scm_assign_mem rollback failed: %d\n",
				assign_ret);
	}

	kfree(acl);
	kfree(sgl);

	return ret;
}

static int md_rm_shm_unshare_mem(struct md_rm_shm_data *mpd, gh_vmid_t self,
			      gh_vmid_t peer)
{
	struct qcom_scm_vmperm dst_vmlist[] = {
		{self, PERM_READ | PERM_WRITE | PERM_EXEC},
	};
	u64 src_vmid = BIT(self) | BIT(peer);
	resource_size_t shm_size = resource_size(&mpd->res);
	int ret;

	ret = ghd_rm_mem_reclaim(mpd->memparcel, 0);
	if (ret)
		dev_err(mpd->dev, "Gunyah mem reclaim failed: %d\n", ret);

	ret = qcom_scm_assign_mem(mpd->res.start, shm_size,
				  &src_vmid, dst_vmlist,
				  ARRAY_SIZE(dst_vmlist));
	if (ret)
		dev_err(mpd->dev, "unshare mem assign call failed: %d\n", ret);

	return ret;
}

static int md_rm_shm_vm_cb(struct notifier_block *nb, unsigned long cmd, void *data)
{
	struct md_rm_shm_data *mpd = container_of(nb, struct md_rm_shm_data, vm_nb);
	gh_vmid_t peer_vmid, self_vmid, vmid;

	if (!data)
		return NOTIFY_DONE;
	vmid = *((gh_vmid_t *)data);

	if (ghd_rm_get_vmid(mpd->peer_name, &peer_vmid))
		return NOTIFY_DONE;
	if (ghd_rm_get_vmid(GH_PRIMARY_VM, &self_vmid))
		return NOTIFY_DONE;
	if (peer_vmid != vmid)
		return NOTIFY_DONE;

	switch (cmd) {
	case GH_VM_BEFORE_POWERUP:
		if (!mpd->snapshot_buf) {
			mpd->snapshot_buf = devm_kzalloc(mpd->dev, mpd->size,
						  GFP_KERNEL);
			if (!mpd->snapshot_buf)
				return NOTIFY_DONE;
		}

		reinit_completion(&mpd->snapshot_ready);
		mpd->base = dma_alloc_coherent(mpd->dev, mpd->size,
					       &mpd->dma_handle, GFP_KERNEL);
		if (!mpd->base)
			return NOTIFY_DONE;

		mpd->res.start = dma_to_phys(mpd->dev, mpd->dma_handle);
		mpd->res.end   = mpd->res.start + mpd->size - 1;

		if (md_rm_shm_share_mem(mpd, self_vmid, peer_vmid)) {
			dev_err(mpd->dev, "Failed to share minidump shm\n");
			dma_free_coherent(mpd->dev, mpd->size, mpd->base,
					  mpd->dma_handle);
			mpd->base = NULL;
		}
		break;

	case GH_VM_POWERUP_FAIL:
		fallthrough;
	case GH_VM_EARLY_POWEROFF:
		if (!mpd->base)
			break;

		if (md_rm_shm_unshare_mem(mpd, self_vmid, peer_vmid)) {
			mpd->base = NULL;
			break;
		}

		memcpy(mpd->snapshot_buf, mpd->base, mpd->size);
		dma_free_coherent(mpd->dev, mpd->size, mpd->base,
				  mpd->dma_handle);
		mpd->base = NULL;
		complete_all(&mpd->snapshot_ready);
		break;
	}

	return NOTIFY_DONE;
}

static int minidump_rm_shm_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct md_rm_shm_data *mpd;
	int ret;

	mpd = devm_kzalloc(dev, sizeof(*mpd), GFP_KERNEL);
	if (!mpd)
		return -ENOMEM;

	mpd->dev = dev;
	platform_set_drvdata(pdev, mpd);

	ret = of_property_read_u32(dev->of_node, "qcom,label", &mpd->label);
	if (ret) {
		dev_err(dev, "Failed to read qcom,label: %d\n", ret);
		return ret;
	}

	ret = of_property_read_u32(dev->of_node, "peer-name", &mpd->peer_name);
	if (ret)
		mpd->peer_name = GH_SELF_VM;

	ret = md_rm_shm_map_memory(mpd);
	if (ret) {
		dev_err(dev, "Failed to map minidump shm: %d\n", ret);
		return ret;
	}

	mpd->vm_nb.notifier_call = md_rm_shm_vm_cb;
	mpd->vm_nb.priority = INT_MAX;
	init_completion(&mpd->snapshot_ready);
	gh_register_vm_notifier(&mpd->vm_nb);

	ret = md_rm_shm_misc_register(mpd);
	if (ret) {
		gh_unregister_vm_notifier(&mpd->vm_nb);
		return ret;
	}

	return 0;
}

static void minidump_rm_shm_remove(struct platform_device *pdev)
{
	struct md_rm_shm_data *mpd = platform_get_drvdata(pdev);
	gh_vmid_t peer_vmid, self_vmid;

	gh_unregister_vm_notifier(&mpd->vm_nb);
	md_rm_shm_misc_unregister(mpd);

	if (!mpd->base)
		return;

	if (ghd_rm_get_vmid(mpd->peer_name, &peer_vmid))
		return;
	if (ghd_rm_get_vmid(GH_PRIMARY_VM, &self_vmid))
		return;

	if (!md_rm_shm_unshare_mem(mpd, self_vmid, peer_vmid))
		dma_free_coherent(mpd->dev, mpd->size, mpd->base,
				  phys_to_dma(mpd->dev, mpd->res.start));
}

static const struct of_device_id msm_minidump_rm_shm_of_match[] = {
	{ .compatible = "qcom,minidump-rm-shm" },
	{ }
};
MODULE_DEVICE_TABLE(of, msm_minidump_rm_shm_of_match);

static struct platform_driver msm_minidump_rm_shm_driver = {
	.driver = {
		.name = "qcom-minidump-rm-shm",
		.of_match_table = msm_minidump_rm_shm_of_match,
	},
	.probe  = minidump_rm_shm_probe,
	.remove = minidump_rm_shm_remove,
};

static int __init minidump_rm_shm_init(void)
{
	return platform_driver_register(&msm_minidump_rm_shm_driver);
}
subsys_initcall(minidump_rm_shm_init);

static void __exit minidump_rm_shm_exit(void)
{
	platform_driver_unregister(&msm_minidump_rm_shm_driver);
}
module_exit(minidump_rm_shm_exit);
MODULE_LICENSE("GPL");
