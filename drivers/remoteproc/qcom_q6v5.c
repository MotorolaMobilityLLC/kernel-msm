// SPDX-License-Identifier: GPL-2.0
/*
 * Qualcomm Peripheral Image Loader for Q6V5
 *
 * Copyright (C) 2016-2018 Linaro Ltd.
 * Copyright (C) 2014 Sony Mobile Communications AB
 * Copyright (c) 2012-2013, The Linux Foundation. All rights reserved.
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#include <linux/glob.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/interconnect.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/soc/qcom/qcom_aoss.h>
#include <linux/soc/qcom/smem.h>
#include <linux/soc/qcom/smem_state.h>
#include <linux/remoteproc.h>
#include <linux/kobject.h>
#include <linux/delay.h>
#include <linux/rbtree.h>
#include <asm/timex.h>
#include <linux/kthread.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#include "qcom_common.h"
#include "qcom_q6v5.h"
#include <trace/events/rproc_qcom.h>

#define Q6V5_LOAD_STATE_MSG_LEN	64
#define Q6V5_PANIC_DELAY_MS	200
#define Q6V5_UEVENT_KEY_LEN	96

static void qcom_q6v5_send_modem_crash_uevent(struct qcom_q6v5 *q6v5,
					      const char *crash_type,
					      unsigned long long cycle)
{
	enum q6v5_uevent_idx {
		Q6V5_UEVENT_EVENT,
		Q6V5_UEVENT_RPROC,
		Q6V5_UEVENT_RECOVERY,
		Q6V5_UEVENT_CRASH_TYPE,
		Q6V5_UEVENT_CYCLE,
		Q6V5_UEVENT_MAX,
	};
	char envbuf[Q6V5_UEVENT_MAX][Q6V5_UEVENT_KEY_LEN] = {
		[Q6V5_UEVENT_EVENT] = "QCOM_Q6V5_EVENT=MODEM_CRASH",
	};
	char *envp[Q6V5_UEVENT_MAX + 1] = {
		envbuf[Q6V5_UEVENT_EVENT],
		envbuf[Q6V5_UEVENT_RPROC],
		envbuf[Q6V5_UEVENT_RECOVERY],
		envbuf[Q6V5_UEVENT_CRASH_TYPE],
		envbuf[Q6V5_UEVENT_CYCLE],
		NULL,
	};

	if (!q6v5 || !q6v5->dev || !q6v5->rproc || !q6v5->rproc->name ||
	    !strstr(q6v5->rproc->name, "remoteproc-mss"))
		return;

	scnprintf(envbuf[Q6V5_UEVENT_RPROC], sizeof(envbuf[Q6V5_UEVENT_RPROC]),
		  "QCOM_Q6V5_RPROC=%s", q6v5->rproc->name);
	scnprintf(envbuf[Q6V5_UEVENT_RECOVERY], sizeof(envbuf[Q6V5_UEVENT_RECOVERY]),
		  "QCOM_Q6V5_RECOVERY=%s",
		  q6v5->rproc->recovery_disabled ? "disabled" : "enabled");
	scnprintf(envbuf[Q6V5_UEVENT_CRASH_TYPE], sizeof(envbuf[Q6V5_UEVENT_CRASH_TYPE]),
		  "QCOM_Q6V5_CRASH_TYPE=%s", crash_type ? crash_type : "unknown");
	scnprintf(envbuf[Q6V5_UEVENT_CYCLE], sizeof(envbuf[Q6V5_UEVENT_CYCLE]),
		  "QCOM_Q6V5_CYCLE=%llu", cycle);

	if (kobject_uevent_env(&q6v5->dev->kobj, KOBJ_CHANGE, envp))
		dev_warn(q6v5->dev, "failed to emit modem crash uevent\n");
}

#define MAX_FW_FILE_SIZE (4 * 1024)
#define NAME_LEN 64
#define LINE_LEN 128
#define UUID_LEN 36
#define SMEM_BUFFER_LEN 4096
#define Q6V5_DYNAMIC_USER_PD_CRASH_INFO_TAG "Dynamic User PD crash info"


#ifdef SUPPORT_MOT_FEATURES
/*add this modification to obtain ssr reason*/
static char qcom_ssr_reason[256];
static char *ssr_reason = qcom_ssr_reason;
module_param(ssr_reason, charp, S_IRUGO);
#endif

