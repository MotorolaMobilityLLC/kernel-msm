// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/cpu.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/qcom_scmi_vendor.h>
#include <linux/scmi_protocol.h>
#include <linux/sched/walt.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <linux/soc/qcom/qcom_cpuctl.h>
#include <linux/workqueue.h>
#include <asm/cputype.h>

#define CPUCTL_ALGO_STR		0x43505543544cULL /* "CPUCTL" ASCII */

#define CPUCTL_PREFETCH_THROTTLE_MAX	100

/* Sentinel prefetch_ctl value: hands control of the cluster's prefetch
 * throttle to cpucp's adpt_throttle closed-loop override instead of a
 * direct 0-100 HLOS-driven throttle level. Mirrors CPUCTL_PREFETCH_CTL_ADAPTIVE
 * signed parse of literal "-1".
 */
#define CPUCTL_PREFETCH_CTL_ADAPTIVE	U32_MAX

/* Broadcast mpidr: AFF1=AFF2=MPIDR_LEVEL_MASK targets every CPU/cluster
 * prefetch_ctl/llcwb_ctl are cluster-scoped global tunables.
 */
#define CPUCTL_MPIDR_BROADCAST						\
	((MPIDR_LEVEL_MASK << MPIDR_LEVEL_SHIFT(2)) |			\
	 (MPIDR_LEVEL_MASK << MPIDR_LEVEL_SHIFT(1)))

/* param_id space for SET_PARAM. See enum cpuctl_get_param below for the
 * GET_PARAM equivalent -- deliberately a separate enum, even though every
 * id here has a same-numbered GET counterpart, so a SET-only future id
 * can't be passed to get_param() by accident.
 */
enum cpuctl_set_param {
	PARAM_SET_PREFETCH_THROTTLE   = 1,
	PARAM_SET_LLCWB_CTL           = 2,
	PARAM_SET_L2CG_MIN_FREQ       = 3,
	PARAM_SET_L2CG_MAX_FREQ       = 4,
	PARAM_SET_PREFETCH_RANGE_MIN  = 7,
	PARAM_SET_PREFETCH_RANGE_MAX  = 8,
};

/* GET-only, mirrors cpucp's CPUCTL_PARAM_GET_ADPT_HINT_ADDR */
#define CPUCTL_PARAM_GET_ADPT_HINT_ADDR	6

/* Ids shared with SET_PARAM's enum cpuctl_set_param above (aliased, not
 * redefined) plus CPUCTL_PARAM_GET_ADPT_HINT_ADDR, which has no SET
 * counterpart. Exists so every get_param() call site below names the
 * GET-direction id it's asking for instead of reusing a SET_-prefixed
 * constant -- mirrors cpucp firmware's enum cpuctl_scmi_get_param_id
*/

/* GET-only, mirrors cpucp's CPUCTL_PARAM_GET_PREFETCH_CURR_THROTTLE. Unlike
 * PARAM_GET_PREFETCH_THROTTLE, this never returns the "-1"/ADAPTIVE sentinel,
 * so it can show cpucp's adpt_throttle closed-loop override actually driving
 * the register while prefetch_ctl still reports the OS's own vote (including
 * "-1"/ADAPTIVE).
 */
#define CPUCTL_PARAM_GET_PREFETCH_CURR_THROTTLE	9

enum cpuctl_get_param {
	PARAM_GET_PREFETCH_THROTTLE   = PARAM_SET_PREFETCH_THROTTLE,
	PARAM_GET_LLCWB_CTL           = PARAM_SET_LLCWB_CTL,
	PARAM_GET_L2CG_MIN_FREQ       = PARAM_SET_L2CG_MIN_FREQ,
	PARAM_GET_L2CG_MAX_FREQ       = PARAM_SET_L2CG_MAX_FREQ,
	PARAM_GET_PREFETCH_RANGE_MIN  = PARAM_SET_PREFETCH_RANGE_MIN,
	PARAM_GET_PREFETCH_RANGE_MAX  = PARAM_SET_PREFETCH_RANGE_MAX,
	PARAM_GET_ADPT_HINT_ADDR      = CPUCTL_PARAM_GET_ADPT_HINT_ADDR,
	PARAM_GET_PREFETCH_CURR_THROTTLE = CPUCTL_PARAM_GET_PREFETCH_CURR_THROTTLE,
};

