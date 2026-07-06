// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/amba/bus.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/bitmap.h>
#include <linux/of.h>
#include <linux/coresight.h>
#include <linux/scmi_protocol.h>
#include <linux/qcom_scmi_vendor.h>
#include <linux/platform_device.h>

#include "coresight-priv.h"
#include "coresight-common.h"
#include "coresight-trace-noc.h"
#include "coresight-trace-id.h"
#include "coresight-qmi.h"

#define PARAM_GET_PLATFORM_CONFIG 0x1
#define PARAM_GET_UETM_CONFIG 0x2
#define PARAM_GET_UETM_VERSION 0x3
#define PARAM_SET_UETM_CONFIG 0x1
#define START_UETM_TRACE 0x1
#define STOP_UETM_TRACE 0x1
#define SCMI_UETM_ALGO_STR (0x5545544d) /*UETM ASCII*/
#define UETM_MINOR_VERSION_MASK 0xff
#define UETM_MAJOR_VERSION_SHIFT 16

#define UETM_MAX_STATE 4
#define UETM_MAX_CFG 2

#define UETM_CORE_LANE 2
#define UETM_UNCORE_LANE 4
#define UETM_QMX_LANE 4

#define UETM_CORE_CFG_NUM 1
#define UETM_UNCORE_CFG_NUM 2
#define UETM_QMX_CFG_NUM 2

#define LANE_IDX(n) (n / 2)
#define UETM_ATB_CFG_ATID_MASK GENMASK(6, 0)

static struct scmi_device *sdev;
static const struct qcom_scmi_vendor_ops *ops;
static struct scmi_protocol_handle *ph;

enum uetm_type {
	CORE_UETM = 2,
	UNCORE_UETM = 4,
	QMX_UETM = 5,
	CORE_GROUP_UETM = 6,
	LLC_UETM = 7,
	AON_UETM = 8,
	GBL_SOC_UETM = 9,
	CORE_GROUP_QMX_UETM = 10,
};

struct __packed uetm_version {
	uint32_t version;
};

struct __packed uetm_platform_config {
	uint32_t uetm_cnt;
	uint64_t base_addr;
	uint32_t size;
};

struct __packed uetm_param {
	uint8_t type;
	uint8_t cluster_id;
	uint8_t core_group_id;
	uint8_t core_id;
};

struct __packed uetm_platform_config_v1 {
	uint32_t uetm_cnt;
};

struct __packed uetm_config {
	uint8_t type;
	uint64_t base_address;
	uint32_t size;
	uint8_t cluster_id;
	uint8_t core_id;
};

struct uetm_reg_config {
	u64     ocla_cfg1;
	u64     atb_cfg;
	u64     uetm_cfg;
	u64     dmask_cfg[UETM_MAX_STATE][UETM_MAX_CFG];
	u64     tmask_cfg[UETM_MAX_STATE][UETM_MAX_CFG];
	u64     dmatch_cfg[UETM_MAX_STATE][UETM_MAX_CFG];
	u64     tmatch_cfg[UETM_MAX_STATE][UETM_MAX_CFG];
	u64     st_cfg[UETM_MAX_STATE];
	u64     cntr_cfg[UETM_MAX_STATE][UETM_MAX_CFG];
	u64     ocla_cfg2;
	u64     ocla_cfg;
	u64     diff_dmask_cfg[UETM_MAX_CFG];
	u64     reu_hwtrace_cfg;
	u64     lsu_hwtrace_cfg;
	u64     mmu_hwtrace_cfg;
	u64     custom_trace_cfg;
	u64     gbl_dtest_ctrl;
	u64     gbl_dtest1_ctrl;
	u64     gbl_qmx_dtest_ctrl;
};

struct uetm_instance {
	u8                traceid;
	uint32_t                uetm_id;
	struct coresight_device *csdev;
	struct uetm_reg_config  config;
	struct uetm_param       uetm_param;
	uint8_t                 state_idx;
	uint8_t                 lane_idx;
	uint8_t                 lane;
};


struct uetm_drvdata {
	void __iomem            *base;
	spinlock_t              spinlock;
	uint64_t                base_address;
	uint32_t                size;
	uint32_t                uetm_cnt;
	uint16_t                major_ver;
	uint16_t                minor_ver;
	struct uetm_instance    **uetm_instances;
	bool                    qdcp_support;
};

