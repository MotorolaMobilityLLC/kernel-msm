// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 */

#include <linux/err.h>
#include <linux/gunyah/gh_common.h>
#include <linux/gunyah/gh_dbl.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include "../../remoteproc/qcom_common.h"

/**
 * Doorbell mask passed to gh_dbl_read_and_clean must be all bits set
 * Below mask is set as default mask after clean is done. This would make
 * sure, U64 data sent ove dbl_send would receive correctly.
 */
#define DBL_MASK -1ULL

struct gh_ssr_notif_dev {
	struct device *dev;
	void *tx_dbl;
	void *rx_dbl;
	u32 label;
	const char *ss_name;
	struct notifier_block nb;
	void *notifier_handle;
};

#define RPROC_EVENT(dbl_mask)	((dbl_mask)&(0xFFFFFFFF))

/**
 * gh_ssr_pvm_rx_ack - Receive ack in PVM
 * @irq - Doorbell irq.
 * @data - pointer platform device.
 *
 * This function confirms the received event at SVM
 * and also confirms the event is acknowledged.
 */
static void gh_ssr_pvm_rx_ack(int irq, void *data)
{
	int ret;
	struct gh_ssr_notif_dev *ssr_dev = data;
	gh_dbl_flags_t dbl_mask = DBL_MASK;

	ret = gh_dbl_read_and_clean(ssr_dev->rx_dbl, &dbl_mask,
					GH_DBL_NONBLOCK);
	if (ret)
		dev_err(ssr_dev->dev, "%s:PVM ack failure, ret=%d\n",
					__func__, ret);
	else
		dev_dbg(ssr_dev->dev,
			"%s:Ack to PVM successful, subsys=%s,code=%llu\n",
			 __func__, ssr_dev->ss_name, RPROC_EVENT(dbl_mask));
}

/**
 * gh_ssr_notify_svm_clients - Receive doorbell notification in SVM and
 * notify the clients registered for SSR event received on doorbell.
 * @irq - Doorbell irq.
 * @data - pointer to platform device.
 * This callback function is called on receiving doorbell interrupt from PVM.
 * it reads the payload on doorbell and clears it.
 * it analyzes the payload and find the subsystem restarted.
 * it notifies to drivers registered for the notifications from subsystem.
 */
static void gh_ssr_notify_svm_clients(int irq, void *data)
{
	int ret;
	struct gh_ssr_notif_dev *ssr_dev = data;
	gh_dbl_flags_t dbl_mask = DBL_MASK;
	struct qcom_ssr_subsystem *subsystem_handle;

	ret = gh_dbl_read_and_clean(ssr_dev->rx_dbl, &dbl_mask, GH_DBL_NONBLOCK);
	if (ret) {
		dev_err(ssr_dev->dev, "%s:SVM notif read failure, ret=%d\n",
					__func__, ret);
		return;
	}

	dev_dbg(ssr_dev->dev, "%s:SVM read successful\n", __func__);

	subsystem_handle = qcom_ssr_get_subsys(ssr_dev->ss_name);
	if (!IS_ERR(subsystem_handle)) {
		dev_dbg(ssr_dev->dev, "Notify clients code=%llu\n",
					RPROC_EVENT(dbl_mask));
		ret = qcom_notify_ssr_clients(subsystem_handle,
				RPROC_EVENT(dbl_mask), NULL);
	}

	ret = gh_dbl_send(ssr_dev->tx_dbl, &dbl_mask, GH_DBL_NONBLOCK);
	if (ret)
		dev_err(ssr_dev->dev, "%s:SVM ACK failure,ret=%d\n",
					__func__, ret);
	else
		dev_dbg(ssr_dev->dev, "%s:SVM ACK successful\n", __func__);
}

/**
 * gh_ssr_pvm_tx_notifier_cb - SSR callback function of a subsystem
 * @this - pointer to struct notifier_block to which this CB is registered.
 * @code - Subsystem restart code of type qcom_ssr_notify_type
 * @data - Pointer to qcom_ssr_notify_data
 *
 * gh_ssr_pvm_tx_notifier_cb is registered callback function for the subsystem
 * passed in the device tree. as soon as subsystem event is received, notifier
 * callbacks are called. This callback reads the event received from subsystem
 * and pass it to the doorbell as payload.
 *
 * GH DBL Carries u64 payload.
 * Format of the payload
 * bits 0~31: subsystem notifcation code received from SSR framework
 * bits 32~63: reserved.
 */
static int gh_ssr_pvm_tx_notifier_cb(struct notifier_block *this,
				unsigned long code, void *data)
{
	struct gh_ssr_notif_dev *ssr_dev = container_of(this, struct gh_ssr_notif_dev, nb);
	struct qcom_ssr_notify_data *notify_data = data;
	gh_dbl_flags_t dbl_mask = code;
	int ret;

	ret = gh_dbl_send(ssr_dev->tx_dbl, &dbl_mask, GH_DBL_NONBLOCK);
	if (ret)
		dev_err(ssr_dev->dev, "%s:PVM dbl send failure,ret=%d\n",
					__func__, ret);
	else
		dev_dbg(ssr_dev->dev, "%s:PVM notif for %s and code=%lu\n",
					__func__, notify_data->name,  code);

	return NOTIFY_DONE;
}

static int gh_ssr_notification_pvm_probe(struct device_node *node,
					struct gh_ssr_notif_dev *ssr_dev)
{
	int ret = 0;

