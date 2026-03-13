/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef __QCOM_SYSMON_SUBSYSTEM_STATS_IOCTL_H__
#define __QCOM_SYSMON_SUBSYSTEM_STATS_IOCTL_H__

#include <linux/types.h>

/**
 * struct smem_bw_stats_ioctl - IOCTL payload for bandwidth statistics
 *
 * This structure is used by user space to retrieve bandwidth monitoring
 * statistics from the kernel via IOCTL.
 *
 * Bandwidth statistics capability mask:
 *
 * Each bit in @bw_stats_driver_capability_mask indicates whether the
 * corresponding field in this structure is valid and supported by the
 * kernel driver.
 *
 * Bit 0 (BIT(0)) represents the default capability set, which covers
 * the following fields:
 *   - bw_sample_in_kbps
 *   - sampling_window_in_ms
 *   - accum_bw_mon_val
 *   - last_updated_timestamp
 *   - current_timestamp
 *
 * Additional bits may be defined in the future to indicate optional or
 * extended bandwidth monitoring capabilities.
 *
 * @struct_size:
 *      Size of this structure in bytes. Used for ABI compatibility checks
 *      between user space and kernel.
 *
 * @bw_stats_driver_capability_mask:
 *      Bitmask indicating the bandwidth statistics capabilities supported
 *      by the kernel driver.
 *
 * @bw_sample_in_kbps:
 *      Latest computed average bandwidth sample in kilobits per second (kbps).
 *
 * @sampling_window_in_ms:
 *      Sampling window duration (in milliseconds) used to compute the
 *      average BW_MON value.
 *
 * @accum_bw_mon_val:
 *      Total accumulated bandwidth value in bytes since accumulation began.
 *
 * @last_updated_timestamp:
 *      Timestamp indicating when the bandwidth statistics were last updated
 *      in SMEM.
 *
 * @current_timestamp:
 *      Timestamp captured when the bandwidth statistics were read from SMEM.
 */
struct smem_bw_stats_ioctl {
	__u32 struct_size;

	__u32 bw_stats_driver_capability_mask;

	__u32 bw_sample_in_kbps;

	__u32 sampling_window_in_ms;

	__u64 accum_bw_mon_val;

	__u64 last_updated_timestamp;

	__u64 current_timestamp;
};

/* BitMask Flag for BW stats default capability set */
#define BWMON_STATS_DEFAULT_FEATURE_MASK	0x1

/* Device name for SUBSYSTEM STATS */
#define SUBSYSTEMSTATS_DEVICE_NAME             "/dev/sysmon_subsystem_stats"

/* IOCTL to get HMX utilization */
#define HVX_UTILIZATION_QUERY _IOR('q', 1, u32)
/* IOCTL to get HVX utilization */
#define HMX_UTILIZATION_QUERY _IOR('q', 2, u32)
/* IOCTL to get q6 utilization */
#define Q6_CDSP_UTILIZATION _IOR('q', 3, u32)
/* IOCTL to get HLX utilization */
#define HLX_UTILIZATION_QUERY _IOR('q', 4, u32)
/* IOCTL to get BandWidth stats */
#define Q6_CDSP_BWMON_STATS _IOWR('q', 5, struct smem_bw_stats_ioctl)

#endif /* __QCOM_SUBSYSTEMSTATS_H__ */
