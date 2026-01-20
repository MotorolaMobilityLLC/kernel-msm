// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/coresight.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

#include "coresight-priv.h"
#include "coresight-trace-id.h"
#include "coresight-common.h"
#include "coresight-qmi.h"

struct dummy_drvdata {
	struct device			*dev;
	struct coresight_device		*csdev;
	u8				traceid;
	bool				static_atid;
	bool			qdcp_support;
	u32				inst_id;
	u32				trace_source_type;
};

DEFINE_CORESIGHT_DEVLIST(source_devs, "dummy_source");
DEFINE_CORESIGHT_DEVLIST(sink_devs, "dummy_sink");

/* qmi_assign_dummy_source_atid: assign atid to subsystem via qmi
 * device. if there is no qmi helper device connection, retunr 0
 * and exit.
 *
 * Returns : 0 on success
 */

static int qmi_assign_dummy_source_atid(struct dummy_drvdata *drvdata)
{
	struct coresight_atid_assign_req_msg_v01 atid_data;
	const char *trace_name;
	int ret;

	ret = of_property_read_string(drvdata->dev->of_node,
			"trace-name", &trace_name);
	if (ret)
		return ret;

	strscpy(atid_data.name, trace_name, CORESIGHT_QMI_TRACE_NAME_MAX_LEN);

	atid_data.atids[0] = drvdata->traceid;
	atid_data.num_atids = 1;

	return coresight_qmi_assign_atid(drvdata->inst_id, &atid_data);
}

static int dummy_source_enable(struct coresight_device *csdev,
			       struct perf_event *event, enum cs_mode mode)
{
	int ret;
	int trace_id;
	struct dummy_drvdata *drvdata =
		 dev_get_drvdata(csdev->dev.parent);

	if (!coresight_take_mode(csdev, mode)) {
		 /* Someone is already using the tracer */
		return -EBUSY;
	}
	if (!drvdata->static_atid) {
		trace_id = coresight_trace_id_get_system_id();
		if (trace_id < 0) {
			coresight_set_mode(csdev, CS_MODE_DISABLED);
			return trace_id;
		}

		drvdata->traceid = (u8)trace_id;
		ret = qmi_assign_dummy_source_atid(drvdata);
		if (ret) {
			coresight_trace_id_put_system_id(trace_id);
			coresight_set_mode(csdev, CS_MODE_DISABLED);
			dev_err(drvdata->dev, "Assign dummy source atid fail\n");
			return ret;
		}
	} else {
		ret = coresight_trace_id_reserve_id(drvdata->traceid);
		if (ret) {
			coresight_set_mode(csdev, CS_MODE_DISABLED);
			dev_err(drvdata->dev, "Reserve atid: %d fail\n", drvdata->traceid);
			return ret;
		}
	}

	if (drvdata->qdcp_support) {
		ret = coresight_qmi_qdcp_set_atid(drvdata->trace_source_type,
			drvdata->inst_id, &drvdata->traceid, 1);

		if (ret)
			return ret;

		ret = coresight_qmi_trace_path_set(drvdata->trace_source_type,
					drvdata->inst_id, CORESIGHT_QDCP_STATE_ENABLED_V01);
		if (ret)
			return ret;
	} else
		coresight_csr_set_etr_atid(csdev, drvdata->traceid, true, NULL);

	dev_dbg(csdev->dev.parent, "Dummy source enabled\n");

	return 0;
}

static void dummy_source_disable(struct coresight_device *csdev,
				 struct perf_event *event)
{
	struct dummy_drvdata *drvdata =
		 dev_get_drvdata(csdev->dev.parent);
	if (coresight_get_mode(csdev) == CS_MODE_SYSFS) {
		if (drvdata->qdcp_support)
			coresight_qmi_trace_path_set(drvdata->trace_source_type,
				drvdata->inst_id, CORESIGHT_QDCP_STATE_DISABLED_V01);
		else
			coresight_csr_set_etr_atid(csdev, drvdata->traceid, false, NULL);
		if (drvdata->static_atid)
			coresight_trace_id_free_reserved_id(drvdata->traceid);
		else
			coresight_trace_id_put_system_id(drvdata->traceid);
		coresight_set_mode(csdev, CS_MODE_DISABLED);
		dev_dbg(csdev->dev.parent, "Dummy source disabled\n");
	}
}

static int dummy_sink_enable(struct coresight_device *csdev, enum cs_mode mode,
				void *data)
{
	dev_dbg(csdev->dev.parent, "Dummy sink enabled\n");

	return 0;
}

static int dummy_sink_disable(struct coresight_device *csdev)
{
	dev_dbg(csdev->dev.parent, "Dummy sink disabled\n");

	return 0;
}

