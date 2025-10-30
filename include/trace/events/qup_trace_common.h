/* SPDX-License-Identifier: GPL-2.0
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QUP_TRACE_COMMON_H
#define _QUP_TRACE_COMMON_H

#include <linux/tracepoint.h>
#include <linux/device.h>
#include <linux/string.h>
#include <linux/stdarg.h>

/* Log levels for FTRACE */
#define LOG_LVL_ERROR          0
#define LOG_LVL_WARN           1
#define LOG_LVL_INFO           2
#define LOG_LVL_DEBUG          3
#define LOG_LVL_MAX            4

#define MAX_MSG_LEN 256

/* Macro to define QUP log events */
#define DEFINE_QUP_LOG_EVENT(name)					\
TRACE_EVENT(name,							\
	TP_PROTO(struct device *dev, const char *msg),			\
	TP_ARGS(dev, msg),						\
	TP_STRUCT__entry(						\
		__string(device_name, dev_name(dev))			\
		__string(message, msg)					\
	),								\
	TP_fast_assign(							\
		__assign_str(device_name);				\
		__assign_str(message);					\
	),								\
	TP_printk("%s: %s", __get_str(device_name),			\
		  __get_str(message))					\
)

/* Macro to declare QUP info event class */
#define DECLARE_QUP_INFO_EVENT_CLASS(name)				\
DECLARE_EVENT_CLASS(name,						\
	TP_PROTO(struct device *dev, const char *string1,		\
		char *string2),						\
	TP_ARGS(dev, string1, string2),					\
	TP_STRUCT__entry(						\
		__string(device_name, dev_name(dev))			\
		__string(str1, string1)					\
		__string(str2, string2)					\
	),								\
	TP_fast_assign(							\
		__assign_str(device_name);				\
		__assign_str(str1);					\
		__assign_str(str2);					\
	),								\
	TP_printk("%s: %s %s", __get_str(device_name),			\
		__get_str(str1), __get_str(str2))			\
)

#endif /* _QUP_TRACE_COMMON_H */
