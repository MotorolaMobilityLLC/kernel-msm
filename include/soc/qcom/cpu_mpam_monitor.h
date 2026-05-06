/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#ifndef _CPU_MPAM_MONITOR_H
#define _CPU_MPAM_MONITOR_H

int get_cpu_monitor_info(void *mon_info, int msc_id);
int cpu_mpam_cdev_init(struct platform_device *pdev, int mpam_msc_cnt,
		       struct monitors_value *mpam_mon_base);
int cpu_mpam_cdev_remove(struct platform_device *pdev);

#endif /* _CPU_MPAM_MONITOR_H */