static const char * const str_uetm_type[] = {
	[CORE_UETM]		= "core_uetm",
	[UNCORE_UETM]		= "uncore_uetm",
	[QMX_UETM]		= "qmx_uetm",
	[CORE_GROUP_UETM]	= "core_group_uetm",
	[LLC_UETM]		= "llc_uetm",
	[AON_UETM]		= "aon_uetm",
	[GBL_SOC_UETM]		= "gbl_soc_uetm",
	[CORE_GROUP_QMX_UETM]	= "core_group_qmx_uetm",
};

DEFINE_CORESIGHT_DEVLIST(uetm_devs, "uetm");

static void uetm_scmi_get_uetm_version(struct uetm_drvdata *drvdata)
{
	struct uetm_version rx_value;
	int ret;

	ret = ops->get_param(ph, &rx_value, SCMI_UETM_ALGO_STR,
			PARAM_GET_UETM_VERSION, 0,
			sizeof(struct uetm_version));
	if (ret) {
		drvdata->minor_ver = 0;
		drvdata->major_ver = 0;
		return;
	}
	drvdata->minor_ver = rx_value.version & UETM_MINOR_VERSION_MASK;
	drvdata->major_ver = rx_value.version >> UETM_MAJOR_VERSION_SHIFT;
}

static int uetm_scmi_get_uetm_platform_config(struct uetm_drvdata *drvdata)
{
	struct uetm_platform_config rx_value;
	int ret;

	ret = ops->get_param(ph, &rx_value, SCMI_UETM_ALGO_STR,
			PARAM_GET_PLATFORM_CONFIG, 0,
			sizeof(struct uetm_platform_config));

	if (ret)
		return ret;

	drvdata->uetm_cnt = rx_value.uetm_cnt;

	return 0;
}

static int uetm_scmi_get_uetm_config(struct uetm_drvdata *drvdata)
{
	int ret = 0;
	uint32_t idx;
	struct uetm_instance *instance = drvdata->uetm_instances[0];
	struct uetm_param *uetm_param = &instance->uetm_param;
	struct uetm_config rx_value;

	for (idx = 0; idx < drvdata->uetm_cnt; idx++) {
		memcpy(&rx_value, (void *)&idx, sizeof(uint32_t));
		ret = ops->get_param(ph, &rx_value, SCMI_UETM_ALGO_STR,
			PARAM_GET_UETM_CONFIG, sizeof(uint32_t),
			sizeof(struct uetm_config));

		if (ret)
			continue;

		if (uetm_param->type == UNCORE_UETM) {
			if (rx_value.cluster_id == uetm_param->cluster_id
				&& rx_value.type == UNCORE_UETM)
				break;
		} else if (uetm_param->type == QMX_UETM) {
			if (rx_value.cluster_id == uetm_param->cluster_id
				&& rx_value.type == QMX_UETM)
				break;
		} else {
			if (rx_value.cluster_id == uetm_param->cluster_id
				&& rx_value.core_id == uetm_param->core_id)
				break;
		}

	}

	if (idx == drvdata->uetm_cnt)
		return -EINVAL;
	drvdata->base_address = rx_value.base_address;
	drvdata->size = rx_value.size;

	instance->uetm_id = idx;

	if (uetm_param->type == CORE_UETM)
		instance->lane = UETM_CORE_LANE;
	else if (uetm_param->type == UNCORE_UETM)
		instance->lane = UETM_UNCORE_LANE;
	else if (uetm_param->type == QMX_UETM)
		instance->lane = UETM_QMX_LANE;
	else
		return -EINVAL;

	return 0;
}

static int uetm_scmi_get_uetm_platform_config_v2(struct uetm_drvdata *drvdata)
{
	struct uetm_platform_config rx_value;
	int ret;

	ret = ops->get_param(ph, &rx_value, SCMI_UETM_ALGO_STR,
			PARAM_GET_PLATFORM_CONFIG, 0,
			sizeof(struct uetm_platform_config));

	if (ret)
		return ret;

	drvdata->uetm_cnt = rx_value.uetm_cnt;
	drvdata->base_address = rx_value.base_addr;
	drvdata->size = rx_value.size;
	return 0;
}

