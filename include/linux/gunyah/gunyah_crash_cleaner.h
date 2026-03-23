/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#ifndef GUNYAH_CRASH_CLEANER_H
#define GUNYAH_CRASH_CLEANER_H

#include <linux/notifier.h>
#include <linux/errno.h>

enum gunyah_crash_event {
	GUNYAH_CRASH_EVT_UNKNOWN = 0,
	GUNYAH_CRASH_EVT_PANIC,
	GUNYAH_CRASH_EVT_SDEI_WDT,
	GUNYAH_CRASH_EVT_SDEI_USER,
};

#if IS_ENABLED(CONFIG_GUNYAH_CRASH_CLEANER)
int gunyah_crash_cleaner_register(struct notifier_block *nb);
void gunyah_crash_cleaner_unregister(struct notifier_block *nb);
int gunyah_crash_cleaner_sdei(void);
#else
static inline int gunyah_crash_cleaner_register(struct notifier_block *nb)
{
	return -ENODEV;
}

static inline void gunyah_crash_cleaner_unregister(struct notifier_block *nb)
{
}

static inline int gunyah_crash_cleaner_sdei(void)
{
	return 0;
}
#endif /* IS_ENABLED(CONFIG_GUNYAH_CRASH_CLEANER) */
#endif // GUNYAH_CRASH_CLEANER_H
