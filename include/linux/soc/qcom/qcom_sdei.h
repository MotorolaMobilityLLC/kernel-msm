/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QCOM_SDEI_H
#define _QCOM_SDEI_H

enum sdei_wdg_bite_case {
	SDEI_CASE_UNKNOWN = 0,
	SDEI_CASE_SENT_BY_USER = 1,
	SDEI_CASE_VIRTUAL_WATCHDOG_BITE = 2,
	SDEI_CASE_SENT_BY_EL3 = 3,
};

#if IS_ENABLED(CONFIG_QCOM_SDEI)
int qcom_sdei_shared_reset(void);
void qcom_sdei_stack_dump(void);
#else
static inline int qcom_sdei_shared_reset(void)
{
	return 0;
}

static inline void qcom_sdei_stack_dump(void) { };
#endif

#endif