	/* register to remoteproc for SSR notifications */
	ssr_dev->nb.notifier_call = gh_ssr_pvm_tx_notifier_cb;
	ssr_dev->notifier_handle = qcom_register_ssr_notifier(
					ssr_dev->ss_name,
					&ssr_dev->nb);
	if (IS_ERR(ssr_dev->notifier_handle)) {
		ret = PTR_ERR(ssr_dev->notifier_handle);
		dev_err(ssr_dev->dev,
		 "%s:register ssr notification failed for %s,ret=%d\n",
			__func__, ssr_dev->ss_name, ret);
		return ret;
	}

	/* pvm has tx notification & rx ack */
	ssr_dev->tx_dbl = gh_dbl_tx_register(ssr_dev->label);
	if (IS_ERR(ssr_dev->tx_dbl)) {
		ret = PTR_ERR(ssr_dev->tx_dbl);
		dev_err(ssr_dev->dev, "%s:failed to get tx dbl %d\n",
				__func__, ret);
		goto fail_tx_err;
	}

	ssr_dev->rx_dbl = gh_dbl_rx_register(ssr_dev->label,
				gh_ssr_pvm_rx_ack, ssr_dev);
	if (IS_ERR(ssr_dev->rx_dbl)) {
		ret = PTR_ERR(ssr_dev->rx_dbl);
		dev_err(ssr_dev->dev, "%s:failed to get rx dbl %d\n",
			__func__, ret);
		goto fail_rx_err;
	}

	return ret;

fail_rx_err:
	gh_dbl_tx_unregister(ssr_dev->tx_dbl);
fail_tx_err:
	qcom_unregister_ssr_notifier(ssr_dev->notifier_handle, &ssr_dev->nb);
	return ret;
}

static int gh_ssr_notification_svm_probe(struct device_node *node,
					struct gh_ssr_notif_dev *ssr_dev)
{
	gh_dbl_flags_t dbl_mask;
	int ret = 0;

	/* svm has rx notification and tx ack */
	ssr_dev->tx_dbl = gh_dbl_tx_register(ssr_dev->label);
	if (IS_ERR(ssr_dev->tx_dbl)) {
		ret = PTR_ERR(ssr_dev->tx_dbl);
		dev_err(ssr_dev->dev, "%s:failed to get tx dbl %d\n",
				__func__, ret);
		goto fail_tx_err;
	}

	ssr_dev->rx_dbl = gh_dbl_rx_register(ssr_dev->label,
				gh_ssr_notify_svm_clients, ssr_dev);
	if (IS_ERR(ssr_dev->rx_dbl)) {
		ret = PTR_ERR(ssr_dev->rx_dbl);
		dev_err(ssr_dev->dev, "%s:failed to get rx dbl %d\n",
			__func__, ret);
		goto fail_rx_err;
	}

	/*
	 * The rx latch may already hold flag bits from PVM sends that landed
	 * before this driver bound.  The vIRQ is requested edge-triggered so
	 * a pre-asserted level is not delivered as an IRQ at request time and
	 * would OR into the first live event.  Drain it once here.
	 */
	dbl_mask = DBL_MASK;
	gh_dbl_read_and_clean(ssr_dev->rx_dbl, &dbl_mask, GH_DBL_NONBLOCK);

	return ret;

fail_rx_err:
	gh_dbl_tx_unregister(ssr_dev->tx_dbl);
fail_tx_err:
	return ret;
}

static int gh_ssr_notification_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct device_node *node = pdev->dev.of_node;
	struct gh_ssr_notif_dev *ssr_dev;

	ssr_dev = devm_kzalloc(&pdev->dev, sizeof(*ssr_dev), GFP_KERNEL);
	if (!ssr_dev)
		return -ENOMEM;

	ssr_dev->dev = &pdev->dev;
	platform_set_drvdata(pdev, ssr_dev);

	ret = of_property_read_u32(node, "gunyah-label", &ssr_dev->label);
	if (ret) {
		dev_err(ssr_dev->dev, "%s:failed to read label info ret=%d\n",
					__func__, ret);
		return ret;
	}

	if (of_property_read_string(node, "qcom,ss-name", &ssr_dev->ss_name))
		return -EINVAL;

	ret = of_property_read_bool(node, "qcom,primary-vm");
	if (ret)
		/* Register to SSR notifier and setup DBL with SVM */
		ret = gh_ssr_notification_pvm_probe(node, ssr_dev);
	else
		/* setup DBL to receive notifications in SVM */
		ret = gh_ssr_notification_svm_probe(node, ssr_dev);

	if (ret) {
		dev_err(ssr_dev->dev, "%s:probe failed, err=%d\n", __func__, ret);
		return ret;
	}

	dev_dbg(ssr_dev->dev, "%s:probe successful\n", __func__);
	return 0;
}

static void gh_ssr_notification_remove(struct platform_device *pdev)
{
	struct gh_ssr_notif_dev *ssr_dev;

	ssr_dev = platform_get_drvdata(pdev);
	if (!ssr_dev)
		return;

	if (ssr_dev->notifier_handle)
		qcom_unregister_ssr_notifier(ssr_dev->notifier_handle,
						&ssr_dev->nb);
	gh_dbl_tx_unregister(ssr_dev->tx_dbl);
	gh_dbl_rx_unregister(ssr_dev->rx_dbl);
}

static const struct of_device_id gh_ssr_notification_match_table[] = {
	{.compatible = "qcom,gh-ssr-notif"},
	{},
};

MODULE_DEVICE_TABLE(of, gh_ssr_notification_match_table);

static struct platform_driver gh_ssr_notification_drv = {
	.probe = gh_ssr_notification_probe,
	.remove = gh_ssr_notification_remove,
	.driver = {
		.name = "gh_ssr_notification",
		.of_match_table = gh_ssr_notification_match_table,
	},
};

module_platform_driver(gh_ssr_notification_drv);

MODULE_DESCRIPTION("Gunyah Subsystem notification driver");
MODULE_LICENSE("GPL");
