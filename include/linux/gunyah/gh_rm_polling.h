/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef __GH_RM_POLLING_H
#define __GH_RM_POLLING_H

#include <linux/types.h>

struct gunyah_rm;

void gh_rm_polling_enable(void);
bool gh_rm_polling_is_enabled(void);
int gh_rm_polling_call(struct gunyah_rm *rm, u32 message_id,
		       const void *req_buf, size_t req_buf_size,
		       void **resp_buf, size_t *resp_buf_size);

#endif
