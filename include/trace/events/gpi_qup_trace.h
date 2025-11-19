/* SPDX-License-Identifier: GPL-2.0
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#undef TRACE_SYSTEM
#define TRACE_SYSTEM gpi_qup_trace

#if !defined(_TRACE_QUP_GPI_TRACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_QUP_GPI_TRACE_H

#include <linux/tracepoint.h>
#include "qup_trace_common.h"

DEFINE_QUP_LOG_EVENT(gpi_log_info);

#endif /* _TRACE_QUP_GPI_TRACE_H */

/* This part must be outside protection */
#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH trace/events
#define TRACE_INCLUDE_FILE gpi_qup_trace
#include <trace/define_trace.h>
