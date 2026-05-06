/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QCOM_CPU_MPAM_H
#define _QCOM_CPU_MPAM_H

#if IS_ENABLED(CONFIG_QTI_CPU_MPAM_INTERFACE)
int cpu_mpam_find_monitor_by_part_id(int part_id);
int cpu_mpam_find_part_by_monitor_id(int mon_id);
struct resource *get_cpu_mpam_res(void);
#else
static inline int cpu_mpam_find_monitor_by_part_id(int part_id) { return -EFAULT; }
static inline int cpu_mpam_find_part_by_monitor_id(int mon_id) { return -EFAULT; }
static inline struct resource *get_cpu_mpam_res(void) { return NULL; };
#endif

#endif /* _QCOM_CPU_MPAM_H */