#ifdef CONFIG_QCOM_CRASH_SYMBOL_MATCH
struct symbol_entry {
	struct rb_node node;
	u32 addr;
	const char *name;
};
#endif

static int q6v5_load_state_toggle(struct qcom_q6v5 *q6v5, bool enable)
{
	int ret;

	if (!q6v5->qmp)
		return 0;

	ret = qmp_send(q6v5->qmp, "{class: image, res: load_state, name: %s, val: %s}",
		       q6v5->load_state, enable ? "on" : "off");
	if (ret)
		dev_err(q6v5->dev, "failed to toggle load state\n");

	return ret;
}

/**
 * qcom_q6v5_prepare() - reinitialize the qcom_q6v5 context before start
 * @q6v5:	reference to qcom_q6v5 context to be reinitialized
 *
 * Return: 0 on success, negative errno on failure
 */
int qcom_q6v5_prepare(struct qcom_q6v5 *q6v5)
{
	int ret;

	if (q6v5->always_ssr) {
		q6v5->rproc->recovery_disabled = true;
		q6v5->always_ssr = false;
	}

	ret = icc_set_bw(q6v5->path, UINT_MAX, UINT_MAX);
	if (ret < 0) {
		dev_err(q6v5->dev, "failed to set bandwidth request\n");
		return ret;
	}

	ret = icc_set_bw(q6v5->cnoc_path, UINT_MAX, UINT_MAX);
	if (ret < 0) {
		dev_err(q6v5->dev, "failed to set cnoc bandwidth request\n");
		icc_set_bw(q6v5->path, 0, 0);
		return ret;
	}

	ret = q6v5_load_state_toggle(q6v5, true);
	if (ret) {
		icc_set_bw(q6v5->cnoc_path, 0, 0);
		icc_set_bw(q6v5->path, 0, 0);
		return ret;
	}

	reinit_completion(&q6v5->start_done);
	reinit_completion(&q6v5->stop_done);

	atomic_set(&q6v5->running, 1);
	q6v5->handover_issued = false;

	enable_irq(q6v5->handover_irq);

	return 0;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_prepare);

/**
 * qcom_q6v5_unprepare() - unprepare the qcom_q6v5 context after stop
 * @q6v5:	reference to qcom_q6v5 context to be unprepared
 *
 * Return: 0 on success, 1 if handover hasn't yet been called
 */
int qcom_q6v5_unprepare(struct qcom_q6v5 *q6v5)
{
	disable_irq(q6v5->handover_irq);
	q6v5_load_state_toggle(q6v5, false);

	/* Disable interconnect votes, in case handover never happened */
	icc_set_bw(q6v5->path, 0, 0);
	icc_set_bw(q6v5->cnoc_path, 0, 0);

	return !q6v5->handover_issued;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_unprepare);

void qcom_q6v5_register_ssr_subdev(struct qcom_q6v5 *q6v5, struct rproc_subdev *ssr_subdev)
{
	q6v5->ssr_subdev = ssr_subdev;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_register_ssr_subdev);

void qcom_q6v5_register_glink_subdev(struct qcom_q6v5 *q6v5, struct rproc_subdev *glink_subdev)
{
	q6v5->glink_subdev = glink_subdev;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_register_glink_subdev);

static void qcom_q6v5_crash_handler_work(struct work_struct *work)
{
	struct qcom_q6v5 *q6v5 = container_of(work, struct qcom_q6v5, crash_handler);
	struct rproc *rproc = q6v5->rproc;
	struct rproc_subdev *subdev;
	int votes;

	mutex_lock(&rproc->lock);
	votes = atomic_read(&rproc->power);
	if (votes == 0 || q6v5->crash_seq != q6v5->seq) {
		mutex_unlock(&rproc->lock);
		return;
	}

	rproc->state = RPROC_CRASHED;
	list_for_each_entry_reverse(subdev, &rproc->subdevs, node) {
		/*
		 * Debug requirement from glink to not clean up their
		 * data when SSR is not enabled for a remoteproc.
		 */
		if (subdev->stop && subdev != q6v5->glink_subdev)
			subdev->stop(subdev, true);
	}

	msleep(100);
	/*
	 * Temporary workaround until ramdump userspace application calls
	 * sync() and fclose() on attempting the dump.
	 */
	panic("Panicking, remoteproc %s crashed\n", q6v5->rproc->name);
	mutex_unlock(&rproc->lock);
}

