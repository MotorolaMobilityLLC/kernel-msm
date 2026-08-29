// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/cpu.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/qcom_scmi_vendor.h>
#include <linux/scmi_protocol.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <asm/cputype.h>

#define CPUCTL_ALGO_STR		0x43505543544cULL /* "CPUCTL" ASCII */

#define CPUCTL_PREFETCH_THROTTLE_MAX	100

/* Broadcast mpidr: AFF1=AFF2=MPIDR_LEVEL_MASK targets every CPU/cluster
 * prefetch_ctl/llcwb_ctl are cluster-scoped global tunables.
 */
#define CPUCTL_MPIDR_BROADCAST						\
	((MPIDR_LEVEL_MASK << MPIDR_LEVEL_SHIFT(2)) |			\
	 (MPIDR_LEVEL_MASK << MPIDR_LEVEL_SHIFT(1)))

/* Shared ids: also used as the param_id for the matching GET_PARAM message. */
enum cpuctl_set_param {
	PARAM_SET_PREFETCH_THROTTLE = 1,
	PARAM_SET_LLCWB_CTL         = 2,
	PARAM_SET_L2CG_MIN_FREQ     = 3,
	PARAM_SET_L2CG_MAX_FREQ     = 4,
};

struct cpuctl_scmi_req {
	u64 mpidr;
	u32 value;
} __packed;

static struct kobject cpuctl_kobj;
static struct scmi_protocol_handle *ph;
static const struct qcom_scmi_vendor_ops *ops;
static struct scmi_device *sdev;

struct qcom_cpuctl_attr {
	struct attribute attr;
	ssize_t (*show)(struct kobject *kobj, struct attribute *attr,
			char *buf);
	ssize_t (*store)(struct kobject *kobj, struct attribute *attr,
			const char *buf, size_t count);
};

#define to_cpuctl_attr(_attr) \
	container_of(_attr, struct qcom_cpuctl_attr, attr)
#define CPUCTL_ATTR_RW(_name)						\
static struct qcom_cpuctl_attr _name =					\
__ATTR(_name, 0644, show_##_name, store_##_name)			\

static int cpuctl_set_param(u32 param_id, u32 value, u32 max_value)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
		.value = value,
	};

	if (value > max_value)
		return -EINVAL;

	return ops->set_param(ph, &req, CPUCTL_ALGO_STR, param_id, sizeof(req));
}

static ssize_t store_prefetch_ctl(struct kobject *kobj, struct attribute *attr,
				   const char *buf, size_t count)
{
	u32 level;
	int ret;

	if (kstrtou32(buf, 0, &level) < 0)
		return -EINVAL;

	ret = cpuctl_set_param(PARAM_SET_PREFETCH_THROTTLE, level,
				CPUCTL_PREFETCH_THROTTLE_MAX);

	return (ret < 0) ? ret : count;
}

