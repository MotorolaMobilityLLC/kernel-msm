/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * QFAST (Qualcomm Frame Aware Scaling Technology) - Public API
 *
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _MSM_PERF_QFAST_H
#define _MSM_PERF_QFAST_H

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
