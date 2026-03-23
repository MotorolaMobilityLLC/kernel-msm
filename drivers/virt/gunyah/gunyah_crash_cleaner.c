// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/notifier.h>
#include <linux/panic_notifier.h>
#include <linux/atomic.h>
#include <linux/gunyah/gh_rm_drv.h>
#include <linux/gunyah/gh_rm_polling.h>
#include <linux/gunyah/gunyah_crash_cleaner.h>
#include "hcall_crash_cleaner.h"

/* SDEI error flags */
#define GUNYAH_SDEI_FLAG_UNKNOWN	0
#define GUNYAH_SDEI_FLAG_USER		1
#define GUNYAH_SDEI_FLAG_WDT		2

static ATOMIC_NOTIFIER_HEAD(gunyah_crash_cleaner_notifier_list);
static atomic_t crash_cleaner_called = ATOMIC_INIT(0);

static int call_crash_cleaner_cb(unsigned long val, void *v)
{
	int ret;

	/* Ensure callback is only executed once */
	if (atomic_cmpxchg(&crash_cleaner_called, 0, 1) != 0) {
		pr_info("Crash cleaner callback already executed, skipping event %lu\n",
			val);
		return NOTIFY_DONE;
	}

	gh_rm_polling_enable();

	ret = atomic_notifier_call_chain(&gunyah_crash_cleaner_notifier_list,
					 val, v);
	if (ret & NOTIFY_STOP_MASK)
		pr_warn("Crash cleaner notifier chain stopped with event %lu\n",
			val);

	return ret;
}

int gunyah_crash_cleaner_sdei(void)
{
	unsigned long event;
	u64 flags = 0;
	int ret;

	ret = gunyah_hypercall_get_sdei_error(&flags);
	if (ret) {
		pr_err("Failed to get SDEI error info: %d\n", ret);
		event = GUNYAH_CRASH_EVT_UNKNOWN;
		goto notify;
	}

	switch (flags) {
	case GUNYAH_SDEI_FLAG_UNKNOWN:
		event = GUNYAH_CRASH_EVT_UNKNOWN;
		pr_err("Unknown SDEI event triggered\n");
		return 0;
	case GUNYAH_SDEI_FLAG_USER:
		event = GUNYAH_CRASH_EVT_SDEI_USER;
		panic("Force stop SDEI triggered");
		break;
	case GUNYAH_SDEI_FLAG_WDT:
		pr_crit("Gunyah WDT SDEI triggered\n");
		event = GUNYAH_CRASH_EVT_SDEI_WDT;
		break;
	default:
		pr_warn("Unknown SDEI flag: %llu\n", flags);
		event = GUNYAH_CRASH_EVT_UNKNOWN;
		return 0;
	}

notify:
	return call_crash_cleaner_cb(event, NULL);
}
EXPORT_SYMBOL_GPL(gunyah_crash_cleaner_sdei);

static int gunyah_crash_cleaner_panic_notifier(struct notifier_block *nb,
					       unsigned long action, void *data)
{
	call_crash_cleaner_cb(GUNYAH_CRASH_EVT_PANIC, NULL);
	return NOTIFY_OK;
}

static struct notifier_block gunyah_crash_cleaner_nb = {
	.notifier_call = gunyah_crash_cleaner_panic_notifier,
};

int gunyah_crash_cleaner_register(struct notifier_block *nb)
{
	if (!nb || !nb->notifier_call)
		return -EINVAL;

	return atomic_notifier_chain_register(
		&gunyah_crash_cleaner_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(gunyah_crash_cleaner_register);

void gunyah_crash_cleaner_unregister(struct notifier_block *nb)
{
	if (!nb)
		return;

	atomic_notifier_chain_unregister(&gunyah_crash_cleaner_notifier_list,
					 nb);
}
EXPORT_SYMBOL_GPL(gunyah_crash_cleaner_unregister);

static int __init gunyah_crash_cleaner_init(void)
{
	int ret;

	ret = atomic_notifier_chain_register(&panic_notifier_list,
					     &gunyah_crash_cleaner_nb);
	if (ret)
		pr_err("Failed to register panic notifier: %d\n", ret);

	return ret;
}

static void __exit gunyah_crash_cleaner_exit(void)
{
	atomic_notifier_chain_unregister(&panic_notifier_list,
					 &gunyah_crash_cleaner_nb);
}

module_init(gunyah_crash_cleaner_init);
module_exit(gunyah_crash_cleaner_exit);

MODULE_DESCRIPTION("Qualcomm Technologies, Inc. Gunyah Crash Cleanup Driver");
MODULE_LICENSE("GPL");