/* qcom_cpuctl_probe() only needs the SCMI *transport* to be up
 * (devm_protocol_get() succeeding), not cpucp's own cpuctl_init() to have
 * run -- that's a separate, remote-processor-side boot step that registers
 * the vendor callback actually answering CPUCTL_PARAM_GET_ADPT_HINT_ADDR.
 * If probe wins that race, the GET_PARAM lands on cpucp's generic
 * "no callback registered for this algo_str yet" fallback, which reports
 * transport success (ret=0) but never populates addr, leaving it 0. Retry
 * on a timer instead of permanently giving up on the fastchannel.
 */
#define ADPT_HINT_RETRY_DELAY_MS	100
#define ADPT_HINT_RETRY_MAX		50	/* ~5s, well past cpucp's typical init window */

struct cpuctl_scmi_req {
	u64 mpidr;
	u32 value;
} __packed;

static struct kobject cpuctl_kobj;
static struct scmi_protocol_handle *ph;
static const struct qcom_scmi_vendor_ops *ops;
static struct scmi_device *sdev;

static void __iomem *adpt_hint_reg;
static struct device *adpt_hint_dev;
static struct delayed_work adpt_hint_retry_work;
static unsigned int adpt_hint_retry_count;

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

#define CPUCTL_ATTR_RO(_name)						\
static struct qcom_cpuctl_attr _name =					\
__ATTR(_name, 0444, show_##_name, NULL)				\

static int cpuctl_set_param(u32 param_id, u32 value, u32 max_value)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
		.value = value,
	};

	/* CPUCTL_PREFETCH_CTL_ADAPTIVE is always > any real max_value (100
	 * for prefetch_ctl; the other callers never pass it) -- exempt it
	 * from the range check rather than smuggling it past this generic
	 * helper via a bumped max_value.
	 */
	if (value > max_value && value != CPUCTL_PREFETCH_CTL_ADAPTIVE)
		return -EINVAL;

	return ops->set_param(ph, &req, CPUCTL_ALGO_STR, param_id, sizeof(req));
}

static ssize_t store_prefetch_ctl(struct kobject *kobj, struct attribute *attr,
				   const char *buf, size_t count)
{
	s32 level;
	u32 value;
	int ret;

	/* Signed parse so a literal "-1" is representable -- kstrtou32()
	 * would reject it outright. -1 maps to CPUCTL_PREFETCH_CTL_ADAPTIVE;
	 * every other value must fall inside the real 0-100 HW-control range.
	 */
	if (kstrtos32(buf, 0, &level) < 0)
		return -EINVAL;

	if (level < -1 || level > CPUCTL_PREFETCH_THROTTLE_MAX)
		return -EINVAL;

	value = (level == -1) ? CPUCTL_PREFETCH_CTL_ADAPTIVE : (u32)level;

	ret = cpuctl_set_param(PARAM_SET_PREFETCH_THROTTLE, value,
				CPUCTL_PREFETCH_THROTTLE_MAX);

	return (ret < 0) ? ret : count;
}

static int cpuctl_get_prefetch_ctl(u32 *value)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	int ret;

	/* get_param() reuses the same buffer for the tx request (mpidr) and
	 * the rx response (value), so it must be sized for the larger of
	 * the two.
	 */
	BUILD_BUG_ON(sizeof(req) < sizeof(*value));

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_PREFETCH_THROTTLE,
			      sizeof(req), sizeof(*value));
	if (ret < 0)
		return ret;

	memcpy(value, &req, sizeof(*value));
	*value = le32_to_cpu(*value);

	return 0;
}

