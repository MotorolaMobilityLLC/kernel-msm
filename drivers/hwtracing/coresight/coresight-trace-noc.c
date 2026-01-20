// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/amba/bus.h>
#include <linux/io.h>
#include <linux/coresight.h>
#include <linux/of.h>

#include "coresight-priv.h"
#include "coresight-common.h"
#include "coresight-trace-noc.h"
#include "coresight-trace-id.h"

static ssize_t flush_req_store(struct device *dev,
					    struct device_attribute *attr,
					    const char *buf,
					    size_t size)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long val;
	u32 reg;

	if (kstrtoul(buf, 16, &val))
		return -EINVAL;

	spin_lock(&drvdata->spinlock);
	if (!drvdata->enable) {
		spin_unlock(&drvdata->spinlock);
		return -EPERM;
	}

	if (val) {
		reg = readl_relaxed(drvdata->base + TRACE_NOC_CTRL);
		reg = reg | TRACE_NOC_CTRL_FLUSHREQ;
		writel_relaxed(reg, drvdata->base + TRACE_NOC_CTRL);
	}
	spin_unlock(&drvdata->spinlock);

	return size;
}
static DEVICE_ATTR_WO(flush_req);

static ssize_t flush_status_show(struct device *dev,
					     struct device_attribute *attr,
					     char *buf)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);
	u32 val;

	spin_lock(&drvdata->spinlock);
	if (!drvdata->enable) {
		spin_unlock(&drvdata->spinlock);
		return -EPERM;
	}

	val = readl_relaxed(drvdata->base + TRACE_NOC_CTRL);
	spin_unlock(&drvdata->spinlock);
	return scnprintf(buf, PAGE_SIZE, "%lx\n", BMVAL(val, 2, 2));
}
static DEVICE_ATTR_RO(flush_status);

static ssize_t flag_type_show(struct device *dev,
				       struct device_attribute *attr,
				       char *buf)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);

	return scnprintf(buf, PAGE_SIZE, "%x\n", drvdata->flagType);
}

static ssize_t flag_type_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf,
					size_t size)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long val;

	if (kstrtoul(buf, 16, &val))
		return -EINVAL;

	spin_lock(&drvdata->spinlock);
	if (val)
		drvdata->flagType = FLAG_TS;
	else
		drvdata->flagType = FLAG;
	spin_unlock(&drvdata->spinlock);

	return size;
}
static DEVICE_ATTR_RW(flag_type);

static ssize_t freq_type_show(struct device *dev,
				    struct device_attribute *attr,
				    char *buf)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);

	return scnprintf(buf, PAGE_SIZE, "%x\n", drvdata->freqType);
}

static ssize_t freq_type_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf,
				    size_t size)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long val;

	if (kstrtoul(buf, 16, &val))
		return -EINVAL;

	spin_lock(&drvdata->spinlock);
	if (val)
		drvdata->freqType = FREQ_TS;
	else
		drvdata->freqType = FREQ;
	spin_unlock(&drvdata->spinlock);

	return size;
}
static DEVICE_ATTR_RW(freq_type);

static ssize_t freq_req_val_show(struct device *dev,
					    struct device_attribute *attr,
					    char *buf)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);

	return scnprintf(buf, PAGE_SIZE, "%x\n", drvdata->freq_req_val);
}

static ssize_t freq_req_val_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf,
					size_t size)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long val;

	if (kstrtoul(buf, 0, &val))
		return -EINVAL;

	if (val) {
		spin_lock(&drvdata->spinlock);
		drvdata->freq_req_val = val;
		spin_unlock(&drvdata->spinlock);
	}

	return size;
}
static DEVICE_ATTR_RW(freq_req_val);

static ssize_t freq_ts_req_store(struct device *dev,
					  struct device_attribute *attr,
					const char *buf,
					size_t size)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long val;
	u32 reg;

	if (kstrtoul(buf, 16, &val))
		return -EINVAL;

	spin_lock(&drvdata->spinlock);
	if (!drvdata->enable) {
		spin_unlock(&drvdata->spinlock);
		return -EPERM;
	}

	if (val) {
		reg = readl_relaxed(drvdata->base + TRACE_NOC_CTRL);
		if (drvdata->version == TRACE_NOC_VERSION_V2)
			reg = reg | TRACE_NOC_CTRL_FREQTSREQ_V2;
		else
			reg = reg | TRACE_NOC_CTRL_FREQTSREQ;
		writel_relaxed(reg, drvdata->base + TRACE_NOC_CTRL);
	}
	spin_unlock(&drvdata->spinlock);

	return size;
}
static DEVICE_ATTR_WO(freq_ts_req);