static inline void qcom_q6v5_conditional_recovery(struct qcom_q6v5 *q6v5, const char *msg)
{
	struct string_node *cur;

	if (q6v5->rproc->recovery_disabled) {
		list_for_each_entry(cur, &q6v5->always_ssr_reasons->list, list) {
			if (!strcmp(cur->str, msg) || glob_match(cur->str, msg)) {
				q6v5->rproc->recovery_disabled = false;
				q6v5->always_ssr = true;
				return;
			}
		}
		dev_info(q6v5->dev, "Crash message not matched, crashing device!\n");
	}
}

#ifdef CONFIG_QCOM_CRASH_SYMBOL_MATCH
static char *read_symbol_file(struct qcom_q6v5 *q6v5, const char *path, size_t *size_out)
{
	char *buf;
	int ret;
	const struct firmware *symtab = NULL;

	ret = request_firmware(&symtab, path, q6v5->dev);
	if (ret < 0) {
		dev_err(q6v5->dev, "request_firmware failed: %s (%d)\n", path, ret);
		return ERR_PTR(ret);
	}
	buf = kvzalloc(symtab->size + 1, GFP_KERNEL);
	if (!buf) {
		release_firmware(symtab);
		return ERR_PTR(-ENOMEM);
	}
	memcpy(buf, symtab->data, symtab->size);
	*size_out = symtab->size;
	release_firmware(symtab);
	return buf;
}

static void free_symbol_tree(struct qcom_q6v5 *q6v5)
{
	struct symbol_entry *pos, *n;

	rbtree_postorder_for_each_entry_safe(pos, n, &q6v5->symbol_tree, node) {
		kfree(pos->name);
		kfree(pos);
	}
	q6v5->symbol_tree = RB_ROOT;
}

static int parse_symbols(struct qcom_q6v5 *q6v5, const char *buf, size_t size)
{
	const char *cur = buf;
	const char *end = buf + size;
	const char *line_start;
	char line[LINE_LEN];
	char name[NAME_LEN];
	uint32_t addr;
	int32_t len;
	struct symbol_entry *entry, *this;
	struct rb_node **new;
	struct rb_node *parent;

	while (cur < end) {
		len = 0;
		line_start = cur;

		while (cur < end && *cur != '\n')
			cur++;

		len = min((int)(cur - line_start), (int)(sizeof(line) - 1));
		memcpy(line, line_start, len);
		line[len] = '\0';

		if (cur < end)
			cur++;

		if (sscanf(line, "%x %63s", &addr, name) == 2) {
			entry = kzalloc(sizeof(*entry), GFP_KERNEL);
			if (!entry)
				goto err_free_tree;
			entry->addr = addr;
			entry->name = kstrdup(name, GFP_KERNEL);
			if (!entry->name) {
				kfree(entry);
				goto err_free_tree;
			}
			new = &q6v5->symbol_tree.rb_node;
			parent = NULL;
			while (*new) {
				this = rb_entry(*new, struct symbol_entry, node);
				parent = *new;
				if (addr < this->addr)
					new = &(*new)->rb_left;
				else
					new = &(*new)->rb_right;
			}
			rb_link_node(&entry->node, parent, new);
			rb_insert_color(&entry->node, &q6v5->symbol_tree);
		}
	}

	return 0;

err_free_tree:
	free_symbol_tree(q6v5);
	return -ENOMEM;
}

static const char *match_function(struct qcom_q6v5 *q6v5, u32 addr)
{
	struct rb_node *node = q6v5->symbol_tree.rb_node;
	struct symbol_entry *entry;
	const char *closest = "none";

	while (node) {
		entry = rb_entry(node, struct symbol_entry, node);
		if (entry->addr == addr)
			return entry->name;
		else if (entry->addr < addr) {
			closest = entry->name;
			node = node->rb_right;
		} else {
			node = node->rb_left;
		}
	}
	return closest;
}

