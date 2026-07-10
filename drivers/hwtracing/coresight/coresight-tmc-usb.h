/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _CORESIGHT_TMC_USB_H
#define _CORESIGHT_TMC_USB_H

#include <linux/amba/bus.h>
#include <linux/usb/usb_qdss.h>

#define TMC_USB_BAM_PIPE_INDEX	0
#define TMC_USB_BAM_NR_PIPES	2

enum tmc_etr_usb_mode {
	TMC_ETR_USB_NONE,
	TMC_ETR_USB_SW,
};

/**
 * struct tmc_usb_data - TMC ETR USB transport state
 * @usbch:              USB QDSS channel handle, opened via usb_qdss_open()
 * @usb_mode:           transfer mode (TMC_ETR_USB_NONE or TMC_ETR_USB_SW)
 * @tmcdrvdata:         back-pointer to the parent TMC driver data
 * @data_overwritten:   true if the ETR buffer wrapped and data was overwritten
 * @etr_enabled_usb_dis: true if ETR was enabled when USB disconnect occurred,
 *                      used to re-enable on reconnect
 * @drop_data_size:     total bytes dropped due to USB back-pressure
 * @usb_buf_size:       size of the ETR buffer used in USB SW mode
 */
struct tmc_usb_data {
	struct usb_qdss_ch	*usbch;
	enum tmc_etr_usb_mode	usb_mode;
	struct tmc_drvdata	*tmcdrvdata;
	bool			data_overwritten;
	bool			etr_enabled_usb_dis;
	u64			drop_data_size;
	u32			usb_buf_size;
};

extern int tmc_usb_pre_enable(struct tmc_usb_data *usb_data);
extern int tmc_usb_enable(struct tmc_usb_data *usb_data);
extern void tmc_usb_disable(struct tmc_usb_data *usb_data);

#endif
