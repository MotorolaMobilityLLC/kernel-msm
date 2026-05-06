// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
/*
 * QCOM Dynamic Hardware Limits Setting Driver
 * Exposes:
 *   /sys/kernel/dynamic-limits/cpu<N>-<M>/
 *     +-- cluster_id
 *     +-- cpu-dynamic-limits/
 *         +-- cpu_tj_threshold
 *         +-- cpu_bcl0
 *         +-- cpu_bcl1
 *         +-- cpu_bcl2
 *         +-- cpu_tj_profile
 */

#define pr_fmt(fmt) "qti_dyntj_trip: " fmt

#include <linux/ipc_logging.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/kobject.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/qcom_scmi_vendor.h>
#include <linux/rcupdate.h>
#include <linux/sched/clock.h>
#include <linux/scmi_protocol.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/thermal.h>

#define DYN_TJ_SCMI_ALGO_STR "dyntj"
#define OL_TJ_THRESHOLD      0x1
#define OL_TJ_THRESHOLD_V2   0x2
#define TJ_PROFILE           0x3
#define BCL_PERCENT          0x4

#define IPC_LOGPAGES 2
#define QDHTT_DBG_DATA(dyn_th, msg, args...) do {		     \
		dev_dbg((dyn_th)->dev, "%s:" msg, __func__, ##args); \
		if ((dyn_th) && (dyn_th)->ipc_log) {		     \
			ipc_log_string((dyn_th)->ipc_log,	     \
			"[%s] " msg "\n", current->comm, ##args);    \
		}						     \
	} while (0)

#define BCL_MAX_CH      3
#define MIN_THRESHOLD   80000
#define MAX_THRESHOLD   120000
#define MIN_PROFILE     0
#define MAX_PROFILE     100
#define ALL_CORE_GROUPS 0xFFFFFFFF

struct drv_config {
	bool v2_protocol;
};

struct dynamic_limits_data; /* forward */

struct dyn_hw_trip {
	char name[THERMAL_NAME_LENGTH];
	struct scmi_device *sdev;
	struct device *dev;
	const struct qcom_scmi_vendor_ops *ops;
	struct scmi_protocol_handle *ph;
	struct thermal_zone_device *tz;
	u32 cluster_id;
	u32 core_group_id;
	void *ipc_log;
	int last_thresh_req;
	u64 last_req_ts;
	const struct drv_config *config;

	/* kobject/sysfs instance data */
	struct dynamic_limits_data *limits_data;
};

/* ================= Global sysfs root: /sys/kernel/dynamic-limits ================= */

static struct kobject *dyn_limits_root_kobj;

static int __init dyn_limits_root_create(void)
{
	dyn_limits_root_kobj = kobject_create_and_add("dynamic-limits", kernel_kobj);
	if (!dyn_limits_root_kobj) {
		pr_err("failed to create /sys/kernel/dynamic-limits\n");
		return -ENOMEM;
	}
	return 0;
}

static void __exit dyn_limits_root_destroy(void)
{
	if (dyn_limits_root_kobj) {
		kobject_put(dyn_limits_root_kobj);
		dyn_limits_root_kobj = NULL;
	}
}

/* ===================== kobject-based sysfs support ===================== */

struct dyn_kobj_attr {
	struct kobj_attribute kattr;
	int index; /* for cpu_bcl{0,1,2} */
};

struct dynamic_limits_data {
	/* kobject representing /sys/kernel/dynamic-limits/cluster<N>-cg<M> */
	struct kobject kobj;

	/* serialization for internal state */
	struct mutex lock;

	/* back pointer to hw driver context */
	struct dyn_hw_trip *dyn_th;

	/* state exposed over sysfs */
	int threshold;			/* Tj threshold value */
	int throttle_pct[BCL_MAX_CH];	/* 0..100 per channel */
	int profile;			/* Tj profile enum */

	/* root-level attrs under cluster<N>-cg<M>/ */
	struct kobj_attribute attr_cluster_id;
	struct attribute *root_attrs[2];	/* cluster_id + NULL */
	struct attribute_group root_group;

	/* attrs under cluster<N>-cg<M>/cpu-dynamic-limits/ */
	struct kobj_attribute attr_tj_threshold;
	struct dyn_kobj_attr  attr_bcl[BCL_MAX_CH];
	struct kobj_attribute attr_tj_profile;

	struct attribute      *limits_attrs[6];	/* 5 attrs + NULL */
	struct attribute_group limits_group;
};

static inline struct dynamic_limits_data *
to_dyn_limits_data(struct kobject *kobj)
{
	return container_of(kobj, struct dynamic_limits_data, kobj);
}

static inline struct dyn_kobj_attr *
to_dyn_kattr(struct kobj_attribute *kattr)
{
	return container_of(kattr, struct dyn_kobj_attr, kattr);
}

/* -------- Helper to safely decouple sysfs from driver state -------- */
static inline struct dyn_hw_trip *dyn_get_hw_trip(struct dynamic_limits_data *d)
{
	return READ_ONCE(d->dyn_th);
}

static u32 get_core_group_bit_mask(int core_group_id)
{
	u32 bit_mask = 0x1;

	if (core_group_id > 31)
		return 0;

	return bit_mask <<= core_group_id; /* (1 << core_group_id) */
}

/* ========================= SCMI helpers (unchanged) ========================= */

struct dyn_hw_set_param_payload {
	u32 cluster_id;
	int32_t trip_temp;
} __packed;

struct dyn_hw_get_param_payload {
	int32_t data;
} __packed;

struct dyn_hw_set_param_payload_v2 {
	u32 payload0;	/* cluster id */
	u32 payload1;	/* core group bit mask (1<<cg) */
	u32 payload2;	/* trip temperature */
} __packed;

struct dyn_hw_get_param_payload_v2 {
	u32 payload0;	/* cluster id / returned trip temperature */
	u32 payload1;	/* core_group_id */
} __packed;

struct dyn_hw_set_param_bcl_payload_v2 {
	u32 payload0;	/* cluster id */
	u32 payload1;	/* core group bit mask */
	u32 payload2;	/* BCL LVL (0-2) */
	u32 payload3;	/* percentage (0-100%) */
} __packed;

struct dyn_hw_get_param_bcl_payload_v2 {
	u32 payload0;	/* cluster id / returned percentage (0-100%) */
	u32 payload1;	/* core_group_id */
	u32 payload2;	/* BCL LVL (0-2) */
} __packed;

struct dyn_hw_set_param_tj_profile_payload_v2 {
	u32 payload0;	/* cluster id */
	u32 payload1;	/* core group bit mask */
	u32 payload2;	/* profile id (enum) */
} __packed;

struct dyn_hw_get_param_tj_profile_payload_v2 {
	u32 payload0;	/* cluster id / returned profile id */
	u32 payload1;	/* core_group_id */
} __packed;

static int qcom_scmi_vp_set_tj_threshold(struct dyn_hw_trip *dyn_th, int ch, int tj_threshold)
{
	int ret = 0;
	u64 algo_str = 0;
	struct dyn_hw_set_param_payload_v2 p;

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));

	p.payload0 = dyn_th->cluster_id;
	p.payload1 = get_core_group_bit_mask(dyn_th->core_group_id);
	p.payload2 = tj_threshold;

	ret = dyn_th->ops->set_param(dyn_th->ph, &p, algo_str, OL_TJ_THRESHOLD_V2, sizeof(p));
	if (ret < 0)
		dev_err(dyn_th->dev, "Error setting tj_threshold=%d: %d\n", tj_threshold, ret);
	else
		dev_dbg(dyn_th->dev, "Wrote Tj Threshold=%d (cluster %u cg %u)\n",
				tj_threshold, dyn_th->cluster_id, dyn_th->core_group_id);
	return ret;
}