static void symbol_loader_work(struct work_struct *work)
{
	size_t len;
	char *buf, *cur, *msg, *end, *token, *callstack_entry, *addr_start;
	const char *func;
	char uuid[UUID_LEN + 1];
	char path[LINE_LEN];
	size_t size;
	uint32_t addr;
	int ret;
	struct qcom_q6v5 *q6v5;

	q6v5 = container_of(work, struct qcom_q6v5, symbol_loader);
	msg = qcom_smem_get(q6v5->smem_host_id, q6v5->crash_stack, &len);
	if (IS_ERR(msg) || len < UUID_LEN) {
		dev_err(q6v5->dev, "Failed to get UUID from crash_stack\n");
		return;
	}

	/* If msg contains the string Q6V5_DYNAMIC_USER_PD_CRASH_INFO_TAG,
	 * symbols are already pre-parsed. Print msg directly and return.
	 */
	if (strnstr(msg, Q6V5_DYNAMIC_USER_PD_CRASH_INFO_TAG, len)) {
		dev_err(q6v5->dev, "%s\n", msg);
		return;
	}

	if (len < (UUID_LEN + 1)) {
		dev_err(q6v5->dev, "Not enough data for UUID: %zu\n", len);
		return;
	}

	memcpy(uuid, msg + (len - (UUID_LEN + 1)), UUID_LEN);
	uuid[UUID_LEN] = '\0';

	if (memcmp(uuid, q6v5->symtab_uuid, UUID_LEN)) {
		snprintf(path, sizeof(path), "%s_symtab.txt", uuid);
		buf = read_symbol_file(q6v5, path, &size);
		if (IS_ERR(buf))
			return;
		free_symbol_tree(q6v5);
		q6v5->symtab_uuid[0] = '\0';
		ret = parse_symbols(q6v5, buf, size);
		kvfree(buf);
		if (ret) {
			dev_err(q6v5->dev, "Failed to parse symbols\n");
			return;
		}
		memcpy(q6v5->symtab_uuid, uuid, UUID_LEN + 1);
	}

	if (q6v5->crash_stack) {
		cur = msg;
		end = msg + len;
		token = strsep(&cur, "|");	/* do this once to get rid of the header */
		dev_err(q6v5->dev, "Stack Trace:\n");
		while (cur && cur < end) {
			callstack_entry = strsep(&cur, "|");
			if (!callstack_entry)
				break;
			addr_start = strpbrk(callstack_entry, ")");
			if (!addr_start)
				break;
			token = addr_start + 1;
			if (token[0] == '\0')
				continue;

			if (kstrtou32(token, 16, &addr) == 0) {
				func = match_function(q6v5, addr);
				dev_err(q6v5->dev, "%s (0x%08x)\n", func, addr);
			}
		}
	}
}
#endif

static irqreturn_t q6v5_wdog_interrupt(int irq, void *data)
{
	struct qcom_q6v5 *q6v5 = data;
	size_t len;
	char *msg;

	if (q6v5->early_boot && !completion_done(&q6v5->subsys_booted))
		complete(&q6v5->subsys_booted);

	/*
	 * Atomically clear running. If it was already false the DSP was either
	 * being stopped normally (use wdog as stop-ack) or the fatal handler
	 * already claimed this crash — either way, don't double-process.
	 */
	if (!atomic_xchg(&q6v5->running, 0)) {
		complete(&q6v5->stop_done);
		return IRQ_HANDLED;
	}

	dev_err(q6v5->dev, "rproc crash at cycle:%llu, recovery state: %s\n",
		get_cycles(),
		q6v5->rproc->recovery_disabled ? "disabled and lead to device crash" :
		"enabled and kick recovery process");

	q6v5->crash_seq = q6v5->seq;
	msg = qcom_smem_get(QCOM_SMEM_HOST_ANY, q6v5->crash_reason, &len);
	if (!IS_ERR(msg) && len > 0 && msg[0]) {
		dev_err(q6v5->dev, "watchdog received: %s\n", msg);
		qcom_q6v5_conditional_recovery(q6v5, msg);
	} else
		dev_err(q6v5->dev, "watchdog without message\n");

	if (q6v5->crash_stack) {
		msg = qcom_smem_get(q6v5->smem_host_id, q6v5->crash_stack, &len);
		if (!IS_ERR(msg) && len > 0 && msg[0])
			dev_err(q6v5->dev, "%s\n", msg);
	}

	trace_rproc_qcom_event(dev_name(q6v5->dev), "q6v5_wdog", msg);

#ifdef SUPPORT_MOT_FEATURES
/*add this modification to obtain ssr reason, since the previous 'strlcpy' is unavailable,
change to 'strscpy'*/
	memset(qcom_ssr_reason, 0, sizeof(qcom_ssr_reason));
	strscpy(qcom_ssr_reason, msg, min((size_t)len, (size_t)sizeof(qcom_ssr_reason)));
#endif
	if (q6v5->ssr_subdev)
		qcom_notify_early_ssr_clients(q6v5->ssr_subdev);

	qcom_q6v5_send_modem_crash_uevent(q6v5, "watchdog", get_cycles());

	if (q6v5->rproc->recovery_disabled)
		queue_work(system_unbound_wq, &q6v5->crash_handler);
	else
		rproc_report_crash(q6v5->rproc, RPROC_WATCHDOG);

	return IRQ_HANDLED;
}

