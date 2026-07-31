// SPDX-License-Identifier: GPL-2.0-only
/*
 * AIFF Performance sysfs driver
 *
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

/*
 * Exposes sysfs nodes under:
 *   /sys/kernel/aiff_perf/parameters/
 *
 * Nodes:
 *   frame_period_util
 *     - Static NPU runtime utilization percentage [50, 90]
 *     - Special value:
 *         0  → reset to default (unset) state
 *     - Behavior:
 *         Configuration is static and does not trigger
 *         any notification to userspace.
 *
 *   perf_boost
 *     - Dynamic performance level index [-10, +10]
 *     - Behavior:
 *         On write, a uevent is sent to userspace to notify
 *         the update. Notification is triggered even if the
 *         value remains unchanged, to avoid missed updates.
 *
 *   low_power_mode
 *     - Low power mode switch [0, 2]
 *     - Default value is 0
 *     - Behavior:
 *         Configuration is static and does not trigger
 *         any notification to userspace.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>

#define FRAME_PERIOD_UTIL_MIN    50
#define FRAME_PERIOD_UTIL_MAX    90

#define PERF_BOOST_MIN           (-10)
#define PERF_BOOST_MAX           10

#define LOW_POWER_MODE_MIN       0
#define LOW_POWER_MODE_MAX       2

static struct kset    *aiff_perf_kset;
static struct kobject    *param_kobj;

static DEFINE_MUTEX(aiff_perf_lock);

static int frame_period_util_val;
static int perf_boost_val;
static int low_power_mode_val;

static void aiff_send_uevent(struct kobject *kobj,
				const char *event,
				const char *key,
				int val)
{
	char buf1[64];
	char buf2[64];
	char *envp[3] = { buf1, buf2, NULL };
	int ret;

	if (!kobj || !event || !key)
		return;

	snprintf(buf1, sizeof(buf1), "AIFF_EVENT=%s", event);
	snprintf(buf2, sizeof(buf2), "%s=%d", key, val);

	ret = kobject_uevent_env(kobj, KOBJ_CHANGE, envp);
	if (ret)
		pr_warn("aiff_perf: uevent failed ret=%d (event=%s, %s=%d)\n",
			ret, event, key, val);
	else
		pr_debug("aiff_perf: uevent sent (event=%s, %s=%d)\n",
			event, key, val);
}

static ssize_t get_frame_period_util(struct kobject *kobj,
				struct kobj_attribute *attr,
				char *buf)
{
	int val;

	mutex_lock(&aiff_perf_lock);
	val = frame_period_util_val;
	mutex_unlock(&aiff_perf_lock);

	return sysfs_emit(buf, "%d\n", val);
}

static ssize_t set_frame_period_util(struct kobject *kobj,
				struct kobj_attribute *attr,
				const char *buf,
				size_t count)
{
	int val, ret;

	ret = kstrtoint(buf, 10, &val);
	if (ret)
		return ret;

	if ((val < FRAME_PERIOD_UTIL_MIN || val > FRAME_PERIOD_UTIL_MAX) &&
	     val != 0)
		return -EINVAL;

	mutex_lock(&aiff_perf_lock);
	frame_period_util_val = val;
	mutex_unlock(&aiff_perf_lock);

	return count;
}

static struct kobj_attribute frame_period_util_attr =
	__ATTR(frame_period_util, 0644, get_frame_period_util,
		set_frame_period_util);

static ssize_t get_perf_boost(struct kobject *kobj,
				struct kobj_attribute *attr,
				char *buf)
{
	int val;

	mutex_lock(&aiff_perf_lock);
	val = perf_boost_val;
	mutex_unlock(&aiff_perf_lock);

	return sysfs_emit(buf, "%d\n", val);
}

static ssize_t set_perf_boost(struct kobject *kobj,
				struct kobj_attribute *attr,
				const char *buf,
				size_t count)
{
	int val, ret;

	ret = kstrtoint(buf, 10, &val);
	if (ret)
		return ret;

	if (val < PERF_BOOST_MIN || val > PERF_BOOST_MAX)
		return -EINVAL;

	mutex_lock(&aiff_perf_lock);
	perf_boost_val = val;
	mutex_unlock(&aiff_perf_lock);

	aiff_send_uevent(kobj, "perf_boost", "AIFF_PERF_BOOST", val);

	return count;
}

static struct kobj_attribute perf_boost_attr =
	__ATTR(perf_boost, 0644, get_perf_boost, set_perf_boost);

static ssize_t get_low_power_mode(struct kobject *kobj,
				struct kobj_attribute *attr,
				char *buf)
{
	int val;

	mutex_lock(&aiff_perf_lock);
	val = low_power_mode_val;
	mutex_unlock(&aiff_perf_lock);

	return sysfs_emit(buf, "%d\n", val);
}

static ssize_t set_low_power_mode(struct kobject *kobj,
				struct kobj_attribute *attr,
				const char *buf,
				size_t count)
{
	int val, ret;

	ret = kstrtoint(buf, 10, &val);
	if (ret)
		return ret;

	if (val < LOW_POWER_MODE_MIN || val > LOW_POWER_MODE_MAX)
		return -EINVAL;

	mutex_lock(&aiff_perf_lock);
	low_power_mode_val = val;
	mutex_unlock(&aiff_perf_lock);

	return count;
}

static struct kobj_attribute low_power_mode_attr =
	__ATTR(low_power_mode, 0644, get_low_power_mode,
		set_low_power_mode);

static struct attribute *param_attrs[] = {
	&frame_period_util_attr.attr,
	&perf_boost_attr.attr,
	&low_power_mode_attr.attr,
	NULL,
};

static const struct attribute_group param_attr_group = {
	.attrs = param_attrs,
};

static void aiff_param_release(struct kobject *kobj)
{
	kfree(kobj);
}

static const struct kobj_type aiff_param_ktype = {
	.release    = aiff_param_release,
	.sysfs_ops    = &kobj_sysfs_ops,
};

static int aiff_perf_sysfs_create(void)
{
	int ret;

	if (aiff_perf_kset) {
		pr_warn("aiff_perf: sysfs already created\n");
		return -EBUSY;
	}

	aiff_perf_kset = kset_create_and_add("aiff_perf", NULL, kernel_kobj);
	if (!aiff_perf_kset) {
		pr_err("aiff_perf: failed to create kset\n");
		return -ENOMEM;
	}

	param_kobj = kzalloc(sizeof(*param_kobj), GFP_KERNEL);
	if (!param_kobj) {
		ret = -ENOMEM;
		goto err_kset;
	}

	param_kobj->kset = aiff_perf_kset;
	kobject_init(param_kobj, &aiff_param_ktype);
	ret = kobject_add(param_kobj, NULL, "parameters");
	if (ret) {
		pr_err("aiff_perf: failed to add param_kobj (%d)\n", ret);
		kobject_put(param_kobj);
		param_kobj = NULL;
		goto err_kset;
	}

	ret = sysfs_create_group(param_kobj, &param_attr_group);
	if (ret) {
		pr_err("aiff_perf: failed to create sysfs group (%d)\n", ret);
		kobject_del(param_kobj);
		kobject_put(param_kobj);
		param_kobj = NULL;
		goto err_kset;
	}

	pr_info("aiff_perf: initialized\n");
	return 0;

err_kset:
	kset_unregister(aiff_perf_kset);
	aiff_perf_kset = NULL;
	return ret;
}

static void aiff_perf_sysfs_remove(void)
{
	if (param_kobj) {
		sysfs_remove_group(param_kobj, &param_attr_group);
		kobject_del(param_kobj);
		kobject_put(param_kobj);
		param_kobj = NULL;
	}

	if (aiff_perf_kset) {
		kset_unregister(aiff_perf_kset);
		aiff_perf_kset = NULL;
	}

	pr_info("aiff_perf: removed\n");
}

static int aiff_perf_probe(struct platform_device *pdev)
{
	int ret;

	ret = aiff_perf_sysfs_create();
	if (ret)
		return ret;
	dev_info(&pdev->dev, "initialized\n");
	return 0;
}

static void aiff_perf_remove(struct platform_device *pdev)
{
	aiff_perf_sysfs_remove();
	dev_info(&pdev->dev, "removed\n");
}

static const struct of_device_id aiff_perf_of_match[] = {
	{ .compatible = "qcom,aiff-perf" },
	{}
};
MODULE_DEVICE_TABLE(of, aiff_perf_of_match);

static struct platform_driver aiff_perf_driver = {
	.probe  = aiff_perf_probe,
	.remove = aiff_perf_remove,
	.driver = {
		.name           = "aiff_perf",
		.of_match_table = aiff_perf_of_match,
	},
};

module_platform_driver(aiff_perf_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("AIFF Performance sysfs driver");
