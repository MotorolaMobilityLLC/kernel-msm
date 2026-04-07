/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef __QCOM_MSM_PERF_QFAST_IOCTL_H__
#define __QCOM_MSM_PERF_QFAST_IOCTL_H__

#include <linux/types.h>
#include <linux/ioctl.h>

/*
 * IOCTL magic number and commands
 */
#define QFAST_IOC_MAGIC		'g'

/**
 * struct GFRInfo - GFR hint information
 * @boost_level: Boost level (0 to 3)
 *                0: No boost (used to release GFR boost)
 *                1: GFR level_1 boost
 *                2: GFR level_2 boost
 *                3: GFR level_3 boost
 * @headroom: Headroom value (reserved for future use)
 * @extra_freq: Extra boost freq to replace default mapped value.
 */
struct GFRInfo {
	int boost_level;
	int headroom;
	int extra_freq;
};

/*
 * IOCTL commands for QFAST events
 *
 * QFAST_GFR_HINT: Send GFR boost hint to kernel
 *   - Takes struct GFRInfo as parameter
 *   - Returns 0 on success, negative error code on failure
 */
#define QFAST_GFR_HINT		_IOW(QFAST_IOC_MAGIC, 1, struct GFRInfo)

#endif  /* __QCOM_MSM_PERF_QFAST_IOCTL_H__ */