static int qcom_scmi_vp_get_tj_threshold(struct dyn_hw_trip *dyn_th, int ch, int *tj_threshold)
{
	u64 algo_str = 0;
	int ret;
	struct dyn_hw_get_param_payload_v2 p = {0};

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));
	p.payload0 = dyn_th->cluster_id;
	p.payload1 = dyn_th->core_group_id;

	ret = dyn_th->ops->get_param(dyn_th->ph, &p, algo_str,
			OL_TJ_THRESHOLD_V2, sizeof(p), sizeof(p));
	if (ret < 0) {
		dev_err(dyn_th->dev, "Error getting tj_threshold: %d\n", ret);
	} else {
		*tj_threshold = p.payload0;
		dev_dbg(dyn_th->dev, "Read Tj Threshold=%d (cluster %u cg %u)\n",
				*tj_threshold, dyn_th->cluster_id, dyn_th->core_group_id);
	}
	return ret;
}

static int qcom_scmi_vp_set_bcl_percent(struct dyn_hw_trip *dyn_th, int ch, int bcl_percent)
{
	int ret = 0;
	u64 algo_str = 0;
	struct dyn_hw_set_param_bcl_payload_v2 p;

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));

	p.payload0 = dyn_th->cluster_id;
	p.payload1 = get_core_group_bit_mask(dyn_th->core_group_id);
	p.payload2 = ch;
	p.payload3 = bcl_percent;

	ret = dyn_th->ops->set_param(dyn_th->ph, &p, algo_str, BCL_PERCENT, sizeof(p));
	if (ret < 0)
		dev_err(dyn_th->dev, "Error setting BCL%d=%d: %d\n", ch, bcl_percent, ret);
	else
		dev_dbg(dyn_th->dev, "Wrote BCL%d=%d (cluster %u cg %u)\n",
				ch, bcl_percent, dyn_th->cluster_id, dyn_th->core_group_id);
	return ret;
}

