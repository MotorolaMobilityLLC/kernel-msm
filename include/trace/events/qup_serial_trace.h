/* SPDX-License-Identifier: GPL-2.0
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM qup_serial_trace

#if !defined(_TRACE_QUP_SERIAL_TRACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_QUP_SERIAL_TRACE_H

#include <linux/tracepoint.h>
#include "qup_trace_common.h"

DEFINE_QUP_LOG_EVENT(serial_log_info);

#endif /* _TRACE_QUP_SERIAL_TRACE_H */

/* This part must be outside protection */
#include <trace/define_trace.h>
