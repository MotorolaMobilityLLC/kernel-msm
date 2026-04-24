/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QCOM_FDCVS_H_
#define _QCOM_FDCVS_H_

#define DDR_BOOST_PROFILE_VALUE 0xB191F
#define NUM_AVAILABlE_PROFILE 4
#define DEFAULT_PROFILE_INDEX 0
#define PROFILE_INDEX_MASK 0xF
#define MAX_QMP_MSG_SIZE 0x64
#define DEFAULT_INTERVAL 0
#define BUF_SIZE 100

struct fdcvs_platform_data {
	struct mutex lock;
	struct qmp *qmp;
	u32 profile_index;
	u32 pre_profile_index;
	u32 pre_boost_profile_index;
	u32 profile_interval;
	u32 ib_tuning;
	void __iomem *base;
	ktime_t last_enable_time;
	ktime_t last_disable_time;
};

#if IS_ENABLED(CONFIG_QCOM_FDCVS)
int qcom_fdcvs_bwmon_update(bool need_boost);
#else
int qcom_fdcvs_bwmon_update(bool need_boost)
{
	return -ENODEV;
}
#endif
#endif /* _QCOM_FDCVS_H_ */