static int qcom_scmi_vp_get_bcl_percent(struct dyn_hw_trip *dyn_th, int ch, int *bcl_percent)
{
	u64 algo_str = 0;
	int ret;
	struct dyn_hw_get_param_bcl_payload_v2 p = {0};

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));

	p.payload0 = dyn_th->cluster_id;
	p.payload1 = dyn_th->core_group_id;
	p.payload2 = ch;

	ret = dyn_th->ops->get_param(dyn_th->ph, &p, algo_str, BCL_PERCENT, sizeof(p), sizeof(p));
	if (ret < 0)
		dev_err(dyn_th->dev, "Error getting BCL%d: %d\n", ch, ret);
	else {
		*bcl_percent = p.payload0;
		dev_dbg(dyn_th->dev, "Read BCL%d=%d (cluster %u cg %u)\n",
				ch, *bcl_percent, dyn_th->cluster_id, dyn_th->core_group_id);
	}
	return ret;
}

static int qcom_scmi_vp_set_tj_profile(struct dyn_hw_trip *dyn_th, int ch, int tj_profile)
{
	int ret = 0;
	u64 algo_str = 0;
	struct dyn_hw_set_param_tj_profile_payload_v2 p;

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));

	p.payload0 = dyn_th->cluster_id;
	p.payload1 = get_core_group_bit_mask(dyn_th->core_group_id);
	p.payload2 = tj_profile;

	ret = dyn_th->ops->set_param(dyn_th->ph, &p, algo_str, TJ_PROFILE, sizeof(p));
	if (ret < 0)
		dev_err(dyn_th->dev, "Error setting tj_profile=%d: %d\n", tj_profile, ret);
	else
		dev_dbg(dyn_th->dev, "Wrote Tj Profile=%d (cluster %u cg %u)\n",
				tj_profile, dyn_th->cluster_id, dyn_th->core_group_id);
	return ret;
}

static int qcom_scmi_vp_get_tj_profile(struct dyn_hw_trip *dyn_th, int ch, int *tj_profile)
{
	u64 algo_str = 0;
	int ret;
	struct dyn_hw_get_param_tj_profile_payload_v2 p = {0};

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));
	p.payload0 = dyn_th->cluster_id;
	p.payload1 = dyn_th->core_group_id;

	ret = dyn_th->ops->get_param(dyn_th->ph, &p, algo_str, TJ_PROFILE, sizeof(p), sizeof(p));
	if (ret < 0)
		dev_err(dyn_th->dev, "Error getting tj_profile: %d\n", ret);
	else {
		*tj_profile = p.payload0;
		dev_dbg(dyn_th->dev, "Read Tj Profile=%d (cluster %u cg %u)\n",
				*tj_profile, dyn_th->cluster_id, dyn_th->core_group_id);
	}
	return ret;
}

/* ================== kobject-based sysfs show/store ================== */

/* cluster_id: read-only (0444); prints "<cluster_id>-<core_group_id>" */
static ssize_t cluster_id_show_kobj(struct kobject *kobj,
			struct kobj_attribute *attr, char *buf)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	struct dyn_hw_trip *dyn = data ? data->dyn_th : NULL;
	int cluster_id = dyn ? dyn->cluster_id : -1;
	int core_group_id = dyn ? dyn->core_group_id : -1;

	return sysfs_emit(buf, "%d-%d\n", cluster_id, core_group_id);
}

