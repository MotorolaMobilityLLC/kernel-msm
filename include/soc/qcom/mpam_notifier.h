/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QCOM_MPAM_NOTIFIER_H
#define _QCOM_MPAM_NOTIFIER_H

#include <linux/types.h>
#include <linux/notifier.h>

struct slc_notifier_priv {
	uint32_t curr_gear;
	uint32_t target_gear;
	int client_id;
	int part_id;
	bool tcm_alloc_notifier;
};

enum mpam_notifier_type {
	MPAM_PRE_NOTIFIER = 0,
	MPAM_POST_NOTIFIER,
	MPAM_TYPE_MAX,
};

int qcom_mpam_register_notifier(void *mpam_msc, const char *client_name,
				struct notifier_block *nb);
int qcom_mpam_unregister_notifier(void *mpam_msc, const char *client_name,
				  struct notifier_block *nb);

/*
 * MPAM_PRE_NOTIFIER acquires the per-client mutex; MPAM_POST_NOTIFIER
 * releases it.  Every PRE call MUST be paired with a POST call regardless
 * of the PRE return value, otherwise the mutex is left permanently held.
 */
int qcom_mpam_notifier_call_chain(unsigned int client_id, unsigned long event,
				  void *data);
void __init qcom_mpam_notifier_init(void);

#endif /* _QCOM_MPAM_NOTIFIER_H */