static ssize_t show_prefetch_ctl(struct kobject *kobj, struct attribute *attr,
				  char *buf)
{
	u32 value;
	int ret;

	ret = cpuctl_get_prefetch_ctl(&value);
	if (ret < 0)
		return ret;

	/* Report back the same "-1" sentinel a caller writes to select
	 * adaptive mode, instead of its unsigned wire value (U32_MAX).
	 */
	if (value == CPUCTL_PREFETCH_CTL_ADAPTIVE)
		return scnprintf(buf, SZ_4K, "-1\n");

	return scnprintf(buf, SZ_4K, "%u\n", value);
}

/* See CPUCTL_PARAM_GET_PREFETCH_CURR_THROTTLE above -- read-only, OS-facing
 * scale (0-100), same as show_prefetch_ctl() except this never prints the
 * "-1"/ADAPTIVE sentinel, since firmware's prefetch_curr_throttle_get()
 * always resolves to a concrete engaged level.
 */
static ssize_t show_prefetch_curr_throttle(struct kobject *kobj, struct attribute *attr,
					    char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_PREFETCH_CURR_THROTTLE,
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

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_LLCWB_CTL,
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

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_L2CG_MIN_FREQ,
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

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_L2CG_MAX_FREQ,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

static ssize_t store_adpt_throttle_min(struct kobject *kobj, struct attribute *attr,
					const char *buf, size_t count)
{
	u32 value;
	int ret;

	if (kstrtou32(buf, 0, &value) < 0)
		return -EINVAL;

	ret = cpuctl_set_param(PARAM_SET_PREFETCH_RANGE_MIN, value,
				CPUCTL_PREFETCH_THROTTLE_MAX);

	return (ret < 0) ? ret : count;
}

static ssize_t show_adpt_throttle_min(struct kobject *kobj, struct attribute *attr,
				       char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_PREFETCH_RANGE_MIN,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

static ssize_t store_adpt_throttle_max(struct kobject *kobj, struct attribute *attr,
					const char *buf, size_t count)
{
	u32 value;
	int ret;

	if (kstrtou32(buf, 0, &value) < 0)
		return -EINVAL;

	ret = cpuctl_set_param(PARAM_SET_PREFETCH_RANGE_MAX, value,
				CPUCTL_PREFETCH_THROTTLE_MAX);

	return (ret < 0) ? ret : count;
}

static ssize_t show_adpt_throttle_max(struct kobject *kobj, struct attribute *attr,
				       char *buf)
{
	struct cpuctl_scmi_req req = {
		.mpidr = CPUCTL_MPIDR_BROADCAST,
	};
	u32 value;
	int ret;

	ret = ops->get_param(ph, &req, CPUCTL_ALGO_STR, PARAM_GET_PREFETCH_RANGE_MAX,
			      sizeof(req), sizeof(value));
	if (ret < 0)
		return ret;

	memcpy(&value, &req, sizeof(value));

	return scnprintf(buf, SZ_4K, "%u\n", le32_to_cpu(value));
}

#define CPUCTL_KERNEL_HINT_PROFILE_OFF	0
#define CPUCTL_KERNEL_HINT_PROFILE_ON	1

int qcom_cpuctl_set_kernel_hint(u8 enable)
{
	if (!adpt_hint_reg)
		return -ENODEV;

	writel(enable ? CPUCTL_KERNEL_HINT_PROFILE_ON : CPUCTL_KERNEL_HINT_PROFILE_OFF,
	       adpt_hint_reg);

	return 0;
}
EXPORT_SYMBOL_GPL(qcom_cpuctl_set_kernel_hint);

CPUCTL_ATTR_RW(prefetch_ctl);
CPUCTL_ATTR_RO(prefetch_curr_throttle);
CPUCTL_ATTR_RW(llcwb_ctl);
CPUCTL_ATTR_RW(l2cg_min_freq);
CPUCTL_ATTR_RW(l2cg_max_freq);
CPUCTL_ATTR_RW(adpt_throttle_min);
CPUCTL_ATTR_RW(adpt_throttle_max);

static struct attribute *cpuctl_settings_attrs[] = {
	&prefetch_ctl.attr,
	&prefetch_curr_throttle.attr,
	&llcwb_ctl.attr,
	&l2cg_min_freq.attr,
	&l2cg_max_freq.attr,
	&adpt_throttle_min.attr,
	&adpt_throttle_max.attr,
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

static void qcom_cpuctl_setup_adpt_hint(struct device *dev)
{
	/*
	 * CPUCTL_PARAM_GET_ADPT_HINT_ADDR's reply carries the fastchannel
	 * address at offset 0, with no leading status word -- the same shape
	 * every other fastchannel-address reader in this tree expects (see
	 * cpuss_telemetry.c's sh_mem_base_address read). Decoding it into a
	 * struct with an int ahead of the address silently mis-reads it:
	 * qcom_scmi_get_param() bounds the reply only from above and then
	 * memcpy()s exactly rx.len bytes into the caller's buffer, so the
	 * address lands in the leading field, the tail keeps its zero-init,
	 * and the call still reports ret == 0.
	 *
	 * The reply length itself is not pinned down: cpucp may send the
	 * address as a bare u32 or as a u64. Since that memcpy() always starts
	 * at offset 0 and the size check (rx.len > rx_size) is a ceiling only,
	 * an over-sized zero-initialised buffer reads correctly for either --
	 * a 4-byte reply leaves the upper half zero -- while an exactly-u64
	 * request would be rejected outright with -EMSGSIZE by a longer reply.
	 */
	u64 reply[2] = { };
	u64 addr;
	int ret;

	ret = ops->get_param(ph, reply, CPUCTL_ALGO_STR,
			      CPUCTL_PARAM_GET_ADPT_HINT_ADDR, 0, sizeof(reply));
	addr = reply[0];

	if (ret < 0 || !addr) {
		if (++adpt_hint_retry_count > ADPT_HINT_RETRY_MAX) {
			dev_info(dev, "adpt_hint fastchannel unavailable, ret=%d addr=0x%llx\n",
				 ret, addr);
			return;
		}

		schedule_delayed_work(&adpt_hint_retry_work,
				      msecs_to_jiffies(ADPT_HINT_RETRY_DELAY_MS));
		return;
	}

	adpt_hint_reg = devm_ioremap(dev, addr, sizeof(u32));
	if (!adpt_hint_reg) {
		dev_err(dev, "failed to ioremap adpt_hint reg 0x%llx\n", addr);
		return;
	}

	/* qcom_cpuctl.ko loads after sched-walt.ko qcom_cpuctl_set_kernel_hint()
	 * via a direct EXPORT_SYMBOL_GPL without
	 * making itself depend on a module that hasn't loaded yet. Register
	 * the writer here, once the fastchannel is actually usable -- see
	 * walt_register_cpuctl_hint_cb()
	 */
	walt_register_cpuctl_hint_cb(qcom_cpuctl_set_kernel_hint);
}

static void qcom_cpuctl_adpt_hint_retry_work(struct work_struct *work)
{
	/* Deliberately not &cpuctl_pdev->dev: platform_device_register_data()
	 * runs probe -- and hence the first schedule_delayed_work() -- before
	 * its return value is assigned to cpuctl_pdev, so cpuctl_pdev is still
	 * NULL while this work is already queued. probe stashes the device it
	 * was handed instead, which is valid for as long as this work can run
	 * (remove() cancels it synchronously).
	 */
	qcom_cpuctl_setup_adpt_hint(adpt_hint_dev);
}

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

	adpt_hint_dev = &pdev->dev;
	qcom_cpuctl_setup_adpt_hint(adpt_hint_dev);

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
	cancel_delayed_work_sync(&adpt_hint_retry_work);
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

	INIT_DELAYED_WORK(&adpt_hint_retry_work, qcom_cpuctl_adpt_hint_retry_work);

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
MODULE_SOFTDEP("pre: qcom_scmi_client sched-walt");
MODULE_DESCRIPTION("QCOM CPU granular feature control SCMI driver");
MODULE_LICENSE("GPL");