/* cpu_tj_threshold (0644) */
static ssize_t dynamic_tj_threshold_show_kobj(struct kobject *kobj,
			struct kobj_attribute *attr, char *buf)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	int ch = 0;
	int val;

	mutex_lock(&data->lock);
	if (!dyn_get_hw_trip(data) || !dyn_get_hw_trip(data)->ops) {
		mutex_unlock(&data->lock);
		return -ENODEV;
	}
	if (qcom_scmi_vp_get_tj_threshold(data->dyn_th, ch, &val))
		val = data->threshold;
	if (data->dyn_th)
		dev_dbg(data->dyn_th->dev, "%s: tj threshold=%d", __func__, val);
	mutex_unlock(&data->lock);

	return sysfs_emit(buf, "%d\n", val);
}

static ssize_t dynamic_tj_threshold_store_kobj(struct kobject *kobj,
			struct kobj_attribute *attr,
			const char *buf, size_t count)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	int ch = 0;
	int v, ret;

	ret = kstrtoint(buf, 10, &v);
	if (ret)
		return ret;
	if (v < MIN_THRESHOLD || v > MAX_THRESHOLD)
		return -EINVAL;

	mutex_lock(&data->lock);
	if (!dyn_get_hw_trip(data) || !dyn_get_hw_trip(data)->ops) {
		mutex_unlock(&data->lock);
		return -ENODEV;
	}
	data->threshold = v;
	qcom_scmi_vp_set_tj_threshold(data->dyn_th, ch, v);
	if (data->dyn_th)
		dev_dbg(data->dyn_th->dev, "%s: tj threshold=%d, cluster %d",
				__func__, v, dyn_get_hw_trip(data)->cluster_id);
	mutex_unlock(&data->lock);

	return count;
}

/* cpu_bcl{0,1,2} (0644) */
static ssize_t dynamic_bcl_throttle_show_kobj(struct kobject *kobj,
			struct kobj_attribute *kattr, char *buf)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	struct dyn_kobj_attr *attr = to_dyn_kattr(kattr);
	int ch = attr->index;
	int val;

	if (ch < 0 || ch >= BCL_MAX_CH)
		return -ENODEV;

	mutex_lock(&data->lock);
	if (!dyn_get_hw_trip(data) || !dyn_get_hw_trip(data)->ops) {
		mutex_unlock(&data->lock);
		return -ENODEV;
	}
	if (qcom_scmi_vp_get_bcl_percent(data->dyn_th, ch, &val))
		val = data->throttle_pct[ch];
	if (data->dyn_th)
		dev_dbg(data->dyn_th->dev, "%s: throttle_pct[%d]=%d", __func__, ch, val);
	mutex_unlock(&data->lock);

	return sysfs_emit(buf, "%d\n", val);
}

static ssize_t dynamic_bcl_throttle_store_kobj(struct kobject *kobj,
			struct kobj_attribute *kattr,
			const char *buf, size_t count)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	struct dyn_kobj_attr *attr = to_dyn_kattr(kattr);
	int ch = attr->index;
	int v, ret;

	if (ch < 0 || ch >= BCL_MAX_CH)
		return -ENODEV;

	ret = kstrtoint(buf, 10, &v);
	if (ret)
		return ret;
	if (v < 0 || v > 100)
		return -EINVAL;

	mutex_lock(&data->lock);
	if (!dyn_get_hw_trip(data) || !dyn_get_hw_trip(data)->ops) {
		mutex_unlock(&data->lock);
		return -ENODEV;
	}
	data->throttle_pct[ch] = v;
	qcom_scmi_vp_set_bcl_percent(data->dyn_th, ch, v);
	if (data->dyn_th)
		dev_dbg(data->dyn_th->dev, "%s: throttle_pct[%d]=%d, cluster %d",
				__func__, ch, v, dyn_get_hw_trip(data)->cluster_id);
	mutex_unlock(&data->lock);

	return count;
}

/* cpu_tj_profile (0644) */
static ssize_t dynamic_tj_profile_show_kobj(struct kobject *kobj,
			struct kobj_attribute *attr, char *buf)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	int ch = 0;
	int val;

	mutex_lock(&data->lock);
	if (!dyn_get_hw_trip(data) || !dyn_get_hw_trip(data)->ops) {
		mutex_unlock(&data->lock);
		return -ENODEV;
	}
	if (qcom_scmi_vp_get_tj_profile(data->dyn_th, ch, &val))
		val = data->profile;
	if (data->dyn_th)
		dev_dbg(data->dyn_th->dev, "%s: tj profile=%d", __func__, val);
	mutex_unlock(&data->lock);

	return sysfs_emit(buf, "%d\n", val);
}