static irqreturn_t q6v5_fatal_interrupt(int irq, void *data)
{
	struct qcom_q6v5 *q6v5 = data;
	size_t len;
	char *msg;

	if (q6v5->early_boot && !completion_done(&q6v5->subsys_booted))
		complete(&q6v5->subsys_booted);

	/*
	 * Atomically claim the crash. If running was already false, the wdog
	 * handler already claimed it (or the DSP is being stopped) — drop the
	 * duplicate fatal to avoid triggering a second recovery cycle.
	 */
	if (!atomic_xchg(&q6v5->running, 0))
		return IRQ_HANDLED;

	dev_err(q6v5->dev, "rproc crash at cycle:%llu, recovery state: %s\n",
		get_cycles(),
		q6v5->rproc->recovery_disabled ? "disabled and lead to device crash" :
		"enabled and kick recovery process");

	q6v5->crash_seq = q6v5->seq;
	msg = qcom_smem_get(QCOM_SMEM_HOST_ANY, q6v5->crash_reason, &len);
	if (!IS_ERR(msg) && len > 0 && msg[0]) {
		dev_err(q6v5->dev, "fatal error received: %s\n", msg);
		qcom_q6v5_conditional_recovery(q6v5, msg);
	} else
		dev_err(q6v5->dev, "fatal error without message\n");

#ifdef SUPPORT_MOT_FEATURES
/*add this modification to obtain ssr reason, since the previous 'strlcpy' is unavailable,
change to 'strscpy'*/
	memset(qcom_ssr_reason, 0, sizeof(qcom_ssr_reason));
	strscpy(qcom_ssr_reason, msg, min((size_t)len, (size_t)sizeof(qcom_ssr_reason)));
#endif

#ifdef CONFIG_QCOM_CRASH_SYMBOL_MATCH
	if (q6v5->crash_stack)
		queue_work(system_freezable_wq, &q6v5->symbol_loader);
#else
	if (q6v5->crash_stack) {
		msg = qcom_smem_get(q6v5->smem_host_id, q6v5->crash_stack, &len);
		if (!IS_ERR(msg) && len > 0 && msg[0])
			dev_err(q6v5->dev, "%s\n", msg);
	}
#endif

	trace_rproc_qcom_event(dev_name(q6v5->dev), "q6v5_fatal", msg);

	if (q6v5->ssr_subdev)
		qcom_notify_early_ssr_clients(q6v5->ssr_subdev);

	qcom_q6v5_send_modem_crash_uevent(q6v5, "fatal", get_cycles());

	if (q6v5->rproc->recovery_disabled)
		queue_work(system_unbound_wq, &q6v5->crash_handler);
	else
		rproc_report_crash(q6v5->rproc, RPROC_FATAL_ERROR);

	return IRQ_HANDLED;
}

static irqreturn_t q6v5_ready_interrupt(int irq, void *data)
{
	struct qcom_q6v5 *q6v5 = data;

	complete(&q6v5->start_done);

	if (q6v5->early_boot && !completion_done(&q6v5->subsys_booted))
		complete(&q6v5->subsys_booted);

	return IRQ_HANDLED;
}

/**
 * qcom_q6v5_wait_for_start() - wait for remote processor start signal
 * @q6v5:	reference to qcom_q6v5 context
 * @timeout:	timeout to wait for the event, in jiffies
 *
 * qcom_q6v5_unprepare() should not be called when this function fails.
 *
 * Return: 0 on success, -ETIMEDOUT on timeout
 */
