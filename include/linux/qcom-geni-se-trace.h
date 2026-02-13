/* SPDX-License-Identifier: GPL-2.0
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QCOM_GENI_SE_TRACE_H
#define _QCOM_GENI_SE_TRACE_H

#include <linux/device.h>
#include <linux/stdarg.h>
#include <linux/string.h>

/* Log levels for FTRACE */
#define LOG_LVL_ERROR          0
#define LOG_LVL_WARN           1
#define LOG_LVL_INFO           2
#define LOG_LVL_DEBUG          3
#define LOG_LVL_MAX            4

#define MAX_MSG_LEN 256

/* Forward declarations for trace functions */
void trace_spi_geni_log_info(struct device *dev, const char *msg);
void trace_i2c_log_info(struct device *dev, const char *msg);
void trace_gpi_log_info(struct device *dev, const char *msg);
void trace_serial_log_info(struct device *dev, const char *msg);

/**
 * geni_trace_log() - Common trace logging function for GENI drivers
 * @dev: Device pointer
 * @driver_name: Name of the driver (e.g., "i2c", "gpi", "spi")
 * @fmt: Format string
 * @...: Variable arguments
 *
 * This function provides a unified trace logging mechanism that can be used
 * by all GENI drivers. It calls the appropriate trace event based on the
 * driver name to enable ftrace functionality.
 */
static inline void geni_trace_log(struct device *dev, const char *driver_name,
				  const char *fmt, ...)
{
	va_list args;
	char msg[MAX_MSG_LEN];

	/* Skip trace logging if device pointer is NULL */
	if (!dev)
		return;

	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);

	/* Call appropriate trace event based on driver type */
	if (strcmp(driver_name, "spi") == 0) {
		trace_spi_geni_log_info(dev, msg);
	} else if (strcmp(driver_name, "i2c") == 0) {
		trace_i2c_log_info(dev, msg);
	} else if (strcmp(driver_name, "gpi") == 0) {
		trace_gpi_log_info(dev, msg);
	} else if (strcmp(driver_name, "serial") == 0) {
		trace_serial_log_info(dev, msg);
	} else {
		/* Fallback to debug logging for unknown drivers */
		dev_dbg(dev, "[%s] %s", driver_name, msg);
	}
}

#endif /* _QCOM_GENI_SE_TRACE_H */