static ssize_t dynamic_tj_profile_store_kobj(struct kobject *kobj,
			struct kobj_attribute *attr,
			const char *buf, size_t count)
{
	struct dynamic_limits_data *data = to_dyn_limits_data(kobj);
	int ch = 0;
	int v, ret;

	ret = kstrtoint(buf, 10, &v);
	if (ret)
		return ret;
	if (v < MIN_PROFILE || v > MAX_PROFILE)
		return -EINVAL;

	mutex_lock(&data->lock);
	if (!dyn_get_hw_trip(data) || !dyn_get_hw_trip(data)->ops) {
		mutex_unlock(&data->lock);
		return -ENODEV;
	}
	data->profile = v;
	qcom_scmi_vp_set_tj_profile(data->dyn_th, ch, v);
	if (data->dyn_th)
		dev_dbg(data->dyn_th->dev, "%s: tj profile=%d, cluster %d",
				__func__, v, dyn_get_hw_trip(data)->cluster_id);
	mutex_unlock(&data->lock);

	return count;
}

/* -------------------- kobject type and lifecycle --------------------- */

static void dynamic_limits_kobj_release(struct kobject *kobj)
{
	/* Memory is devres-managed; nothing to free here. */
}

static const struct kobj_type dynamic_limits_ktype = {
	.release = dynamic_limits_kobj_release,
	.sysfs_ops = &kobj_sysfs_ops,
	/* Explicit groups installed; no default_attrs */
};

/*
 * Creates:
 *   /sys/kernel/dynamic-limits/cpu<N>-<M>/
 *     +-- cluster_id
 *     +-- cpu-dynamic-limits/{cpu_tj_threshold,cpu_bcl0,1,2,cpu_tj_profile}
 */
static int init_dynamic_limits_sysfs(struct platform_device *pdev, struct dyn_hw_trip *dyn_th)
{
	static const char *const bcl_names[BCL_MAX_CH] = { "cpu_bcl0", "cpu_bcl1", "cpu_bcl2" };
	struct device *dev = &pdev->dev;
	struct dynamic_limits_data *data;
	int ret, i;

	if (!dyn_limits_root_kobj) {
		dev_err(dev, "dynamic-limits root not initialized\n");
		return -ENODEV;
	}

	data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	mutex_init(&data->lock);
	data->dyn_th = dyn_th;

	/*
	 * All initial defaults are set to an invalid value. This way it is clear
	 * whether the commumication over SCMI is working or not.
	 */
	data->threshold = -1;
	data->throttle_pct[0] = -1;
	data->throttle_pct[1] = -1;
	data->throttle_pct[2] = -1;
	data->profile = -1;

	/* /sys/kernel/dynamic-limits/cpu<N>-<M> */
	kobject_init(&data->kobj, &dynamic_limits_ktype);
	ret = kobject_add(&data->kobj, dyn_limits_root_kobj,
		"cpu%u-%u", dyn_th->cluster_id, dyn_th->core_group_id);
	if (ret)
		goto err_put_kobj;

	/* root-level: cluster_id */
	sysfs_attr_init(&data->attr_cluster_id.attr);
	data->attr_cluster_id.attr.name = "cluster_id";
	data->attr_cluster_id.attr.mode = 0444;
	data->attr_cluster_id.show  = cluster_id_show_kobj;
	data->attr_cluster_id.store = NULL;

	data->root_attrs[0] = &data->attr_cluster_id.attr;
	data->root_attrs[1] = NULL;

	data->root_group.name  = NULL; /* root of cpu<N>-<M> */
	data->root_group.attrs = data->root_attrs;

	ret = sysfs_create_group(&data->kobj, &data->root_group);
	if (ret)
		goto err_put_kobj;

	/* subdir: cpu-dynamic-limits */
	/* cpu_tj_threshold */
	sysfs_attr_init(&data->attr_tj_threshold.attr);
	data->attr_tj_threshold.attr.name = "cpu_tj_threshold";
	data->attr_tj_threshold.attr.mode = 0644;
	data->attr_tj_threshold.show  = dynamic_tj_threshold_show_kobj;
	data->attr_tj_threshold.store = dynamic_tj_threshold_store_kobj;

	/* cpu_bcl{0,1,2} */
	for (i = 0; i < BCL_MAX_CH; i++) {
		sysfs_attr_init(&data->attr_bcl[i].kattr.attr);
		data->attr_bcl[i].kattr.attr.name = bcl_names[i];
		data->attr_bcl[i].kattr.attr.mode = 0644;
		data->attr_bcl[i].kattr.show  = dynamic_bcl_throttle_show_kobj;
		data->attr_bcl[i].kattr.store = dynamic_bcl_throttle_store_kobj;
		data->attr_bcl[i].index = i;
	}

	/* cpu_tj_profile */
	sysfs_attr_init(&data->attr_tj_profile.attr);
	data->attr_tj_profile.attr.name = "cpu_tj_profile";
	data->attr_tj_profile.attr.mode = 0644;
	data->attr_tj_profile.show  = dynamic_tj_profile_show_kobj;
	data->attr_tj_profile.store = dynamic_tj_profile_store_kobj;

	/* build subdir group */
	data->limits_attrs[0] = &data->attr_tj_threshold.attr;
	data->limits_attrs[1] = &data->attr_bcl[0].kattr.attr;
	data->limits_attrs[2] = &data->attr_bcl[1].kattr.attr;
	data->limits_attrs[3] = &data->attr_bcl[2].kattr.attr;
	data->limits_attrs[4] = &data->attr_tj_profile.attr;
	data->limits_attrs[5] = NULL;

	data->limits_group.name  = "cpu-dynamic-limits";
	data->limits_group.attrs = data->limits_attrs;

	ret = sysfs_create_group(&data->kobj, &data->limits_group);
	if (ret)
		goto err_remove_root_group;

	dyn_th->limits_data = data;

	dev_dbg(dev, "created /sys/kernel/dynamic-limits/cpu%u-%u\n",
			dyn_th->cluster_id, dyn_th->core_group_id);
	return 0;

err_remove_root_group:
	sysfs_remove_group(&data->kobj, &data->root_group);
err_put_kobj:
	/* to avoid a memory and sysfs refcount leak when kobject_add() fails */
	kobject_put(&data->kobj);
	mutex_destroy(&data->lock);
	return ret;
}