static struct attribute *trace_noc_attrs[] = {
	&dev_attr_flush_req.attr,
	&dev_attr_flush_status.attr,
	&dev_attr_flag_type.attr,
	&dev_attr_freq_type.attr,
	&dev_attr_freq_req_val.attr,
	&dev_attr_freq_ts_req.attr,
	NULL,
};

static struct attribute_group trace_noc_attr_grp = {
	.attrs = trace_noc_attrs,
};

static const struct attribute_group *trace_noc_attr_grps[] = {
	&trace_noc_attr_grp,
	NULL,
};

static int trace_noc_alloc_trace_id(struct coresight_device *csdev)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(csdev->dev.parent);
	int trace_id;
	int i, nr_conns;

	nr_conns = csdev->pdata->nr_inconns;

	for (i = 0; i < nr_conns; i++) {
		if (atomic_read(&csdev->pdata->in_conns[i]->dest_refcnt) != 0)
			return 0;
	}

	trace_id = coresight_trace_id_get_system_id();
	if (trace_id < 0)
		return trace_id;

	drvdata->atid = trace_id;

	return 0;
}

static void trace_noc_release_trace_id(struct coresight_device *csdev)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(csdev->dev.parent);
	int i, nr_conns;

	nr_conns = csdev->pdata->nr_inconns;

	for (i = 0; i < nr_conns; i++)
		if (atomic_read(&csdev->pdata->in_conns[i]->dest_refcnt) != 0)
			return;

	coresight_trace_id_put_system_id(drvdata->atid);

	drvdata->atid = 0;
}

static void __trace_noc_enable_hw(struct trace_noc_drvdata *drvdata)
{
	u32 val;

	/* Set ATID */
	writel_relaxed(drvdata->atid, drvdata->base + TRACE_NOC_XLD);

	/* Config sync CR */
	writel_relaxed(0xffff, drvdata->base + TRACE_NOC_SYNCR);

	/* Set frequency value */
	if (drvdata->freq_req_val)
		writel_relaxed(drvdata->freq_req_val,
				drvdata->base + TRACE_NOC_FREQVAL);

	/* Set Ctrl register */
	val = readl_relaxed(drvdata->base + TRACE_NOC_CTRL);
	if (drvdata->version == TRACE_NOC_VERSION_V2) {
		if (drvdata->flagType == FLAG_TS)
			val = val | TRACE_NOC_CTRL_FLAGTYPE_V2;
		else
			val = val & ~TRACE_NOC_CTRL_FLAGTYPE_V2;
		if (drvdata->freqType == FREQ_TS)
			val = val | TRACE_NOC_CTRL_FREQTYPE_V2;
		else
			val = val & ~TRACE_NOC_CTRL_FREQTYPE_V2;
	} else {
		if (drvdata->flagType == FLAG_TS)
			val = val | TRACE_NOC_CTRL_FLAGTYPE;
		else
			val = val & ~TRACE_NOC_CTRL_FLAGTYPE;
		if (drvdata->freqType == FREQ_TS)
			val = val | TRACE_NOC_CTRL_FREQTYPE;
		else
			val = val & ~TRACE_NOC_CTRL_FREQTYPE;
	}

	val = val | TRACE_NOC_CTRL_PORTEN;
	writel_relaxed(val, drvdata->base + TRACE_NOC_CTRL);
}

static int trace_noc_enable(struct coresight_device *csdev, struct coresight_connection *inport,
							struct coresight_connection *outport)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(csdev->dev.parent);
	int ret;
	int i, nr_conns;

	spin_lock(&drvdata->spinlock);

	nr_conns = csdev->pdata->nr_inconns;
	for (i = 0; i < nr_conns; i++) {
		if (atomic_read(&csdev->pdata->in_conns[i]->dest_refcnt) != 0) {
			atomic_inc(&inport->dest_refcnt);
			spin_unlock(&drvdata->spinlock);
			return 0;
		}
	}
	ret = trace_noc_alloc_trace_id(csdev);
	if (ret < 0) {
		spin_unlock(&drvdata->spinlock);
		return ret;
	}

	if (drvdata->base)
		__trace_noc_enable_hw(drvdata);

	atomic_inc(&inport->dest_refcnt);
	drvdata->enable = true;
	spin_unlock(&drvdata->spinlock);

	dev_info(drvdata->dev, "Trace NOC is enabled\n");
	return 0;
}

