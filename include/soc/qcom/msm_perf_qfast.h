/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * QFAST (Qualcomm Frame Aware Scaling Technology) - Public API
 *
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _MSM_PERF_QFAST_H
#define _MSM_PERF_QFAST_H

#include <linux/types.h>
#include <linux/sched.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/wait.h>
#include <linux/mutex.h>
#include <linux/hrtimer.h>
#include <linux/pid.h>
#include <linux/cpufreq.h>
#include <linux/rcupdate.h>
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

/**
 * init_qfast_dev() - Initialize QFAST dev&sys interface
 *
 * Initialize the QFAST device.
 *
 * Return: 0 on success, negative error code on failure
 */
int init_qfast_dev(struct kobject *parent);

/**
 * exit_qfast_dev() - Cleanup QFAST dev&sys interface
 *
 * Cleanup and remove the QFAST device.
 * Stops worker thread, frees resources, and removes driver nodes.
 *
 */
void exit_qfast_dev(void);

#endif  /* _MSM_PERF_QFAST_H */