/* ===================== Thermal trip plumbing (legacy path) ===================== */

static int qcom_scmi_vp_set_trip_temp(struct dyn_hw_trip *dyn_th, int trip_temp)
{
	int ret = 0;
	u64 algo_str = 0;
	struct dyn_hw_set_param_payload trip_payload;

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));

	trip_payload.cluster_id = dyn_th->cluster_id;
	trip_payload.trip_temp = trip_temp;
	ret = dyn_th->ops->set_param(dyn_th->ph, &trip_payload, algo_str,
			OL_TJ_THRESHOLD, sizeof(trip_payload));
	if (ret < 0)
		dev_err(dyn_th->dev,
			"Error setting dyntj for trip:%d for %s ret=%d\n",
			trip_temp, dyn_th->name, ret);
	return ret;
}

static int qcom_scmi_vp_get_trip_temp(struct dyn_hw_trip *dyn_th, int *trip_temp)
{
	u64 algo_str = 0;
	int ret = 0;
	struct dyn_hw_get_param_payload trip_payload = {0};

	if (!dyn_th->ops)
		return -EPERM;

	strscpy((char *)&algo_str, DYN_TJ_SCMI_ALGO_STR, sizeof(algo_str));

	trip_payload.data = dyn_th->cluster_id;
	ret = dyn_th->ops->get_param(dyn_th->ph, &trip_payload, algo_str,
			OL_TJ_THRESHOLD, sizeof(trip_payload),
			sizeof(trip_payload));
	if (!ret)
		*trip_temp = trip_payload.data;
	if (ret < 0)
		dev_err(dyn_th->dev,
			"Error getting dyntj trip for %s ret=%d\n",
			dyn_th->name, ret);

	return ret;
}

static int qcom_dynamic_hw_get_cur_trip(struct thermal_zone_device *tzd, int *temp)
{
	struct dyn_hw_trip *dyn_th = thermal_zone_device_priv(tzd);

	return qcom_scmi_vp_get_trip_temp(dyn_th, temp);
}

static int qcom_dynamic_hw_set_trip_temp(struct thermal_zone_device *tzd,
			const struct thermal_trip *trip, int temp)
{
	int ret = 0;
	struct dyn_hw_trip *dyn_th = thermal_zone_device_priv(tzd);

	ret = qcom_scmi_vp_set_trip_temp(dyn_th, temp);
	if (ret < 0)
		return ret;

	QDHTT_DBG_DATA(dyn_th, "Dynamic threshold request for %s: %d",
			dyn_th->name, temp);
	dyn_th->last_thresh_req = temp;
	dyn_th->last_req_ts = sched_clock();

	return 0;
}