static int uetm_scmi_get_uetm_config_v2(uint32_t idx, struct uetm_instance *instance)
{
	int ret = 0;
	struct uetm_param rx_value;

	memcpy(&rx_value, (void *)&idx, sizeof(uint32_t));
	ret = ops->get_param(ph, &rx_value, SCMI_UETM_ALGO_STR,
		PARAM_GET_UETM_CONFIG, sizeof(uint32_t),
		sizeof(struct uetm_param));

	if (ret)
		return ret;

	memcpy(&instance->uetm_param, &rx_value, sizeof(struct uetm_param));

	if (rx_value.type == CORE_UETM)
		instance->lane = UETM_CORE_LANE;
	else
		instance->lane = UETM_UNCORE_LANE;

	instance->uetm_id = idx;

	return 0;
}



static int uetm_scmi_set_uetm_config(uint32_t uetm_id)
{
	return ops->set_param(ph, &uetm_id, SCMI_UETM_ALGO_STR,
			PARAM_SET_UETM_CONFIG, sizeof(uint32_t));
}

static int uetm_scmi_start_uetm_trace(uint32_t uetm_id)
{
	return ops->start_activity(ph, &uetm_id, SCMI_UETM_ALGO_STR,
			START_UETM_TRACE, sizeof(uint32_t));
}

static int uetm_scmi_stop_uetm_trace(uint32_t uetm_id)
{
	return ops->stop_activity(ph, &uetm_id, SCMI_UETM_ALGO_STR,
			STOP_UETM_TRACE, sizeof(uint32_t));
}

static int uetm_scmi_init(void)
{
	int ret = 0;

	sdev = get_qcom_scmi_device();

	if (IS_ERR(sdev)) {
		ret = PTR_ERR(sdev);
		pr_err("Error getting scmi_dev ret = %d\n", ret);
		return ret;
	}

	ops = sdev->handle->devm_protocol_get(sdev,
				QCOM_SCMI_VENDOR_PROTOCOL, &ph);
	if (IS_ERR(ops)) {
		pr_err("Error getting qcom_smci_vendor_protocal\n");
		return -EFAULT;
	}

	return ret;
}

static inline struct uetm_instance *to_uetm_instance(struct device *dev)
{
	return dev_get_drvdata(dev);
}

static inline struct uetm_drvdata *to_uetm_drvdata(struct device *dev)
{
	return dev_get_drvdata(dev->parent);
}

#ifndef sysfs_emit
#define sysfs_emit(buf, fmt, ...) scnprintf(buf, PAGE_SIZE, fmt, ##__VA_ARGS__)
#endif

#define DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(_name, _member)               \
static ssize_t _name##_show(struct device *dev,                          \
			    struct device_attribute *attr, char *buf)    \
{                                                                        \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	u64 v = READ_ONCE(config->_member);                              \
	return sysfs_emit(buf, "%#llx\n", (unsigned long long)v);        \
}                                                                        \
\
static ssize_t _name##_store(struct device *dev,                         \
			     struct device_attribute *attr,              \
			     const char *buf, size_t size)               \
{                                                                        \
	struct uetm_drvdata *drvdata = to_uetm_drvdata(dev);             \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	unsigned long val;                                               \
	if (kstrtoul(buf, 16, &val))                                     \
		return -EINVAL;                                          \
	spin_lock(&drvdata->spinlock);                                   \
	WRITE_ONCE(config->_member, (u64)val);                           \
	spin_unlock(&drvdata->spinlock);                                 \
	return size;                                                     \
}                                                                        \
static DEVICE_ATTR_RW(_name)

#define DEFINE_UETM_REG_CONFIG_ATTR_LANE_U64_RW(_name, _member)          \
static ssize_t _name##_show(struct device *dev,                          \
			    struct device_attribute *attr, char *buf)    \
{                                                                        \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	int lane = LANE_IDX(instance->lane_idx);                         \
	u64 v = READ_ONCE(config->_member[lane]);                        \
	return sysfs_emit(buf, "%#llx\n", (unsigned long long)v);        \
}                                                                        \
\
static ssize_t _name##_store(struct device *dev,                         \
			     struct device_attribute *attr,              \
			     const char *buf, size_t size)               \
{                                                                        \
	struct uetm_drvdata *drvdata = to_uetm_drvdata(dev);             \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	unsigned long val;                                               \
	int lane;                                                        \
	if (kstrtoul(buf, 16, &val))                                     \
		return -EINVAL;                                          \
	spin_lock(&drvdata->spinlock);                                   \
	lane = LANE_IDX(instance->lane_idx);                             \
	WRITE_ONCE(config->_member[lane], (u64)val);                     \
	spin_unlock(&drvdata->spinlock);                                 \
	return size;                                                     \
}                                                                        \
static DEVICE_ATTR_RW(_name)