static ssize_t show_prefetch_ctl(struct kobject *kobj, struct attribute *attr,
				  char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	/* get_param() reuses the same buffer for the tx request (mpidr) and
	 * the rx response (value), so it must be sized for the larger of
	 * the two.
	 */
	BUILD_BUG_ON(sizeof(req) < sizeof(value));

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_SET_PREFETCH_THROTTLE,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

static ssize_t store_llcwb_ctl(struct kobject *kobj, struct attribute *attr,
				const char *buf, size_t count)
{
	u32 enable;
	int ret;

	if (kstrtou32(buf, 0, &enable) < 0)
		return -EINVAL;

	ret = cpuctl_set_param(PARAM_SET_LLCWB_CTL, enable, 1);

	return (ret < 0) ? ret : count;
}

static ssize_t show_llcwb_ctl(struct kobject *kobj, struct attribute *attr,
			       char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_SET_LLCWB_CTL,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

static ssize_t store_l2cg_min_freq(struct kobject *kobj, struct attribute *attr,
				    const char *buf, size_t count)
{
	u32 freq;
	int ret;

	if (kstrtou32(buf, 0, &freq) < 0)
		return -EINVAL;

	ret = cpuctl_set_param(PARAM_SET_L2CG_MIN_FREQ, freq, U32_MAX);

	return (ret < 0) ? ret : count;
}

static ssize_t show_l2cg_min_freq(struct kobject *kobj, struct attribute *attr,
				   char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_SET_L2CG_MIN_FREQ,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

static ssize_t store_l2cg_max_freq(struct kobject *kobj, struct attribute *attr,
				    const char *buf, size_t count)
{
	u32 freq;
	int ret;

	if (kstrtou32(buf, 0, &freq) < 0)
		return -EINVAL;

	ret = cpuctl_set_param(PARAM_SET_L2CG_MAX_FREQ, freq, U32_MAX);

	return (ret < 0) ? ret : count;
}

static ssize_t show_l2cg_max_freq(struct kobject *kobj, struct attribute *attr,
				   char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_SET_L2CG_MAX_FREQ,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

CPUCTL_ATTR_RW(prefetch_ctl);
CPUCTL_ATTR_RW(llcwb_ctl);
CPUCTL_ATTR_RW(l2cg_min_freq);
CPUCTL_ATTR_RW(l2cg_max_freq);

static struct attribute *cpuctl_settings_attrs[] = {
	&prefetch_ctl.attr,
	&llcwb_ctl.attr,
	&l2cg_min_freq.attr,
	&l2cg_max_freq.attr,
	NULL,
};
ATTRIBUTE_GROUPS(cpuctl_settings);

static ssize_t attr_show(struct kobject *kobj, struct attribute *attr, char *buf)
{
	struct qcom_cpuctl_attr *cpuctl_attr = to_cpuctl_attr(attr);
	ssize_t ret = -EIO;

	if (cpuctl_attr->show)
		ret = cpuctl_attr->show(kobj, attr, buf);

	return ret;
}

static ssize_t attr_store(struct kobject *kobj, struct attribute *attr,
			   const char *buf, size_t count)
{
	struct qcom_cpuctl_attr *cpuctl_attr = to_cpuctl_attr(attr);
	ssize_t ret = -EIO;

	if (cpuctl_attr->store)
		ret = cpuctl_attr->store(kobj, attr, buf, count);

	return ret;
}

static const struct sysfs_ops cpuctl_sysfs_ops = {
	.show	= attr_show,
	.store	= attr_store,
};

static const struct kobj_type cpuctl_settings_ktype = {
	.sysfs_ops		= &cpuctl_sysfs_ops,
	.default_groups		= cpuctl_settings_groups,
};

static int qcom_cpuctl_probe(struct platform_device *pdev)
{
	struct device *dev_root;
	int ret;

	sdev = get_qcom_scmi_device();
	if (IS_ERR(sdev))
		return dev_err_probe(&pdev->dev, PTR_ERR(sdev), "Error getting scmi_dev\n");

	ops = sdev->handle->devm_protocol_get(sdev, QCOM_SCMI_VENDOR_PROTOCOL, &ph);
	if (IS_ERR(ops)) {
		ret = PTR_ERR(ops);
		ops = NULL;
		return ret;
	}

	dev_root = bus_get_dev_root(&cpu_subsys);
	if (!dev_root) {
		dev_err(&pdev->dev, "failed to get cpu_subsys dev_root\n");
		return -ENODEV;
	}

	ret = kobject_init_and_add(&cpuctl_kobj, &cpuctl_settings_ktype,
				    &dev_root->kobj, "qcom_cpuctl");
	put_device(dev_root);
	if (ret < 0) {
		dev_err(&pdev->dev, "failed to init cpuctl kobj: %d\n", ret);
		kobject_put(&cpuctl_kobj);
		return ret;
	}

	return 0;
}

static void qcom_cpuctl_remove(struct platform_device *pdev)
{
	kobject_put(&cpuctl_kobj);
}

static struct platform_driver cpuctl_driver = {
	.driver = {
		.name = "qcom-cpuctl",
	},
	.probe = qcom_cpuctl_probe,
	.remove = qcom_cpuctl_remove,
};

static struct platform_device *cpuctl_pdev;

static int __init qcom_cpuctl_init(void)
{
	int ret;

	ret = platform_driver_register(&cpuctl_driver);
	if (ret)
		return ret;

	cpuctl_pdev = platform_device_register_data(NULL, "qcom-cpuctl",
						      PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(cpuctl_pdev)) {
		pr_err("failed to register qcom-cpuctl platform device\n");
		platform_driver_unregister(&cpuctl_driver);
		return PTR_ERR(cpuctl_pdev);
	}

	return 0;
}

static void __exit qcom_cpuctl_exit(void)
{
	platform_device_unregister(cpuctl_pdev);
	platform_driver_unregister(&cpuctl_driver);
}

module_init(qcom_cpuctl_init);
module_exit(qcom_cpuctl_exit);
MODULE_SOFTDEP("pre: qcom_scmi_client");
MODULE_DESCRIPTION("QCOM CPU granular feature control SCMI driver");
MODULE_LICENSE("GPL");