static void trace_noc_disable(struct coresight_device *csdev, struct coresight_connection *inport,
							struct coresight_connection *outport)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(csdev->dev.parent);
	int i, nr_conns;

	spin_lock(&drvdata->spinlock);
	atomic_dec(&inport->dest_refcnt);

	nr_conns = csdev->pdata->nr_inconns;
	for (i = 0; i < nr_conns; i++) {
		if (atomic_read(&csdev->pdata->in_conns[i]->dest_refcnt) != 0) {
			spin_unlock(&drvdata->spinlock);
			return;
		}
	}

	if (drvdata->base)
		writel_relaxed(0x0, drvdata->base + TRACE_NOC_CTRL);
	drvdata->enable = false;
	trace_noc_release_trace_id(csdev);
	spin_unlock(&drvdata->spinlock);
	dev_info(drvdata->dev, "Trace NOC is disabled\n");
}

static const struct coresight_ops_link trace_noc_link_ops = {
	.enable		= trace_noc_enable,
	.disable	= trace_noc_disable,
};

static const struct coresight_ops trace_noc_cs_ops = {
	.link_ops	= &trace_noc_link_ops,
};

static int interconnect_trace_noc_enable(struct coresight_device *csdev,
		struct coresight_connection *inport, struct coresight_connection *outport)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(csdev->dev.parent);
	u32 val;
	int i, nr_conns;

	spin_lock(&drvdata->spinlock);
	nr_conns = csdev->pdata->nr_inconns;
	for (i = 0; i < nr_conns; i++) {
		if (atomic_read(&csdev->pdata->in_conns[i]->dest_refcnt) != 0) {
			atomic_inc(&inport->dest_refcnt);
			spin_unlock(&drvdata->spinlock);
			return 0;
		}
	}

	if (drvdata->base) {
		/* Set Ctrl register */
		val = readl_relaxed(drvdata->base + TRACE_NOC_CTRL);
		val = val | TRACE_NOC_CTRL_PORTEN;
		writel_relaxed(val, drvdata->base + TRACE_NOC_CTRL);
	}

	drvdata->enable = true;
	atomic_inc(&inport->dest_refcnt);
	spin_unlock(&drvdata->spinlock);

	dev_info(drvdata->dev, "Trace NOC is enabled\n");
	return 0;
}

static void interconnect_trace_noc_disable(struct coresight_device *csdev,
		struct coresight_connection *inport, struct coresight_connection *outport)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(csdev->dev.parent);
	int i, nr_conns;

	spin_lock(&drvdata->spinlock);
	atomic_dec(&inport->dest_refcnt);

	nr_conns = csdev->pdata->nr_inconns;
	for (i = 0; i < nr_conns; i++) {
		if (atomic_read(&csdev->pdata->in_conns[i]->dest_refcnt) != 0) {
			spin_unlock(&drvdata->spinlock);
			return;
		}
	}

	if (drvdata->base)
		writel_relaxed(0x0, drvdata->base + TRACE_NOC_CTRL);
	drvdata->enable = false;
	spin_unlock(&drvdata->spinlock);
	dev_info(drvdata->dev, "Trace NOC is disabled\n");
}

static const struct coresight_ops_link interconnect_trace_noc_link_ops = {
	.enable		= interconnect_trace_noc_enable,
	.disable	= interconnect_trace_noc_disable,
};

static const struct coresight_ops interconnect_trace_noc_cs_ops = {
	.link_ops	= &interconnect_trace_noc_link_ops,
};


static void trace_noc_init_default_data(struct trace_noc_drvdata *drvdata)
{
	drvdata->freqType = FREQ_TS;
	drvdata->freqTsReq = true;
}