#define DEFINE_UETM_REG_CONFIG_ATTR_STATE_U64_RW(_name, _member)         \
static ssize_t _name##_show(struct device *dev,                          \
			    struct device_attribute *attr, char *buf)    \
{                                                                        \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	int s = instance->state_idx;                                     \
	u64 v = READ_ONCE(config->_member[s]);                           \
	return sysfs_emit(buf, "%#llx\n", (unsigned long long)v);        \
}                                                                        \
\
static ssize_t _name##_store(struct device *dev,                         \
			     struct device_attribute *attr,              \
			     const char *buf, size_t size)               \
{                                                                        \
	struct uetm_drvdata *drvdata = to_uetm_drvdata(dev);             \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	unsigned long val;                                               \
	int s;                                                           \
	if (kstrtoul(buf, 16, &val))                                     \
		return -EINVAL;                                          \
	spin_lock(&drvdata->spinlock);                                   \
	s = instance->state_idx;                                         \
	WRITE_ONCE(config->_member[s], (u64)val);                        \
	spin_unlock(&drvdata->spinlock);                                 \
	return size;                                                     \
}                                                                        \
static DEVICE_ATTR_RW(_name)

#define DEFINE_UETM_REG_CONFIG_ATTR_STATE_LANE_U64_RW(_name, _member)    \
static ssize_t _name##_show(struct device *dev,                          \
			    struct device_attribute *attr, char *buf)    \
{                                                                        \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	int s = instance->state_idx;                                     \
	int lane = LANE_IDX(instance->lane_idx);                         \
	u64 v = READ_ONCE(config->_member[s][lane]);                     \
	return sysfs_emit(buf, "%#llx\n", (unsigned long long)v);        \
}                                                                        \
\
static ssize_t _name##_store(struct device *dev,                         \
			     struct device_attribute *attr,              \
			     const char *buf, size_t size)               \
{                                                                        \
	struct uetm_drvdata *drvdata = to_uetm_drvdata(dev);             \
	struct uetm_instance *instance = to_uetm_instance(dev);          \
	struct uetm_reg_config *config = &instance->config;              \
	unsigned long val;                                               \
	int s, lane;                                                     \
	if (kstrtoul(buf, 16, &val))                                     \
		return -EINVAL;                                          \
	spin_lock(&drvdata->spinlock);                                   \
	s = instance->state_idx;                                         \
	lane = LANE_IDX(instance->lane_idx);                             \
	WRITE_ONCE(config->_member[s][lane], (u64)val);                  \
	spin_unlock(&drvdata->spinlock);                                 \
	return size;                                                     \
}                                                                        \
static DEVICE_ATTR_RW(_name)


DEFINE_UETM_REG_CONFIG_ATTR_LANE_U64_RW(diff_dmask_cfg, diff_dmask_cfg);