int qcom_q6v5_wait_for_start(struct qcom_q6v5 *q6v5, int timeout)
{
	int ret;

	ret = wait_for_completion_timeout(&q6v5->start_done, timeout);
	if (!ret)
		disable_irq(q6v5->handover_irq);

	return !ret ? -ETIMEDOUT : 0;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_wait_for_start);

static irqreturn_t q6v5_handover_interrupt(int irq, void *data)
{
	struct qcom_q6v5 *q6v5 = data;

	if (q6v5->handover)
		q6v5->handover(q6v5);

	if (q6v5->early_boot && !completion_done(&q6v5->subsys_booted))
		complete(&q6v5->subsys_booted);

	icc_set_bw(q6v5->path, 0, 0);
	icc_set_bw(q6v5->cnoc_path, 0, 0);

	q6v5->handover_issued = true;

	return IRQ_HANDLED;
}

static irqreturn_t q6v5_stop_interrupt(int irq, void *data)
{
	struct qcom_q6v5 *q6v5 = data;

	complete(&q6v5->stop_done);

	return IRQ_HANDLED;
}

/**
 * qcom_q6v5_request_stop() - request the remote processor to stop
 * @q6v5:	reference to qcom_q6v5 context
 * @sysmon:	reference to the remote's sysmon instance, or NULL
 *
 * Return: 0 on success, negative errno on failure
 */
int qcom_q6v5_request_stop(struct qcom_q6v5 *q6v5, struct qcom_sysmon *sysmon)
{
	int ret;

	atomic_set(&q6v5->running, 0);

	/* Don't perform SMP2P dance if remote isn't running */
	if (qcom_sysmon_shutdown_acked(sysmon) || (q6v5->rproc->state != RPROC_RUNNING))
		return 0;

	qcom_smem_state_update_bits(q6v5->state,
				    BIT(q6v5->stop_bit), BIT(q6v5->stop_bit));

	ret = wait_for_completion_timeout(&q6v5->stop_done, 5 * HZ);

	qcom_smem_state_update_bits(q6v5->state, BIT(q6v5->stop_bit), 0);

	return ret == 0 ? -ETIMEDOUT : 0;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_request_stop);

/**
 * qcom_q6v5_panic() - panic handler to invoke a stop on the remote
 * @q6v5:	reference to qcom_q6v5 context
 *
 * Set the stop bit and sleep in order to allow the remote processor to flush
 * its caches etc for post mortem debugging.
 *
 * Return: 200ms
 */
unsigned long qcom_q6v5_panic(struct qcom_q6v5 *q6v5)
{
	qcom_smem_state_update_bits(q6v5->state,
				    BIT(q6v5->stop_bit), BIT(q6v5->stop_bit));

	return Q6V5_PANIC_DELAY_MS;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_panic);

static irqreturn_t q6v5_pong_interrupt(int irq, void *data)
{
	struct qcom_q6v5 *q6v5 = NULL;

	q6v5 = data;

	if (!q6v5) {
		pr_err("Could not get driver data\n");
		return -ENODEV;
	}

	complete(&q6v5->ping_done);

	return IRQ_HANDLED;
}

int ping_subsystem(struct qcom_q6v5 *q6v5)
{
	int ret = -ETIMEDOUT;
	int ping_failed = 0;

	reinit_completion(&q6v5->ping_done);

	/* Set master kernel Ping bit */
	ret = qcom_smem_state_update_bits(q6v5->ping_state,
			    0xffffffff,
			    BIT(q6v5->ping_bit));
	if (ret) {
		dev_err(q6v5->dev, "Failed to update ping bits\n");
		return ret;
	}

	ret = wait_for_completion_timeout(&q6v5->ping_done, msecs_to_jiffies(PING_TIMEOUT));
	if (!ret) {
		ping_failed = -ETIMEDOUT;
		dev_err(q6v5->dev, "Failed to get back pong\n");
	}


	/* Clear ping bit master kernel */
	ret = qcom_smem_state_update_bits(q6v5->ping_state,
			    BIT(q6v5->ping_bit),
			    0);
	if (ret) {
		pr_err("Failed to clear master kernel bits\n");
		return ret;
	}
	if (ping_failed)
		return ping_failed;

	return ret;

}
EXPORT_SYMBOL_GPL(ping_subsystem);