static const struct thermal_zone_device_ops tzone_ops = {
	.get_temp      = qcom_dynamic_hw_get_cur_trip,
	.set_trip_temp = qcom_dynamic_hw_set_trip_temp,
};

static struct thermal_zone_params tzone_params = {
	.governor_name = "user_space",
	.no_hwmon = true,
};

/* ========================== Probe / Remove ========================== */

static int qcom_dynamic_hw_thermal_trip_probe(struct platform_device *pdev)
{
	int ret;
	u32 cpu_cluster_id = 0;
	u32 cpu_core_group_id = 0;
	struct dyn_hw_trip *dyn_th = NULL;
	struct thermal_trip dyn_vendor_trip = {
		.type = THERMAL_TRIP_PASSIVE,
		.flags = THERMAL_TRIP_FLAG_RW_TEMP,
		.temperature = 0,
	};

	dyn_th = devm_kzalloc(&pdev->dev, sizeof(*dyn_th), GFP_KERNEL);
	if (!dyn_th)
		return -ENOMEM;

	dyn_th->dev = &pdev->dev;
	dyn_th->config = of_device_get_match_data(&pdev->dev);
	if (!dyn_th->config) {
		dev_err(&pdev->dev, "No OF match data for node %pOF\n", pdev->dev.of_node);
		return -EINVAL;
	}

	ret = of_property_read_u32(pdev->dev.of_node, "qcom,cpu-cluster-type", &cpu_cluster_id);
	if (ret < 0)
		return -ENODEV;

	ret = of_property_read_u32(pdev->dev.of_node, "qcom,cpu-core-group-type",
			&cpu_core_group_id);
	if (ret)
		cpu_core_group_id = 0; /* default */

	dyn_th->cluster_id = cpu_cluster_id;
	dyn_th->core_group_id = cpu_core_group_id;

	if (dyn_th->config->v2_protocol) {
		dyn_th->sdev = platform_get_qcom_scmi_device(QCOM_PLAT_CPUCP);
		if (IS_ERR(dyn_th->sdev)) {
			ret = PTR_ERR(dyn_th->sdev);
			if (ret != -EPROBE_DEFER)
				dev_err(&pdev->dev,
					"Error getting scmi_dev for CPU Dynamic Limits: %d\n",
					ret);
			return ret;
		}
		dyn_th->ops = dyn_th->sdev->handle->devm_protocol_get(dyn_th->sdev,
					QCOM_SCMI_VENDOR_PROTOCOL, &dyn_th->ph);
		if (IS_ERR(dyn_th->ops)) {
			ret = PTR_ERR(dyn_th->ops);
			dyn_th->ops = NULL;
			dev_err(&pdev->dev,
				"Error getting vendor protocol ops: %d\n", ret);
			return ret;
		}

		ret = init_dynamic_limits_sysfs(pdev, dyn_th);
		if (ret < 0)
			return ret;

		snprintf(dyn_th->name, THERMAL_NAME_LENGTH, "cpu-dyn-limits-%u-%u",
				cpu_cluster_id, cpu_core_group_id);
	} else {
		dyn_th->sdev = platform_get_qcom_scmi_device(QCOM_PLAT_CPUCP);
		if (IS_ERR(dyn_th->sdev)) {
			ret = PTR_ERR(dyn_th->sdev);
			if (ret != -EPROBE_DEFER)
				dev_err(&pdev->dev,
					"Error getting scmi_dev for cpu_cluster_%u cpu_core_group_%u: %d\n",
					cpu_cluster_id, cpu_core_group_id, ret);
			return ret;
		}
		dyn_th->ops = dyn_th->sdev->handle->devm_protocol_get(dyn_th->sdev,
					QCOM_SCMI_VENDOR_PROTOCOL, &dyn_th->ph);
		if (IS_ERR(dyn_th->ops)) {
			ret = PTR_ERR(dyn_th->ops);
			dyn_th->ops = NULL;
			dev_err(&pdev->dev, "Error getting vendor protocol ops: %d\n", ret);
			return ret;
		}

		snprintf(dyn_th->name, THERMAL_NAME_LENGTH, "cpu-hw-trip-%u-%u",
				cpu_cluster_id, cpu_core_group_id);

		ret = qcom_scmi_vp_get_trip_temp(dyn_th, &dyn_vendor_trip.temperature);
		if (ret < 0) {
			dev_warn(&pdev->dev,
				"SCMI read of initial trip failed (cluster %u): %d; default=0\n",
				cpu_cluster_id, ret);
			ret = 0; /* still register TZ so userspace can set later */
		}

		dyn_th->tz = thermal_zone_device_register_with_trips(dyn_th->name,
					&dyn_vendor_trip, 1, dyn_th,
					&tzone_ops, &tzone_params, 0, 0);
		if (IS_ERR(dyn_th->tz)) {
			ret = PTR_ERR(dyn_th->tz);
			dyn_th->tz = NULL;
			return ret;
		}
	}

	dyn_th->ipc_log = ipc_log_context_create(IPC_LOGPAGES, dyn_th->name, 0);
	if (!dyn_th->ipc_log)
		dev_err(dyn_th->dev, "%s: unable to create IPC Logging for %s\n",
				__func__, dyn_th->name);

	platform_set_drvdata(pdev, dyn_th);

	return 0;
}

