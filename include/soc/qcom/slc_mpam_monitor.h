/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#ifndef _SLC_MPAM_MONITOR_H
#define _SLC_MPAM_MONITOR_H

int get_slc_monitor_info(void *mon_info, int mon_idx);
int slc_mpam_cdev_init(struct platform_device *pdev);
int slc_mpam_cdev_remove(struct platform_device *pdev);

#endif /* _SLC_MPAM_MONITOR_H */
