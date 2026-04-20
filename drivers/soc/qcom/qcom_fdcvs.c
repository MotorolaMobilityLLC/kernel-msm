// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/err.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/soc/qcom/qcom_aoss.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <soc/qcom/qcom_fdcvs.h>

static struct fdcvs_platform_data *g_pd;

static int qcom_fdcvs_update_hw(u32 profile_index)
{
	char qmp_buf[MAX_QMP_MSG_SIZE] = {};
	ktime_t now = ktime_get();
	int ret = 0;

	if (g_pd->pre_profile_index && profile_index) {
		if (ktime_us_delta(now, g_pd->last_enable_time) <
			(g_pd->profile_interval * USEC_PER_MSEC)) {
			pr_err("Retry after profile interval passed\n");
			return -EBUSY;
		}
	}

	if ((!g_pd->pre_profile_index) && profile_index) {
		if (ktime_us_delta(now, g_pd->last_disable_time) <
			(g_pd->profile_interval * USEC_PER_MSEC)) {
			pr_err("Retry after profile interval passed\n");
			return -EBUSY;
		}
	}

	if (profile_index == g_pd->pre_profile_index) {
		pr_err("Error the same profile with same config as last time\n");
		return -EBUSY;
	}

	g_pd->profile_index = profile_index;
	scnprintf(qmp_buf, sizeof(qmp_buf),
		"{class: fdcvs, profile_index: %d}", g_pd->profile_index);
	ret = qmp_send(g_pd->qmp, qmp_buf, sizeof(qmp_buf));
	if (ret)
		pr_err("Error sending qmp message: %d\n", ret);
	else {
		g_pd->pre_profile_index = g_pd->profile_index;
		if (profile_index != DDR_BOOST_PROFILE_VALUE)
			g_pd->pre_boost_profile_index = profile_index;

		if (!g_pd->profile_index)
			g_pd->last_disable_time = ktime_get();
		else
			g_pd->last_enable_time = ktime_get();
	}

	return ret;
}

static ssize_t profile_index_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct fdcvs_platform_data *pd = dev_get_drvdata(dev);

	return scnprintf(buf, BUF_SIZE, "%d\n", pd->profile_index);
}

static ssize_t profile_index_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct fdcvs_platform_data *pd = dev_get_drvdata(dev);
	u32 val;

	if (kstrtou32(buf, 0, &val))
		return -EINVAL;

	if ((val & PROFILE_INDEX_MASK) > NUM_AVAILABlE_PROFILE) {
		pr_err("profile index out of range\n");
		return -EINVAL;
	}

	mutex_lock(&pd->lock);
	if (g_pd->pre_profile_index != DDR_BOOST_PROFILE_VALUE)
		qcom_fdcvs_update_hw(val);
	else
		pr_err("current is DDR boost profile\n");

	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(profile_index);

static ssize_t profile_interval_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct fdcvs_platform_data *pd = dev_get_drvdata(dev);

	return scnprintf(buf, BUF_SIZE, "%d\n", pd->profile_interval);
}

static ssize_t profile_interval_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct fdcvs_platform_data *pd = dev_get_drvdata(dev);
	u32 val;

	if (kstrtou32(buf, 0, &val))
		return -EINVAL;

	mutex_lock(&pd->lock);
	pd->profile_interval = val;
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(profile_interval);

static ssize_t ib_tuning_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct fdcvs_platform_data *pd = dev_get_drvdata(dev);

	return scnprintf(buf, BUF_SIZE, "%d\n", pd->ib_tuning);
}

static ssize_t ib_tuning_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct fdcvs_platform_data *pd = dev_get_drvdata(dev);
	char qmp_buf[MAX_QMP_MSG_SIZE] = {};
	int ret = 0;
	u32 val;

	if (IS_ERR_OR_NULL(pd->base)) {
		pr_err("Failed: IB tuning not supported\n");
		return -EINVAL;
	}

	if (kstrtou32(buf, 0, &val))
		return -EINVAL;

	mutex_lock(&pd->lock);
	writel_relaxed(val, pd->base);
	pd->ib_tuning = val;
	scnprintf(qmp_buf, sizeof(qmp_buf),
		"{class: fdcvs, ib_tuning: %d}", pd->ib_tuning);
	ret = qmp_send(pd->qmp, qmp_buf, sizeof(qmp_buf));
	if (ret)
		pr_err("Error sending qmp message: %d\n", ret);
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(ib_tuning);

int qcom_fdcvs_bwmon_update(bool need_boost)
{
	u32 val;

	mutex_lock(&g_pd->lock);
	if (need_boost)
		val = DDR_BOOST_PROFILE_VALUE;
	else
		val = g_pd->pre_boost_profile_index;

	qcom_fdcvs_update_hw(val);
	mutex_unlock(&g_pd->lock);

	return val;
}
EXPORT_SYMBOL_GPL(qcom_fdcvs_bwmon_update);

static int fdcvs_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct fdcvs_platform_data *pd;
	int ret;

	g_pd = pd = devm_kzalloc(dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	pd->base = devm_platform_get_and_ioremap_resource(pdev, 0, NULL);
	ret = device_create_file(&pdev->dev, &dev_attr_profile_index);
	if (ret) {
		dev_err(&pdev->dev, "failed: create profile index entry\n");
		return ret;
	}

	ret = device_create_file(&pdev->dev, &dev_attr_profile_interval);
	if (ret) {
		dev_err(&pdev->dev, "failed: create profile interval entry\n");
		goto fail_create_profile_interval;
	}

	ret = device_create_file(&pdev->dev, &dev_attr_ib_tuning);
	if (ret) {
		dev_err(&pdev->dev, "failed: create ib tuning entry\n");
		goto fail_create_ib_tuning;
	}

	pd->qmp = qmp_get(&pdev->dev);
	if (IS_ERR(pd->qmp)) {
		ret = PTR_ERR(pd->qmp);
		goto fail_get_qmp;
	}

	mutex_init(&pd->lock);
	pd->profile_index = DEFAULT_PROFILE_INDEX;
	pd->pre_profile_index = DEFAULT_PROFILE_INDEX;
	pd->pre_boost_profile_index = DEFAULT_PROFILE_INDEX;
	pd->profile_interval = DEFAULT_INTERVAL;
	pd->last_enable_time = 0;
	pd->last_disable_time = 0;

	platform_set_drvdata(pdev, pd);

	return 0;

fail_get_qmp:
	device_remove_file(&pdev->dev, &dev_attr_ib_tuning);
fail_create_ib_tuning:
	device_remove_file(&pdev->dev, &dev_attr_profile_interval);
fail_create_profile_interval:
	device_remove_file(&pdev->dev, &dev_attr_profile_index);
	return ret;
}

static void fdcvs_remove(struct platform_device *pdev)
{
	struct fdcvs_platform_data *pd = platform_get_drvdata(pdev);

	device_remove_file(&pdev->dev, &dev_attr_ib_tuning);
	device_remove_file(&pdev->dev, &dev_attr_profile_index);
	device_remove_file(&pdev->dev, &dev_attr_profile_interval);
	qmp_put(pd->qmp);
}

static const struct of_device_id fdcvs_table[] = {
	{ .compatible = "qcom,fdcvs" },
	{ }
};

static struct platform_driver fdcvs_driver = {
	.probe = fdcvs_probe,
	.remove = fdcvs_remove,
	.driver = {
		.name = "fdcvs",
		.of_match_table = fdcvs_table,
	},
};
module_platform_driver(fdcvs_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Qualcomm Technologies, Inc. (QTI) FDCVS driver");
