/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#ifndef _HCALL_CRASH_CLEANER_H
#define _HCALL_CRASH_CLEANER_H

#include <linux/err.h>
#include <linux/types.h>

#include <linux/gunyah/hcall_common.h>
#include <linux/gunyah/gh_common.h>
#include <asm/gunyah/hcall.h>

static inline int gunyah_hypercall_get_sdei_error(u64 *flags)
{
	int ret;
	struct gh_hcall_resp _resp = { 0 };

	ret = _gh_hcall(0x6080, (struct gh_hcall_args){}, &_resp);

	if (!ret && flags)
		*flags = _resp.resp1;

	return ret;
}

#endif