static void qcom_dynamic_hw_thermal_trip_remove(struct platform_device *pdev)
{
	struct dyn_hw_trip *dyn_th = platform_get_drvdata(pdev);

	/*
	 * Teardown order to avoid UAF:
	 * 1) Remove kobject sysfs groups (stop new callbacks).
	 * 2) NULL backpointers to stop SCMI access.
	 * 3) Unregister thermal zone.
	 * 4) Destroy IPC log.
	 * devm frees allocations after return.
	 */
	if (dyn_th->limits_data) {
		mutex_destroy(&dyn_th->limits_data->lock);
		sysfs_remove_group(&dyn_th->limits_data->kobj, &dyn_th->limits_data->limits_group);
		sysfs_remove_group(&dyn_th->limits_data->kobj, &dyn_th->limits_data->root_group);
		WRITE_ONCE(dyn_th->limits_data->dyn_th, NULL);
		kobject_put(&dyn_th->limits_data->kobj);
		dyn_th->limits_data = NULL;
	}

	if (dyn_th->tz)
		thermal_zone_device_unregister(dyn_th->tz);

	if (dyn_th->ipc_log)
		ipc_log_context_destroy(dyn_th->ipc_log);

	dyn_th->ops = NULL;
	platform_set_drvdata(pdev, NULL);
}

/* ===================== OF match / driver registration ===================== */

static const struct drv_config dynamic_tj_threshold_config = {
	.v2_protocol = false,
};

static const struct drv_config dynamic_limits_config = {
	.v2_protocol = true,
};

static const struct of_device_id qcom_dynamic_hw_thermal_trip_table[] = {
	{ .compatible = "qcom,thermal-hw-trip",       .data = &dynamic_tj_threshold_config },
	{ .compatible = "qcom,dynamic-limits-config", .data = &dynamic_limits_config },
	{ }
};
MODULE_DEVICE_TABLE(of, qcom_dynamic_hw_thermal_trip_table);

static struct platform_driver qcom_dynamic_hw_thermal_trip_driver = {
	.driver = {
		.name = "qcom,thermal-hw-trip",
		.of_match_table = qcom_dynamic_hw_thermal_trip_table,
		.suppress_bind_attrs = true,
	},
	.probe  = qcom_dynamic_hw_thermal_trip_probe,
	.remove = qcom_dynamic_hw_thermal_trip_remove,
};

/* ======================== Module init/exit ======================== */

static int __init qti_dynamic_hw_trip_init(void)
{
	int ret;

	ret = dyn_limits_root_create();
	if (ret)
		return ret;

	ret = platform_driver_register(&qcom_dynamic_hw_thermal_trip_driver);
	if (ret) {
		dyn_limits_root_destroy();
		return ret;
	}
	return 0;
}

static void __exit qti_dynamic_hw_trip_exit(void)
{
	platform_driver_unregister(&qcom_dynamic_hw_thermal_trip_driver);
	dyn_limits_root_destroy();
}

module_init(qti_dynamic_hw_trip_init);
module_exit(qti_dynamic_hw_trip_exit);

MODULE_SOFTDEP("pre: qcom_scmi_client");
MODULE_DESCRIPTION("QCOM Dynamic Hardware Limits Setting Driver");
MODULE_LICENSE("GPL");