static int __trace_noc_probe(struct device *dev, struct resource *res)
{
	struct coresight_platform_data *pdata;
	struct trace_noc_drvdata *drvdata;
	struct coresight_desc desc = { 0 };

	desc.name = coresight_alloc_device_name(&trace_noc_devs, dev);
	if (!desc.name)
		return -ENOMEM;
	pdata = coresight_get_platform_data(dev);
	if (IS_ERR(pdata))
		return PTR_ERR(pdata);
	dev->platform_data = pdata;

	drvdata = devm_kzalloc(dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	drvdata->dev = dev;
	dev_set_drvdata(dev, drvdata);

	if (res) {
		drvdata->base = devm_ioremap_resource(dev, res);
		if (!drvdata->base)
			return -ENOMEM;

		if (of_property_read_bool(dev->of_node, "qcom,trace-noc-v2"))
			drvdata->version = TRACE_NOC_VERSION_V2;

		if (of_property_read_bool(dev->of_node, "qcom,interconnect-trace-noc")) {
			drvdata->atid = 0;
			desc.ops = &interconnect_trace_noc_cs_ops;
		} else {
			trace_noc_init_default_data(drvdata);
			desc.ops = &trace_noc_cs_ops;
			desc.groups = trace_noc_attr_grps;
		}
	} else
		desc.ops = &trace_noc_cs_ops;

	desc.type = CORESIGHT_DEV_TYPE_LINK;
	desc.subtype.link_subtype = CORESIGHT_DEV_SUBTYPE_LINK_MERG;
	desc.pdata = pdata;
	desc.dev = dev;
	drvdata->csdev = coresight_register(&desc);
	if (IS_ERR(drvdata->csdev))
		return PTR_ERR(drvdata->csdev);

	spin_lock_init(&drvdata->spinlock);

	dev_dbg(drvdata->dev, "Trace Noc initialized\n");
	return 0;
}

static int trace_noc_probe(struct amba_device *adev,
				const struct amba_id *id)
{
	int ret;

	ret = __trace_noc_probe(&adev->dev, &adev->res);
	if (!ret)
		pm_runtime_put_sync(&adev->dev);

	return ret;
}

static int static_trace_noc_probe(struct platform_device *pdev)
{
	struct resource *res = platform_get_resource(pdev, IORESOURCE_MEM, 0);

	return __trace_noc_probe(&pdev->dev, res);
}

static void __trace_noc_remove(struct device *dev)
{
	struct trace_noc_drvdata *drvdata = dev_get_drvdata(dev);

	coresight_unregister(drvdata->csdev);
}

static void trace_noc_remove(struct amba_device *adev)
{
	__trace_noc_remove(&adev->dev);
}

static void static_trace_noc_remove(struct platform_device *pdev)
{
	__trace_noc_remove(&pdev->dev);
}

static const struct of_device_id trace_noc_match[] = {
	{.compatible = "qcom,coresight-static-trace-noc"},
	{}
};

MODULE_DEVICE_TABLE(of, trace_noc_match);

static struct platform_driver static_trace_noc_driver = {
	.probe		= static_trace_noc_probe,
	.remove		= static_trace_noc_remove,
	.driver		= {
		.name   = "coresight-trace-noc",
		.of_match_table = trace_noc_match,
		.suppress_bind_attrs = true,
	},
};

static struct amba_id trace_noc_ids[] = {
	{
		.id     = 0x000f0c00,
		.mask   = 0x000fff00,
	},
	{},
};
MODULE_DEVICE_TABLE(amba, trace_noc_ids);

static struct amba_driver trace_noc_driver = {
	.drv = {
		.name   = "coresight-trace-noc",
		.owner	= THIS_MODULE,
		.suppress_bind_attrs = true,
	},
	.probe          = trace_noc_probe,
	.remove		= trace_noc_remove,
	.id_table	= trace_noc_ids,
};

static int __init trace_noc_init(void)
{
	int ret;

	ret = platform_driver_register(&static_trace_noc_driver);
	if (ret)
		return ret;

	ret = amba_driver_register(&trace_noc_driver);
	if (ret)
		return ret;

	return 0;
}

static void __exit trace_noc_exit(void)
{
	platform_driver_unregister(&static_trace_noc_driver);
	amba_driver_unregister(&trace_noc_driver);
}

module_init(trace_noc_init);
module_exit(trace_noc_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Trace NOC driver");
