/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#ifndef _CPU_MONITOR_H
#define _CPU_MONITOR_H

#include <linux/types.h>

struct cpu_monitor_info;

#define DEVICE_NAME "cpu_msc"
#define CPU_MPAM_IOC_MAGIC 'C'
#define GET_CPU_MPAM_MSC_OFFSET \
	_IOR(CPU_MPAM_IOC_MAGIC, 0x01, struct cpu_monitor_info)

#ifndef MPAM_MAX_RETRY
#define MPAM_MAX_RETRY 5000
#endif

enum cpu_monitor_type {
	CAPTURE_STATUS = 0,
	LAST_CAPTURE_TIME,
	CSU_MON,
	MBW_MON,
	MAX_CPU_MON_TYPES,
};

struct cpu_monitor_info {
	enum cpu_monitor_type type;
	unsigned int part_id;
	unsigned int offset;
	unsigned int data_size;
};

#endif /* _CPU_MONITOR_H */