int ping_subsystem_init(struct qcom_q6v5 *q6v5, struct platform_device *pdev)
{
	int ret = -ENODEV;

	if (!q6v5) {
		pr_err("could not get q6v5 data\n");
		return -ENODEV;
	}

	q6v5->ping_state = devm_qcom_smem_state_get(&pdev->dev,
							"ping", &q6v5->ping_bit);
	if (IS_ERR(q6v5->ping_state)) {
		pr_err("failed to acquire smem state %ld\n", PTR_ERR(q6v5->ping_state));
		ret = -ENODEV;
		return ret;
	}

	q6v5->pong_irq = platform_get_irq_byname(pdev, "pong");
	if (q6v5->pong_irq < 0) {
		pr_err("failed to acquire pong irq\n");
		ret = -ENODEV;
		return ret;
	}

	ret = devm_request_threaded_irq(&pdev->dev, q6v5->pong_irq, NULL,
			q6v5_pong_interrupt, IRQF_TRIGGER_RISING | IRQF_ONESHOT,
			"q6v5 pong", q6v5);
	if (ret)
		pr_err("failed to acquire pong IRQ\n");

	init_completion(&q6v5->ping_done);
	return ret;
}
EXPORT_SYMBOL_GPL(ping_subsystem_init);

/**
 * qcom_q6v5_init() - initializer of the q6v5 common struct
 * @q6v5:	handle to be initialized
 * @pdev:	platform_device reference for acquiring resources
 * @rproc:	associated remoteproc instance
 * @crash_reason: SMEM id for crash reason string, or 0 if none
 * @load_state: load state resource string
 * @handover:	function to be called when proxy resources should be released
 *
 * Return: 0 on success, negative errno on failure
 */
