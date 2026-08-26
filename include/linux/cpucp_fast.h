/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _CPUCP_FAST_H
#define _CPUCP_FAST_H

#if IS_ENABLED(CONFIG_QCOM_CPUCP_FAST)
int cpucp_fast_get_hbpm_mitigation(int clkdom);
#else
static inline int cpucp_fast_get_hbpm_mitigation(int clkdom)
{
	return 0;
}
#endif

#endif /* _CPUCP_FAST_H */
