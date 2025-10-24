// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

struct qcom_generic_phy {
	struct phy		*phy;
	struct device		*dev;
	struct clk		*clk;
	struct regulator	*vcc;
	struct gpio_desc	*gpiod_reset;
	enum phy_mode		mode;
	bool			power_enabled;
	bool			clk_enabled;
	u32			clk_rate;
};

static int qcom_generic_phy_reset(struct qcom_generic_phy *qphy)
{
	if (!qphy->gpiod_reset)
		return 0;

	dev_dbg(qphy->dev, "Performing PHY reset\n");

	gpiod_set_value_cansleep(qphy->gpiod_reset, 1);
	usleep_range(10000, 20000);
	gpiod_set_value_cansleep(qphy->gpiod_reset, 0);
	usleep_range(10000, 30000);

	return 0;
}

static int qcom_generic_phy_power_on(struct phy *phy)
{
	struct qcom_generic_phy *qphy = phy_get_drvdata(phy);
	int ret;

	if (qphy->power_enabled)
		return 0;

	dev_dbg(qphy->dev, "Powering on PHY\n");

	if (qphy->vcc) {
		ret = regulator_enable(qphy->vcc);
		if (ret) {
			dev_err(qphy->dev, "Failed to enable vcc: %d\n", ret);
			return ret;
		}
	}

	if (qphy->clk && !qphy->clk_enabled) {
		ret = clk_prepare_enable(qphy->clk);
		if (ret) {
			dev_err(qphy->dev, "Failed to enable clock: %d\n", ret);
			goto disable_vcc;
		}
		qphy->clk_enabled = true;
	}

	qphy->power_enabled = true;
	return 0;

disable_vcc:
	if (qphy->vcc)
		regulator_disable(qphy->vcc);
	return ret;
}

static int qcom_generic_phy_power_off(struct phy *phy)
{
	struct qcom_generic_phy *qphy = phy_get_drvdata(phy);

	if (!qphy->power_enabled)
		return 0;

	dev_dbg(qphy->dev, "Powering off PHY\n");

	if (qphy->clk && qphy->clk_enabled) {
		clk_disable_unprepare(qphy->clk);
		qphy->clk_enabled = false;
	}

	if (qphy->vcc)
		regulator_disable(qphy->vcc);

	qphy->power_enabled = false;
	return 0;
}

static int qcom_generic_phy_init(struct phy *phy)
{
	struct qcom_generic_phy *qphy = phy_get_drvdata(phy);
	int ret;

	dev_dbg(qphy->dev, "Initializing PHY\n");

	ret = qcom_generic_phy_power_on(phy);
	if (ret)
		return ret;

	ret = qcom_generic_phy_reset(qphy);
	if (ret) {
		qcom_generic_phy_power_off(phy);
		return ret;
	}

	return 0;
}

static int qcom_generic_phy_exit(struct phy *phy)
{
	struct qcom_generic_phy *qphy = phy_get_drvdata(phy);

	dev_dbg(qphy->dev, "Exiting PHY\n");

	/* Assert reset before powering off */
	if (qphy->gpiod_reset)
		gpiod_set_value_cansleep(qphy->gpiod_reset, 1);

	return qcom_generic_phy_power_off(phy);
}

static int qcom_generic_phy_set_mode(struct phy *phy, enum phy_mode mode,
				     int submode)
{
	struct qcom_generic_phy *qphy = phy_get_drvdata(phy);

	dev_dbg(qphy->dev, "Setting PHY mode to %d, submode %d\n", mode, submode);

	qphy->mode = mode;

	switch (mode) {
	case PHY_MODE_USB_HOST:
	case PHY_MODE_USB_DEVICE:
	case PHY_MODE_USB_OTG:
		/* Generic PHY supports all USB modes */
		break;
	case PHY_MODE_PCIE:
	case PHY_MODE_SATA:
		/* Can support other PHY types */
		break;
	default:
		dev_warn(qphy->dev, "Unsupported PHY mode: %d\n", mode);
		return -EINVAL;
	}

	return 0;
}

static int qcom_generic_phy_reset_phy(struct phy *phy)
{
	struct qcom_generic_phy *qphy = phy_get_drvdata(phy);

	return qcom_generic_phy_reset(qphy);
}

static const struct phy_ops qcom_generic_phy_ops = {
	.init		= qcom_generic_phy_init,
	.exit		= qcom_generic_phy_exit,
	.power_on	= qcom_generic_phy_power_on,
	.power_off	= qcom_generic_phy_power_off,
	.set_mode	= qcom_generic_phy_set_mode,
	.reset		= qcom_generic_phy_reset_phy,
	.owner		= THIS_MODULE,
};