int qcom_q6v5_init(struct qcom_q6v5 *q6v5, struct platform_device *pdev,
		   struct rproc *rproc,  int crash_reason, int crash_stack,
		   unsigned int smem_host_id, const char *load_state, bool early_boot,
		   void (*handover)(struct qcom_q6v5 *q6v5))
{
	int ret;

	q6v5->rproc = rproc;
	q6v5->dev = &pdev->dev;
	q6v5->crash_reason = crash_reason;
	q6v5->crash_stack = crash_stack;
	q6v5->smem_host_id = smem_host_id;
	q6v5->handover = handover;
	q6v5->early_boot = early_boot;
	q6v5->ssr_subdev = NULL;

	init_completion(&q6v5->start_done);
	init_completion(&q6v5->stop_done);

	/*
	 * Read back the smp2p slave bits to check if the Subsystem has been
	 * brought out of reset by another entitiy before kernel entry
	 */
	if (q6v5->early_boot) {
		init_completion(&q6v5->subsys_booted);
		rproc->state = RPROC_DETACHED;
		ret = ping_subsystem_init(q6v5, pdev);
		if (ret) {
			dev_err(&pdev->dev, "Unable to find ping/pong bits\n");
			return ret;
		}
	}

	q6v5->wdog_irq = platform_get_irq_byname(pdev, "wdog");
	if (q6v5->wdog_irq < 0)
		return q6v5->wdog_irq;

	ret = devm_request_threaded_irq(&pdev->dev, q6v5->wdog_irq,
					NULL, q6v5_wdog_interrupt,
					IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					"q6v5 wdog", q6v5);
	if (ret) {
		dev_err(&pdev->dev, "failed to acquire wdog IRQ\n");
		return ret;
	}

	q6v5->fatal_irq = platform_get_irq_byname(pdev, "fatal");
	if (q6v5->fatal_irq < 0)
		return q6v5->fatal_irq;

	ret = devm_request_threaded_irq(&pdev->dev, q6v5->fatal_irq,
					NULL, q6v5_fatal_interrupt,
					IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					"q6v5 fatal", q6v5);
	if (ret) {
		dev_err(&pdev->dev, "failed to acquire fatal IRQ\n");
		return ret;
	}

	q6v5->ready_irq = platform_get_irq_byname(pdev, "ready");
	if (q6v5->ready_irq < 0)
		return q6v5->ready_irq;

	ret = devm_request_threaded_irq(&pdev->dev, q6v5->ready_irq,
					NULL, q6v5_ready_interrupt,
					IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					"q6v5 ready", q6v5);
	if (ret) {
		dev_err(&pdev->dev, "failed to acquire ready IRQ\n");
		return ret;
	}

	q6v5->handover_irq = platform_get_irq_byname(pdev, "handover");
	if (q6v5->handover_irq < 0)
		return q6v5->handover_irq;

	ret = devm_request_threaded_irq(&pdev->dev, q6v5->handover_irq,
					NULL, q6v5_handover_interrupt,
					IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					"q6v5 handover", q6v5);
	if (ret) {
		dev_err(&pdev->dev, "failed to acquire handover IRQ\n");
		return ret;
	}
	disable_irq(q6v5->handover_irq);

	q6v5->stop_irq = platform_get_irq_byname(pdev, "stop-ack");
	if (q6v5->stop_irq < 0)
		return q6v5->stop_irq;

	ret = devm_request_threaded_irq(&pdev->dev, q6v5->stop_irq,
					NULL, q6v5_stop_interrupt,
					IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					"q6v5 stop", q6v5);
	if (ret) {
		dev_err(&pdev->dev, "failed to acquire stop-ack IRQ\n");
		return ret;
	}

	q6v5->state = devm_qcom_smem_state_get(&pdev->dev, "stop", &q6v5->stop_bit);
	if (IS_ERR(q6v5->state)) {
		dev_err(&pdev->dev, "failed to acquire stop state\n");
		return PTR_ERR(q6v5->state);
	}

	q6v5->load_state = devm_kstrdup_const(&pdev->dev, load_state, GFP_KERNEL);
	q6v5->qmp = qmp_get(&pdev->dev);
	if (IS_ERR(q6v5->qmp)) {
		if (PTR_ERR(q6v5->qmp) != -ENODEV)
			return dev_err_probe(&pdev->dev, PTR_ERR(q6v5->qmp),
					     "failed to acquire load state\n");
		q6v5->qmp = NULL;
	} else if (!q6v5->load_state) {
		if (!load_state)
			dev_err(&pdev->dev, "load state resource string empty\n");

		qmp_put(q6v5->qmp);
		return load_state ? -ENOMEM : -EINVAL;
	}

	q6v5->path = devm_of_icc_get(&pdev->dev, "rproc_ddr");
	if (IS_ERR(q6v5->path)) {
		if (PTR_ERR(q6v5->path) != -ENODATA) {
			return dev_err_probe(&pdev->dev, PTR_ERR(q6v5->path),
				     "failed to acquire rproc_ddr interconnect path\n");
		}
		q6v5->path = NULL;
	}

	q6v5->crypto_path = devm_of_icc_get(&pdev->dev, "crypto_ddr");
	if (IS_ERR(q6v5->crypto_path)) {
		if (PTR_ERR(q6v5->crypto_path) != -ENODATA) {
			return dev_err_probe(&pdev->dev, PTR_ERR(q6v5->crypto_path),
				     "failed to acquire crypto_ddr interconnect path\n");
		}
		q6v5->crypto_path = NULL;
	}

	q6v5->cnoc_path = devm_of_icc_get(&pdev->dev, "rproc_cnoc");
	if (IS_ERR(q6v5->cnoc_path)) {
		if (PTR_ERR(q6v5->cnoc_path) != -ENODATA) {
			return dev_err_probe(&pdev->dev, PTR_ERR(q6v5->cnoc_path),
				     "failed to acquire rproc_cnoc interconnect path\n");
		}
		q6v5->cnoc_path = NULL;
	}

	INIT_WORK(&q6v5->crash_handler, qcom_q6v5_crash_handler_work);

#ifdef CONFIG_QCOM_CRASH_SYMBOL_MATCH
	q6v5->symbol_tree = RB_ROOT;
	q6v5->symtab_uuid[0] = '\0';
	INIT_WORK(&q6v5->symbol_loader, symbol_loader_work);
#endif
	return 0;
}
EXPORT_SYMBOL_GPL(qcom_q6v5_init);

/**
 * qcom_q6v5_deinit() - deinitialize the q6v5 common struct
 * @q6v5:	reference to qcom_q6v5 context to be deinitialized
 */
void qcom_q6v5_deinit(struct qcom_q6v5 *q6v5)
{
#ifdef CONFIG_QCOM_CRASH_SYMBOL_MATCH
	cancel_work_sync(&q6v5->symbol_loader);
	free_symbol_tree(q6v5);
#endif
	qmp_put(q6v5->qmp);
}
EXPORT_SYMBOL_GPL(qcom_q6v5_deinit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Qualcomm Peripheral Image Loader for Q6V5");
