/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef __QCOM_CPUCTL_H__
#define __QCOM_CPUCTL_H__

#include <linux/types.h>

#if IS_ENABLED(CONFIG_QCOM_CPUCTL)
/**
 * qcom_cpuctl_set_kernel_hint() - Enable/disable CPUCP's adaptive prefetch
 *                                  throttle override via an in-kernel hint.
 * @enable: nonzero to enable the override (cluster profile 1), zero to
 *          disable it (profile 0 / override never engages).
 *
 * Not intended to be called directly -- qcom_cpuctl.ko loads after
 * sched-walt.ko, so a caller like WALT cannot take a build-time/
 * EXPORT_SYMBOL_GPL dependency on it without creating a circular module
 * dependency. qcom_cpuctl registers this function with WALT via
 * walt_register_cpuctl_hint_cb() (include/linux/sched/walt.h) once its
 * fastchannel register is mapped; WALT invokes it through that callback,
 * not this symbol.
 *
 * A direct fastchannel register writes avoids SCMI transaction, no blocking,
 * safe to call from any context including non-sleepable scheduler paths.
 * If the HLOS has already claimed an explicit 0-100 throttle level (i.e. its
 * vote does not read back as CPUCTL_PREFETCH_CTL_ADAPTIVE), cpucp ignores
 * this hint and leaves that vote untouched.
 *
 * Return: 0 on success, -ENODEV if the fastchannel register wasn't mapped
 *         (qcom-cpuctl not probed, or cpucp didn't advertise a fastchannel
 *         address).
 */
int qcom_cpuctl_set_kernel_hint(u8 enable);
#else
static inline int qcom_cpuctl_set_kernel_hint(u8 enable)
{
	return -EOPNOTSUPP;
}
#endif

#endif /* __QCOM_CPUCTL_H__ */