static int qcom_generic_phy_runtime_suspend(struct device *dev)
{
	struct qcom_generic_phy *qphy = dev_get_drvdata(dev);

	dev_dbg(qphy->dev, "Suspending Generic PHY\n");

	/* Dummy implementation - just return success */
	return 0;
}

static int qcom_generic_phy_runtime_resume(struct device *dev)
{
	struct qcom_generic_phy *qphy = dev_get_drvdata(dev);

	dev_dbg(qphy->dev, "Resuming Generic PHY\n");

	/* Dummy implementation - just return success */
	return 0;
}

static const struct dev_pm_ops qcom_generic_phy_pm_ops = {
	SET_RUNTIME_PM_OPS(qcom_generic_phy_runtime_suspend,
			   qcom_generic_phy_runtime_resume, NULL)
};

static int qcom_generic_phy_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct qcom_generic_phy *qphy;
	struct phy_provider *phy_provider;
	int ret;

	qphy = devm_kzalloc(dev, sizeof(*qphy), GFP_KERNEL);
	if (!qphy)
		return -ENOMEM;

	qphy->dev = dev;

	/* Get optional clock */
	qphy->clk = devm_clk_get_optional(dev, "main_clk");
	if (IS_ERR(qphy->clk)) {
		ret = PTR_ERR(qphy->clk);
		dev_err(dev, "Failed to get main clock: %d\n", ret);
		return ret;
	}

	/* Set clock rate if specified */
	if (qphy->clk && !of_property_read_u32(dev->of_node, "clock-frequency",
					       &qphy->clk_rate)) {
		ret = clk_set_rate(qphy->clk, qphy->clk_rate);
		if (ret) {
			dev_err(dev, "Failed to set clock rate: %d\n", ret);
			return ret;
		}
	}

	/* Get optional regulators */
	qphy->vcc = devm_regulator_get_optional(dev, "vcc");
	if (IS_ERR(qphy->vcc)) {
		if (PTR_ERR(qphy->vcc) == -EPROBE_DEFER)
			return -EPROBE_DEFER;
		qphy->vcc = NULL;
	}

	/* Get optional GPIOs */
	qphy->gpiod_reset = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(qphy->gpiod_reset)) {
		ret = PTR_ERR(qphy->gpiod_reset);
		dev_err(dev, "Failed to get reset GPIO: %d\n", ret);
		return ret;
	}

	/* Create PHY */
	qphy->phy = devm_phy_create(dev, dev->of_node, &qcom_generic_phy_ops);
	if (IS_ERR(qphy->phy)) {
		ret = PTR_ERR(qphy->phy);
		dev_err(dev, "Failed to create PHY: %d\n", ret);
		return ret;
	}

	phy_set_drvdata(qphy->phy, qphy);
	platform_set_drvdata(pdev, qphy);

	/* Register PHY provider */
	phy_provider = devm_of_phy_provider_register(dev, of_phy_simple_xlate);
	if (IS_ERR(phy_provider)) {
		ret = PTR_ERR(phy_provider);
		dev_err(dev, "Failed to register PHY provider: %d\n", ret);
		return ret;
	}

	/* Initialize runtime PM */
	ret = pm_runtime_set_active(dev);
	if (ret < 0) {
		dev_err(dev, "failed to set runtime PM active: %d\n", ret);
		return ret;
	}
	pm_runtime_enable(dev);

	dev_info(dev, "Qualcomm Generic PHY registered\n");
	return 0;
}

static void qcom_generic_phy_remove(struct platform_device *pdev)
{
	struct qcom_generic_phy *qphy = platform_get_drvdata(pdev);

	if (qphy && qphy->power_enabled)
		qcom_generic_phy_exit(qphy->phy);
	pm_runtime_disable(&pdev->dev);
}

static const struct of_device_id qcom_generic_phy_of_match_table[] = {
	{ .compatible = "qcom,usb-nop-phy" },
	{ }
};
MODULE_DEVICE_TABLE(of, qcom_generic_phy_of_match_table);

static struct platform_driver qcom_generic_phy_driver = {
	.probe	= qcom_generic_phy_probe,
	.remove	= qcom_generic_phy_remove,
	.driver = {
		.name = "qcom-generic-phy",
		.pm = &qcom_generic_phy_pm_ops,
		.of_match_table = qcom_generic_phy_of_match_table,
	},
};

module_platform_driver(qcom_generic_phy_driver);

MODULE_DESCRIPTION("Qualcomm Generic PHY driver");
MODULE_LICENSE("GPL");
