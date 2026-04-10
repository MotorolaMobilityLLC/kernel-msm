/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#ifndef _SLC_MONITOR_H
#define _SLC_MONITOR_H

#include <linux/types.h>

struct slc_monitor_info;

#define DEVICE_NAME "slc_msc"
#define SLC_MPAM_IOC_MAGIC 'S'
#define GET_SLC_MPAM_MSC_OFFSET \
	_IOR(SLC_MPAM_IOC_MAGIC, 0x01, struct slc_monitor_info)

#ifndef MAX_SHARED_MEM_RETRY_CNT
#define MAX_SHARED_MEM_RETRY_CNT 5000
#endif
#ifndef MAX_SHARED_MATCH_SEQ_CNT
#define MAX_SHARED_MATCH_SEQ_CNT 10
#endif

enum slc_monitor_type {
	MATCH_SEQ_STATUS = 0,
	LAST_CAPTURE_TIME,
	NUM_CACHE_LINES,
	NUM_RD_MISSES,
	SLC_FE_BYTES,
	SLC_BE_BYTES,
	SLC_FE_BYTES_R,
	SLC_FE_BYTES_W,
	SLC_BE_BYTES_R,
	SLC_BE_BYTES_W,
	SLC_TOTAL_FE,
	SLC_TOTAL_BE,
	MAX_SLC_MON_TYPES,
};

struct slc_monitor_info {
	enum slc_monitor_type type;
	unsigned int client_id;
	unsigned int part_id;
	unsigned int offset;
	unsigned int data_size;
};

#endif /* _SLC_MONITOR_H */
