/* SPDX-License-Identifier: GPL-2.0
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#undef TRACE_SYSTEM
#define TRACE_SYSTEM qup_i2c_trace

#if !defined(_TRACE_QUP_I2C_TRACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_QUP_I2C_TRACE_H

#include <linux/tracepoint.h>
#include "qup_trace_common.h"

DEFINE_QUP_LOG_EVENT(i2c_log_info);

DECLARE_QUP_INFO_EVENT_CLASS(i2c_info_event);

DEFINE_EVENT(i2c_info_event, i2c_info,
	     TP_PROTO(struct device *dev, const char *string1, char *string2),
	     TP_ARGS(dev, string1, string2)
);

#endif /* _TRACE_QUP_I2C_TRACE_H */

/* This part must be outside protection */
#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH trace/events
#define TRACE_INCLUDE_FILE qup_i2c_trace
#include <trace/define_trace.h>