static const struct coresight_ops_source dummy_source_ops = {
	.enable	= dummy_source_enable,
	.disable = dummy_source_disable,
};

static const struct coresight_ops dummy_source_cs_ops = {
	.source_ops = &dummy_source_ops,
};

static const struct coresight_ops_sink dummy_sink_ops = {
	.enable	= dummy_sink_enable,
	.disable = dummy_sink_disable,
};

static const struct coresight_ops dummy_sink_cs_ops = {
	.sink_ops = &dummy_sink_ops,
};

static ssize_t traceid_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	unsigned long val;
	struct dummy_drvdata *drvdata = dev_get_drvdata(dev->parent);

	val = drvdata->traceid;
	return scnprintf(buf, PAGE_SIZE, "%#lx\n", val);
}
static DEVICE_ATTR_RO(traceid);

static struct attribute *dummy_source_attrs[] = {
	&dev_attr_traceid.attr,
	NULL,
};

static struct attribute_group dummy_source_attr_grp = {
	.attrs = dummy_source_attrs,
};

static const struct attribute_group *dummy_source_attr_grps[] = {
	&dummy_source_attr_grp,
	NULL,
};

static int dummy_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *node = dev->of_node;
	struct coresight_platform_data *pdata;
	struct dummy_drvdata *drvdata;
	struct coresight_desc desc = { 0 };
	int trace_id, ret;

	if (of_device_is_compatible(node, "arm,coresight-dummy-source")
		|| of_device_is_compatible(node, "arm,coresight-dummy-source-qdcp")) {

		desc.name = coresight_alloc_device_name(&source_devs, dev);
		if (!desc.name)
			return -ENOMEM;

		desc.type = CORESIGHT_DEV_TYPE_SOURCE;
		desc.subtype.source_subtype =
					CORESIGHT_DEV_SUBTYPE_SOURCE_OTHERS;
		desc.ops = &dummy_source_cs_ops;
		desc.groups = dummy_source_attr_grps;
	} else if (of_device_is_compatible(node, "arm,coresight-dummy-sink")) {
		desc.name = coresight_alloc_device_name(&sink_devs, dev);
		if (!desc.name)
			return -ENOMEM;

		desc.type = CORESIGHT_DEV_TYPE_SINK;
		desc.subtype.sink_subtype = CORESIGHT_DEV_SUBTYPE_SINK_DUMMY;
		desc.ops = &dummy_sink_cs_ops;
	} else {
		dev_err(dev, "Device type not set\n");
		return -EINVAL;
	}

	pdata = coresight_get_platform_data(dev);
	if (IS_ERR(pdata))
		return PTR_ERR(pdata);
	pdev->dev.platform_data = pdata;

	drvdata = devm_kzalloc(dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	drvdata->dev = &pdev->dev;
	platform_set_drvdata(pdev, drvdata);

	desc.pdata = pdev->dev.platform_data;
	desc.dev = &pdev->dev;
	drvdata->csdev = coresight_register(&desc);
	if (IS_ERR(drvdata->csdev))
		return PTR_ERR(drvdata->csdev);

	pm_runtime_enable(dev);

	if (of_device_is_compatible(node, "arm,coresight-dummy-source")
		|| of_device_is_compatible(node, "arm,coresight-dummy-source-qdcp")) {
		if (!of_property_read_u32(pdev->dev.of_node, "atid", &trace_id)) {
			drvdata->static_atid = true;
			drvdata->traceid = (u8)trace_id;
		}

		of_property_read_u32(node, "qcom,qmi-id", &drvdata->inst_id);

		if (of_device_is_compatible(node, "arm,coresight-dummy-source-qdcp"))
			drvdata->qdcp_support = true;

		if (drvdata->qdcp_support) {
			ret = of_property_read_u32(node, "qcom,source-type",
					&drvdata->trace_source_type);
			if (ret)
				return ret;
		}
	}

	dev_dbg(dev, "Dummy device initialized\n");

	return 0;
}

static void dummy_remove(struct platform_device *pdev)
{
	struct dummy_drvdata *drvdata = platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;

	pm_runtime_disable(dev);

	coresight_unregister(drvdata->csdev);
}

static const struct of_device_id dummy_match[] = {
	{.compatible = "arm,coresight-dummy-source"},
	{.compatible = "arm,coresight-dummy-source-qdcp"},
	{.compatible = "arm,coresight-dummy-sink"},
	{},
};

static struct platform_driver dummy_driver = {
	.probe	= dummy_probe,
	.remove = dummy_remove,
	.driver	= {
		.name   = "coresight-dummy",
		.of_match_table = dummy_match,
	},
};

module_platform_driver(dummy_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("CoreSight dummy driver");
