// SPDX-License-Identifier: GPL-2.0-only

/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#include <linux/ipc_logging.h>
#include <linux/mhi.h>
#include <linux/mod_devicetable.h>

/* IPC log markers for bootup logger */
#define DLOG "Dev->Host: "
#define HLOG "Host: "

#define MHI_BOOT_LOG_PAGES (25)
#define MHI_BOOT_DEFAULT_RX_LEN (0x1000)

struct mhi_ctxt {
	void *boot_ipc_log;
	size_t boot_len;
};

static const struct mhi_device_id mhi_bl_match_table[] = {
	{ .chan = "BL", .driver_data = MHI_BOOT_DEFAULT_RX_LEN },
	{},
};

static int mhi_bl_queue_inbound(struct mhi_device *mhi_dev, size_t len)
{
	void *buf;
	int nr_trbs, ret, i;

	nr_trbs = mhi_get_free_desc_count(mhi_dev, DMA_FROM_DEVICE);
	for (i = 0; i < nr_trbs; i++) {
		buf = kmalloc(len, GFP_KERNEL);
		if (!buf) {
			ret = -ENOMEM;
			goto err_flush;
		}

		ret = mhi_queue_buf(mhi_dev, DMA_FROM_DEVICE, buf, len, MHI_EOT);
		if (ret) {
			kfree(buf);
			goto err_flush;
		}
	}

	return 0;

err_flush:
	mhi_unprepare_from_transfer(mhi_dev);
	return ret;
}

static int mhi_bl_probe(struct mhi_device *mhi_dev,
			const struct mhi_device_id *id)
{
	struct mhi_controller *mhi_cntrl = mhi_dev->mhi_cntrl;
	struct mhi_ctxt *ctxt;
	int ret;

	ctxt = devm_kzalloc(&mhi_dev->dev, sizeof(*ctxt), GFP_KERNEL);
	if (!ctxt)
		return -ENOMEM;

	dev_set_drvdata(&mhi_dev->dev, ctxt);
	ctxt->boot_len = id->driver_data;
	ctxt->boot_ipc_log = ipc_log_context_create(MHI_BOOT_LOG_PAGES,
			dev_name(&mhi_dev->dev), 0);

	if (!ctxt->boot_ipc_log) {
		dev_err(&mhi_dev->dev, "Failed to create the boot ipc log\n");
		return -ENODEV;
	}

	ipc_log_string(ctxt->boot_ipc_log, HLOG
		       "Entered SBL, %s ID:0x%x\n", mhi_cntrl->session_id ? "Session" : "Sequence",
		       mhi_cntrl->session_id ? mhi_cntrl->session_id : mhi_cntrl->sequence_id);

	ret = mhi_prepare_for_transfer(mhi_dev);
	if (ret)
		return ret;

	return mhi_bl_queue_inbound(mhi_dev, ctxt->boot_len);
}

static void mhi_bl_remove(struct mhi_device *mhi_dev)
{
	struct mhi_ctxt *ctxt = dev_get_drvdata(&mhi_dev->dev);

	ipc_log_string(ctxt->boot_ipc_log, HLOG "Remove notification\n");
	mhi_unprepare_from_transfer(mhi_dev);
}

static void mhi_bl_dl_cb(struct mhi_device *mhi_dev,
			 struct mhi_result *mhi_result)
{
	struct mhi_ctxt *ctxt = dev_get_drvdata(&mhi_dev->dev);

	char *buf = mhi_result->buf_addr;
	char *token, *delim = "\n";
	int ret;

	if (mhi_result->transaction_status == -ENOTCONN) {
		kfree(buf);
		return;
	}

	if (!mhi_result->bytes_xferd) {
		ret = mhi_queue_buf(mhi_dev, DMA_FROM_DEVICE, buf, ctxt->boot_len, MHI_EOT);
		if (ret) {
			dev_err(&mhi_dev->dev, "Failed to recycle BL channel buffer: %d\n", ret);
			kfree(buf);
		}
		return;
	}

	/* force a null at last character */
	buf[mhi_result->bytes_xferd - 1] = 0;

	if (mhi_result->bytes_xferd >= MAX_MSG_SIZE) {
		do {
			token = strsep((char **)&buf, delim);
			if (token)
				ipc_log_string(ctxt->boot_ipc_log, "%s %s", DLOG, token);
		} while (token);

		/* reset buf pointing to start of buffer instead of using strsep updated one */
		buf = mhi_result->buf_addr;
	} else {
		ipc_log_string(ctxt->boot_ipc_log, "%s %s", DLOG, buf);
	}

	ret = mhi_queue_buf(mhi_dev, DMA_FROM_DEVICE, buf, ctxt->boot_len, MHI_EOT);
	if (ret) {
		kfree(buf);
		dev_err(&mhi_dev->dev, "Failed to recycle BL channel buffer: %d\n", ret);
		return;
	}
}

static void mhi_bl_ul_cb(struct mhi_device *mhi_dev,
			    struct mhi_result *mhi_result)
{
	/* NOOP - required for non-offload channels */
}

static struct mhi_driver mhi_bl_driver = {
	.id_table = mhi_bl_match_table,
	.remove = mhi_bl_remove,
	.probe = mhi_bl_probe,
	.ul_xfer_cb = mhi_bl_ul_cb,
	.dl_xfer_cb = mhi_bl_dl_cb,
	.driver = {
		.name = "MHI_BL",
		.owner = THIS_MODULE,
	},
};

static int mhi_bl_init(void)
{
	return mhi_driver_register(&mhi_bl_driver);
}
module_init(mhi_bl_init);

static void mhi_bl_exit(void)
{
	mhi_driver_unregister(&mhi_bl_driver);
}
module_exit(mhi_bl_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("QTI MHI Bootlog");