DEFINE_UETM_REG_CONFIG_ATTR_STATE_LANE_U64_RW(cntr_cfg,   cntr_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_STATE_LANE_U64_RW(tmatch_cfg, tmatch_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_STATE_LANE_U64_RW(dmatch_cfg, dmatch_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_STATE_LANE_U64_RW(tmask_cfg,  tmask_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_STATE_LANE_U64_RW(dmask_cfg,  dmask_cfg);

DEFINE_UETM_REG_CONFIG_ATTR_STATE_U64_RW(st_cfg, st_cfg);

DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(uetm_cfg,     uetm_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(atb_cfg,      atb_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(ocla_cfg,     ocla_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(ocla_cfg1,    ocla_cfg1);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(ocla_cfg2,    ocla_cfg2);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(reu_cfg,      reu_hwtrace_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(lsu_cfg,      lsu_hwtrace_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(mmu_cfg,      mmu_hwtrace_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(custom_trace, custom_trace_cfg);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(dtest_ctrl, gbl_dtest_ctrl);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(dtest1_ctrl, gbl_dtest1_ctrl);
DEFINE_UETM_REG_CONFIG_ATTR_U64_RW(qmx_dtest_ctrl, gbl_qmx_dtest_ctrl);

static ssize_t reset_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t size)
{
	struct uetm_drvdata *drvdata = dev_get_drvdata(dev->parent);
	struct uetm_instance *instance = dev_get_drvdata(dev);

	spin_lock(&drvdata->spinlock);
	memset(&instance->config, 0, sizeof(struct uetm_reg_config));
	instance->lane_idx = 0;
	instance->state_idx = 0;
	spin_unlock(&drvdata->spinlock);

	return size;
};
static DEVICE_ATTR_WO(reset);

static ssize_t lane_show(struct device *dev,
			 struct device_attribute *attr, char *buf)
{
	struct uetm_instance *instance = to_uetm_instance(dev);

	return sysfs_emit(buf, "%#hhx\n", instance->lane_idx);
}

static ssize_t lane_store(struct device *dev,
			  struct device_attribute *attr,
			  const char *buf, size_t size)
{
	struct uetm_drvdata *drvdata = to_uetm_drvdata(dev);
	struct uetm_instance *instance = to_uetm_instance(dev);
	unsigned long val;

	if (kstrtoul(buf, 16, &val))
		return -EINVAL;
	if (val > instance->lane)
		return -EINVAL;

	spin_lock(&drvdata->spinlock);
	instance->lane_idx = (u8)val;
	spin_unlock(&drvdata->spinlock);
	return size;
}
static DEVICE_ATTR_RW(lane);

static ssize_t state_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	struct uetm_instance *instance = to_uetm_instance(dev);

	return sysfs_emit(buf, "%#hhx\n", instance->state_idx);
}

static ssize_t state_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t size)
{
	struct uetm_drvdata *drvdata = to_uetm_drvdata(dev);
	struct uetm_instance *instance = to_uetm_instance(dev);
	unsigned long val;

	if (kstrtoul(buf, 16, &val))
		return -EINVAL;
	if (val >= UETM_MAX_STATE)
		return -EINVAL;

	spin_lock(&drvdata->spinlock);
	instance->state_idx = (u8)val;
	spin_unlock(&drvdata->spinlock);
	return size;
}
static DEVICE_ATTR_RW(state);

static ssize_t traceid_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	unsigned long val;
	struct uetm_instance *instance = to_uetm_instance(dev);

	val = instance->traceid;
	return sysfs_emit(buf, "%#llx\n", (unsigned long long)val);
}
static DEVICE_ATTR_RO(traceid);

static struct attribute *uetm_attrs[] = {
	&dev_attr_reset.attr,
	&dev_attr_diff_dmask_cfg.attr,
	&dev_attr_ocla_cfg1.attr,
	&dev_attr_ocla_cfg2.attr,
	&dev_attr_cntr_cfg.attr,
	&dev_attr_st_cfg.attr,
	&dev_attr_tmatch_cfg.attr,
	&dev_attr_dmatch_cfg.attr,
	&dev_attr_tmask_cfg.attr,
	&dev_attr_dmask_cfg.attr,
	&dev_attr_uetm_cfg.attr,
	&dev_attr_atb_cfg.attr,
	&dev_attr_ocla_cfg.attr,
	&dev_attr_reu_cfg.attr,
	&dev_attr_lsu_cfg.attr,
	&dev_attr_mmu_cfg.attr,
	&dev_attr_custom_trace.attr,
	&dev_attr_dtest_ctrl.attr,
	&dev_attr_dtest1_ctrl.attr,
	&dev_attr_qmx_dtest_ctrl.attr,
	&dev_attr_lane.attr,
	&dev_attr_state.attr,
	&dev_attr_traceid.attr,
	NULL,
};

static const struct attribute_group uetm_group = {
	.attrs = uetm_attrs,
};

const struct attribute_group *uetm_groups[] = {
	&uetm_group,
	NULL,
};

static void uetm_store_config(struct uetm_drvdata *drvdata, struct uetm_instance *instance)
{
	int i, j;
	u64 *base = drvdata->base;
	int cfg_num;
	struct uetm_reg_config *config = &instance->config;
	struct uetm_param *uetm_param = &instance->uetm_param;

	memset_io(base, 0, drvdata->size);

	if (uetm_param->type == UNCORE_UETM) {
		cfg_num = UETM_UNCORE_CFG_NUM;
		*base++ = config->ocla_cfg1;
	} else if (uetm_param->type == CORE_UETM) {
		cfg_num = UETM_CORE_CFG_NUM;
		*base++ = config->ocla_cfg;
	} else {
		cfg_num = UETM_QMX_CFG_NUM;
		*base++ = config->ocla_cfg;
	}

	*base++ = config->atb_cfg;
	*base++ = config->uetm_cfg;

	for (i = 0; i < UETM_MAX_STATE; i++)
		for (j = 0; j < cfg_num; j++)
			*base++ = config->dmask_cfg[i][j];

	for (i = 0; i < UETM_MAX_STATE; i++)
		for (j = 0; j < cfg_num; j++)
			*base++ = config->tmask_cfg[i][j];

	for (i = 0; i < UETM_MAX_STATE; i++)
		for (j = 0; j < cfg_num; j++)
			*base++ = config->dmatch_cfg[i][j];

	for (i = 0; i < UETM_MAX_STATE; i++)
		for (j = 0; j < cfg_num; j++)
			*base++ = config->tmatch_cfg[i][j];

	for (i = 0; i < UETM_MAX_STATE; i++)
		*base++ = config->st_cfg[i];

	for (i = 0; i < UETM_MAX_STATE; i++)
		for (j = 0; j < cfg_num; j++)
			*base++ = config->cntr_cfg[i][j];

	if (uetm_param->type == UNCORE_UETM) {
		*base++ = config->ocla_cfg2;
		*base++ = config->ocla_cfg;
	}

	for (j = 0; j < cfg_num; j++)
		*base++ = config->diff_dmask_cfg[j];

	switch (uetm_param->type) {
	case CORE_UETM:
		*base++ = config->reu_hwtrace_cfg;
		*base++ = config->lsu_hwtrace_cfg;
		*base++ = config->mmu_hwtrace_cfg;
		*base++ = config->custom_trace_cfg;
		break;
	case CORE_GROUP_QMX_UETM:
		*base++ = config->gbl_dtest_ctrl;
		*base++ = config->gbl_dtest1_ctrl;
		*base++ = config->gbl_qmx_dtest_ctrl;
		break;
	case LLC_UETM:
	case AON_UETM:
		*base++ = config->custom_trace_cfg;
		break;

	default:
		break;
	}

	/* Wait for config to settle */
	mb();
}

static int uetm_enable(struct coresight_device *csdev,
			struct perf_event *event, enum cs_mode mode)
{
	struct uetm_drvdata *drvdata = to_uetm_drvdata(&csdev->dev);
	struct uetm_instance *instance = to_uetm_instance(&csdev->dev);
	struct uetm_reg_config *config = &instance->config;
	int ret, trace_id;

	if (!coresight_take_mode(csdev, mode)) {
		dev_err(&csdev->dev,
		"uetm %d already enabled,Skipping enable\n",
		instance->uetm_id);
		return -EBUSY;
	}

	trace_id = coresight_trace_id_get_system_id();
	if (trace_id < 0) {
		coresight_set_mode(csdev, CS_MODE_DISABLED);
		return trace_id;
	}
	spin_lock(&drvdata->spinlock);
	instance->traceid = (u8)trace_id;
	config->atb_cfg &= ~UETM_ATB_CFG_ATID_MASK;
	config->atb_cfg |= instance->traceid;
	uetm_store_config(drvdata, instance);
	spin_unlock(&drvdata->spinlock);

	if (drvdata->qdcp_support) {
		ret = coresight_qmi_qdcp_set_atid(CORESIGHT_QDCP_TRACE_SOURCE_OCLA_V01,
			0, &instance->traceid, 1);

		if (ret)
			return ret;

		ret = coresight_qmi_trace_path_set(CORESIGHT_QDCP_TRACE_SOURCE_OCLA_V01,
					0, CORESIGHT_QDCP_STATE_ENABLED_V01);
		if (ret)
			return ret;
	} else
		coresight_csr_set_etr_atid(csdev, instance->traceid, true, NULL);

	ret = uetm_scmi_set_uetm_config(instance->uetm_id);

	if (ret)
		goto release_atid;

	ret = uetm_scmi_start_uetm_trace(instance->uetm_id);
	if (ret)
		goto release_atid;

	return 0;

release_atid:
	coresight_trace_id_put_system_id(instance->traceid);
	if (!drvdata->qdcp_support)
		coresight_csr_set_etr_atid(csdev, instance->traceid, false, NULL);
	coresight_set_mode(csdev, CS_MODE_DISABLED);
	return ret;
};

static void uetm_disable(struct coresight_device *csdev,
			 struct perf_event *event)
{
	struct uetm_instance *instance = to_uetm_instance(&csdev->dev);
	struct uetm_drvdata *drvdata = to_uetm_drvdata(&csdev->dev);

	if (coresight_get_mode(csdev) == CS_MODE_SYSFS) {
		uetm_scmi_stop_uetm_trace(instance->uetm_id);
		coresight_trace_id_put_system_id(instance->traceid);
		if (drvdata->qdcp_support) {
			coresight_qmi_qdcp_set_atid(CORESIGHT_QDCP_TRACE_SOURCE_OCLA_V01,
				0, &instance->traceid, 0);

			coresight_qmi_trace_path_set(CORESIGHT_QDCP_TRACE_SOURCE_OCLA_V01,
						0, CORESIGHT_QDCP_STATE_DISABLED_V01);
		} else
			coresight_csr_set_etr_atid(csdev, instance->traceid, false, NULL);
		coresight_set_mode(csdev, CS_MODE_DISABLED);

		instance->traceid = 0;
	}
};

static const struct coresight_ops_source uetm_source_ops = {
	.enable		= uetm_enable,
	.disable	= uetm_disable,
};

static const struct coresight_ops uetm_cs_ops = {
	.source_ops	= &uetm_source_ops,
};

static char *uetm_allocate_coresight_name(struct device *dev, struct uetm_instance *instance)
{
	struct uetm_param *uetm_param = &instance->uetm_param;
	const char *uetm_type;

	if (uetm_param->type >= ARRAY_SIZE(str_uetm_type) ||
	    !str_uetm_type[uetm_param->type]) {
		dev_err(dev, "unknown uetm type: %d\n", uetm_param->type);
		return NULL;
	}
	uetm_type = str_uetm_type[uetm_param->type];
	return devm_kasprintf(dev, GFP_KERNEL, "uetm_%s_%d_%d_%d", uetm_type,
			      uetm_param->cluster_id, uetm_param->core_id,
			      uetm_param->core_group_id);
}

static int uetm_add_coresight_dev(struct device *dev, struct uetm_drvdata *drvdata)
{
	uint32_t value;
	struct coresight_platform_data *pdata = NULL;
	struct uetm_instance *instance;
	struct coresight_desc desc = { 0 };
	struct uetm_param *uetm_param;
	int ret;

	instance = devm_kzalloc(dev, sizeof(struct uetm_instance), GFP_KERNEL);
	if (!instance)
		return -ENOMEM;

	uetm_param = &instance->uetm_param;

	drvdata->uetm_instances = devm_kzalloc(dev, sizeof(struct uetm_instance *), GFP_KERNEL);
	if (!drvdata->uetm_instances)
		return -ENOMEM;

	drvdata->uetm_instances[0] = instance;

	ret = of_property_read_u32(dev->of_node, "cluster",
		&value);
	if (ret)
		return ret;
	uetm_param->cluster_id = (uint8_t)value;

	if (of_property_read_bool(dev->of_node, "qcom,uncore_uetm"))
		uetm_param->type = UNCORE_UETM;
	else if (of_property_read_bool(dev->of_node, "qcom,qmx_uetm"))
		uetm_param->type = QMX_UETM;
	else
		uetm_param->type = CORE_UETM;

	if (uetm_param->type == CORE_UETM) {
		ret = of_property_read_u32(dev->of_node, "core",
		&value);
		if (ret)
			return ret;
		uetm_param->core_id = (uint8_t)value;
	}

	ret = uetm_scmi_get_uetm_platform_config(drvdata);
	if (ret < 0)
		return ret;

	ret = uetm_scmi_get_uetm_config(drvdata);
	if (ret)
		return ret;

	drvdata->base = devm_ioremap(dev, drvdata->base_address, drvdata->size);

	pdata = coresight_get_platform_data(dev);
	desc.name = coresight_alloc_device_name(&uetm_devs, dev);
	if (!desc.name)
		return -ENOMEM;

	desc.dev = dev;
	desc.pdata = pdata;
	desc.ops = &uetm_cs_ops;
	desc.groups = uetm_groups;
	desc.type = CORESIGHT_DEV_TYPE_SOURCE;
	desc.subtype.source_subtype = CORESIGHT_DEV_SUBTYPE_SOURCE_SOFTWARE;
	instance->csdev = coresight_register(&desc);
	ret = PTR_ERR_OR_ZERO(instance->csdev);
	if (ret)
		return ret;
	dev_set_drvdata(&instance->csdev->dev, instance);
	return 0;
}

static int uetm_add_coresight_dev_v2(struct device *dev, struct uetm_drvdata *drvdata)
{
	int ret, idx;
	struct coresight_platform_data *pdata = NULL;
	struct coresight_desc desc = { 0 };
	struct uetm_instance *instance;

	ret = uetm_scmi_get_uetm_platform_config_v2(drvdata);

	if (ret < 0)
		return ret;

	drvdata->uetm_instances = devm_kzalloc(dev, drvdata->uetm_cnt *
					       sizeof(struct uetm_instance *), GFP_KERNEL);
	if (!drvdata->uetm_instances)
		return -ENOMEM;

	for (idx = 0; idx < drvdata->uetm_cnt; idx++) {
		instance = devm_kzalloc(dev, sizeof(struct uetm_instance), GFP_KERNEL);
		if (!instance)
			return -ENOMEM;

		drvdata->uetm_instances[idx] = instance;

		ret = uetm_scmi_get_uetm_config_v2(idx, drvdata->uetm_instances[idx]);
		if (ret)
			continue;
	}

	drvdata->base = devm_ioremap(dev, drvdata->base_address, drvdata->size);
	if (!drvdata->base)
		return -ENOMEM;

	for (idx = 0; idx < drvdata->uetm_cnt; idx++) {
		int i;

		instance = drvdata->uetm_instances[idx];
		desc.name = uetm_allocate_coresight_name(dev, instance);
		if (!desc.name)
			continue;
		pdata = coresight_get_platform_data(dev);
		if (IS_ERR(pdata))
			continue;
		/*
		 * All UETM instances share the single ATB output port defined
		 * in DT. Only the first instance creates the sysfs topology
		 * link (in:0 on the funnel). Subsequent instances still need
		 * a connection record so the coresight path builder can reach
		 * the funnel, but must not create duplicate sysfs links.
		 * Setting src_port/dest_port to -1 tells coresight_make_links
		 * to skip sysfs link creation while keeping dest_dev valid.
		 */
		if (idx > 0) {
			for (i = 0; i < pdata->nr_outconns; i++) {
				pdata->out_conns[i]->src_port = -1;
				pdata->out_conns[i]->dest_port = -1;
			}
		}
		desc.dev = dev;
		desc.pdata = pdata;
		desc.ops = &uetm_cs_ops;
		desc.groups = uetm_groups;
		desc.type = CORESIGHT_DEV_TYPE_SOURCE;
		desc.subtype.source_subtype = CORESIGHT_DEV_SUBTYPE_SOURCE_SOFTWARE;
		instance->csdev = coresight_register(&desc);
		ret = PTR_ERR_OR_ZERO(instance->csdev);
		if (ret)
			continue;
		dev_set_drvdata(&instance->csdev->dev, instance);
	}

	return 0;
}

static int uetm_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *node = dev->of_node;
	struct uetm_drvdata *drvdata;

	drvdata = devm_kzalloc(dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	dev_set_drvdata(dev, drvdata);
	spin_lock_init(&drvdata->spinlock);

	uetm_scmi_get_uetm_version(drvdata);

	if (of_device_is_compatible(node, "qcom,coresight-uetm-qdcp"))
		drvdata->qdcp_support = true;

	if (drvdata->major_ver < 3)
		return uetm_add_coresight_dev(dev, drvdata);
	else
		return uetm_add_coresight_dev_v2(dev, drvdata);

}

static void uetm_remove(struct platform_device *pdev)
{
	struct uetm_drvdata *drvdata = platform_get_drvdata(pdev);
	int idx;

	for (idx = 0; idx < drvdata->uetm_cnt; idx++)
		coresight_unregister(drvdata->uetm_instances[idx]->csdev);
}

static const struct of_device_id uetm_match[] = {
	{.compatible = "qcom,coresight-uetm"},
	{.compatible = "qcom,coresight-uetm-qdcp"},
	{}
};

static struct platform_driver uetm_driver = {
	.probe          = uetm_probe,
	.remove         = uetm_remove,
	.driver         = {
	.name   = "coresight-uetm",
	.of_match_table = uetm_match,
	.suppress_bind_attrs = true,
	},
};

static int __init uetm_init(void)
{
	int ret;

	ret = uetm_scmi_init();

	if (ret)
		return ret;

	return platform_driver_register(&uetm_driver);
};

static void __exit uetm_exit(void)
{
	platform_driver_unregister(&uetm_driver);
};

module_init(uetm_init);
module_exit(uetm_exit)

MODULE_LICENSE("GPL");
