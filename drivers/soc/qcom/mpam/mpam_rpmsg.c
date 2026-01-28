// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "mpam_rpmsg: " fmt

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/completion.h>
#include <linux/rpmsg.h>
#include <soc/qcom/mpam.h>

#include "mpam_dsp.h"

#define MPAM_RPMSG_TIMEOUT		msecs_to_jiffies(100)

static struct rpmsg_device *rpmsgdev;
static struct completion rpmsg_complete;
static struct dsp_status_t cdsp_status;
static DEFINE_MUTEX(rpmsg_lock);
static int cdsp_version;

int qcom_mpam_get_bw_limit_rpmsg(struct platform_mpam_bw_limit_config *val)
{
	int ret;
	struct mpam2dsp_msg_t rpmsg;

	if (!rpmsgdev || !cdsp_version)
		return -ENODEV;

	mutex_lock(&rpmsg_lock);
	reinit_completion(&rpmsg_complete);
	rpmsg.feature_id = MPAM_DSP_FEATURE_GET_BW_LIMIT;
	rpmsg.version = MPAM_DSP_GLINK_VERSION;
	rpmsg.size = sizeof(rpmsg);

	ret = rpmsg_send(rpmsgdev->ept, &rpmsg, sizeof(rpmsg));
	if (ret) {
		pr_err("Get cdsp bw limit failed %d\n", ret);
		goto exit;
	}

	if (!wait_for_completion_timeout(&rpmsg_complete, MPAM_RPMSG_TIMEOUT)) {
		pr_err("Get cdsp bw limit timeout\n");
		ret = -EIO;
		goto exit;
	}

	if (cdsp_status.status) {
		pr_err("Get cdsp bw limit failed ret %d\n", cdsp_status.status);
		ret = -EIO;
		goto exit;
	}

	val->bw_ratio = cdsp_status.ratio;
	val->bw_max = cdsp_status.bwmax;

exit:
	mutex_unlock(&rpmsg_lock);
	return ret;
}
EXPORT_SYMBOL_GPL(qcom_mpam_get_bw_limit_rpmsg);


int qcom_mpam_set_bw_limit_rpmsg(int ratio)
{
	int ret;
	struct mpam2dsp_msg_t rpmsg;

	if (!rpmsgdev || !cdsp_version)
		return -ENODEV;

	mutex_lock(&rpmsg_lock);
	reinit_completion(&rpmsg_complete);
	rpmsg.feature_id = MPAM_DSP_FEATURE_SET_BW_LIMIT;
	rpmsg.version = MPAM_DSP_GLINK_VERSION;
	rpmsg.size = sizeof(rpmsg);
	rpmsg.fs.limit_params.set_ratio = 1;
	rpmsg.fs.limit_params.ratio = ratio;

	ret = rpmsg_send(rpmsgdev->ept, &rpmsg, sizeof(rpmsg));
	if (ret) {
		pr_err("Set cdsp bw limit failed %d\n", ret);
		goto exit;
	}

	if (!wait_for_completion_timeout(&rpmsg_complete, MPAM_RPMSG_TIMEOUT)) {
		pr_err("Set cdsp bw limit timeout\n");
		ret = -EIO;
		goto exit;
	}

	if (cdsp_status.status) {
		pr_err("Set cdsp bw limit failed ret %d\n", cdsp_status.status);
		ret = -EIO;
		goto exit;
	}

exit:
	mutex_unlock(&rpmsg_lock);
	return ret;
}
EXPORT_SYMBOL_GPL(qcom_mpam_set_bw_limit_rpmsg);

static int qcom_mpam_rpmsg_callback(struct rpmsg_device *dev, void *data,
		int len, void *priv, u32 addr)
{
	struct dsp2mpam_msg_t *msg = (struct dsp2mpam_msg_t *)data;

	if (!data || (len < sizeof(*msg))) {
		dev_err(&dev->dev,
			"Invalid message in rpmsg callback, length: %d, expected: %lu\n",
			len, sizeof(*msg));
		return -EINVAL;
	}

	if (msg->feature_id == MPAM_DSP_FEATURE_STATUS) {
		memcpy(&cdsp_status, &msg->fs.dsp_state, sizeof(struct dsp_status_t));

		if (!cdsp_version)
			cdsp_version = msg->version;
		complete(&rpmsg_complete);
	}

	return 0;
}

static int qcom_mpam_rpmsg_probe(struct rpmsg_device *dev)
{
	rpmsgdev = dev;

	return 0;
}

static void qcom_mpam_rpmsg_remove(struct rpmsg_device *dev)
{
	complete_all(&rpmsg_complete);
	rpmsgdev = NULL;
	cdsp_version = 0;
}

static const struct rpmsg_device_id qcom_mpam_rpmsg_match[] = {
	{ MPAM_DSP_GLINK_GUID },
	{ },
};

static struct rpmsg_driver qcom_mpam_rpmsg_driver = {
	.id_table = qcom_mpam_rpmsg_match,
	.probe = qcom_mpam_rpmsg_probe,
	.remove = qcom_mpam_rpmsg_remove,
	.callback = qcom_mpam_rpmsg_callback,
	.drv = {
		.name = "qcom_mpam_rpmsg",
	},
};

int __init qcom_mpam_rpmsg_init(void)
{
	init_completion(&rpmsg_complete);

	return register_rpmsg_driver(&qcom_mpam_rpmsg_driver);
}

void __exit qcom_mpam_rpmsg_exit(void)
{
	complete_all(&rpmsg_complete);

	unregister_rpmsg_driver(&qcom_mpam_rpmsg_driver);
}
