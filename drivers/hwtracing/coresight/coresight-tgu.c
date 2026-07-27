// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/amba/bus.h>
#include <linux/topology.h>
#include <linux/of.h>
#include <linux/coresight.h>

#include "coresight-priv.h"
#include "coresight-qmi.h"

#define tgu_writel(drvdata, val, off)	__raw_writel((val), drvdata->base + off)
#define tgu_readl(drvdata, off)		__raw_readl(drvdata->base + off)

#define TGU_LOCK(drvdata)						\
do {									\
	mb(); /* ensure configuration take effect before we lock it */	\
	tgu_writel(drvdata, 0x0, CORESIGHT_LAR);			\
} while (0)
#define TGU_UNLOCK(drvdata)						\
do {									\
	tgu_writel(drvdata, CORESIGHT_UNLOCK, CORESIGHT_LAR);		\
	mb(); /* ensure unlock take effect before we configure */	\
} while (0)

#define TGU_CONTROL			0x0000
#define TIMER0_STATUS			0x0004
#define COUNTER0_STATUS			0x000C
#define TGU_STATUS			0x0014
#define TIMER0_COMPARE_STEP(n)		(0x0040 + 0x1D8 * n)
#define COUNTER0_COMPARE_STEP(n)	(0x0048 + 0x1D8 * n)
#define GROUP_REG_STEP(grp, reg, step)	(0x0074 + 0x60 * grp + 0x4 * reg + \
								 0x1D8 * step)
#define CONDITION_DECODE_STEP(m, n)	(0x0050 + 0x4 * m + 0x1D8 * n)
#define CONDITION_SELECT_STEP(m, n)	(0x0060 + 0x4 * m + 0x1D8 * n)
#define GROUP0				0x0074
#define GROUP1				0x00D4
#define GROUP2				0x0134
#define GROUP3				0x0194
#define TGU_LAR				0x0FB0

#define MAX_GROUP_SETS			288
#define MAX_GROUPS			4
#define MAX_CONDITION_SETS		64
#define MAX_TIMER_COUNTER_SETS		8

#define to_tgu_drvdata(c)		container_of(c, struct tgu_drvdata, tgu)

struct Trigger_group_data {
	unsigned long grpaddr;
	unsigned long value;
};

struct Trigger_condition_data {
	unsigned long condaddr;
	unsigned long value;
};

struct Trigger_select_data {
	unsigned long selectaddr;
	unsigned long value;
};

struct Trigger_timer_data {
	unsigned long timeraddr;
	unsigned long value;
};

struct Trigger_counter_data {
	unsigned long counteraddr;
	unsigned long value;
};
struct tgu_drvdata {
	void __iomem			*base;
	struct device			*dev;
	struct coresight_device		*csdev;
	struct clk			*pclk;
	struct mutex		mutex;
	int				max_steps;
	int				max_conditions;
	int				max_regs;
	int				max_timer_counter;
	struct Trigger_group_data	*grp_data;
	struct Trigger_condition_data	*condition_data;
	struct Trigger_select_data	*select_data;
	struct Trigger_timer_data	*timer_data;
	struct Trigger_counter_data	*counter_data;
	int				grp_refcnt;
	int				cond_refcnt;
	int				select_refcnt;
	int				timer_refcnt;
	int				counter_refcnt;
	bool				enable;
	u64				tgu_id;
};

DEFINE_CORESIGHT_DEVLIST(tgu_devs, "tgu");

static int tgu_enable(struct tgu_drvdata *drvdata)
{
	int ret, i, j;

	/* Enable clock */
	ret = pm_runtime_resume_and_get(drvdata->dev);
	if (ret < 0)
		return ret;

	mutex_lock(&drvdata->mutex);

	if (drvdata->tgu_id) {
		ret = coresight_qmi_tgu_set_state(drvdata->tgu_id,
				CORESIGHT_QDCP_STATE_ENABLED_V01);
		if (ret) {
			mutex_unlock(&drvdata->mutex);
			return ret;
		}
	} else {

		/* Unlock the TGU LAR */
		TGU_UNLOCK(drvdata);

		/* Disable TGU to program the triggers */
		tgu_writel(drvdata, 0, TGU_CONTROL);

		/* program the TGU Group data for the desired use case*/

		for (i = 0; i < drvdata->grp_refcnt; i++)
			tgu_writel(drvdata, drvdata->grp_data[i].value,
						drvdata->grp_data[i].grpaddr);

		/* program the unused Condition Decode registers NOT bits to 1*/
		for (i = 0; i <= drvdata->max_conditions; i++) {
			for (j = 0; j <= drvdata->max_steps; j++)
				tgu_writel(drvdata, 0x1000000,
						CONDITION_DECODE_STEP(i, j));
		}
		/* program the TGU Condition Decode for the desired use case*/
		for (i = 0; i < drvdata->cond_refcnt; i++)
			tgu_writel(drvdata, drvdata->condition_data[i].value,
					drvdata->condition_data[i].condaddr);

		/* program the TGU Condition Select for the desired use case*/
		for (i = 0; i < drvdata->select_refcnt; i++)
			tgu_writel(drvdata, drvdata->select_data[i].value,
					drvdata->select_data[i].selectaddr);

		/*  Timer and Counter Check */
		for (i = 0; i < drvdata->timer_refcnt; i++)
			tgu_writel(drvdata, drvdata->timer_data[i].value,
					drvdata->timer_data[i].timeraddr);

		for (i = 0; i < drvdata->counter_refcnt; i++)
			tgu_writel(drvdata, drvdata->counter_data[i].value,
					drvdata->counter_data[i].counteraddr);

		/* Enable TGU to program the triggers */
		tgu_writel(drvdata, 1, TGU_CONTROL);

		drvdata->enable = true;
		dev_dbg(drvdata->dev, "Coresight-TGU enabled\n");

		TGU_LOCK(drvdata);
	}

	mutex_unlock(&drvdata->mutex);
	pm_runtime_put_sync(drvdata->dev);

	return ret;
}

static void tgu_disable(struct tgu_drvdata *drvdata)
{
	int ret;

	/* Enable clock */
	ret = pm_runtime_resume_and_get(drvdata->dev);
	if (ret < 0)
		return;

	mutex_lock(&drvdata->mutex);

	if (drvdata->tgu_id)
		coresight_qmi_tgu_set_state(drvdata->tgu_id, CORESIGHT_QDCP_STATE_DISABLED_V01);
	else {
		/* Unlock the TGU LAR */
		TGU_UNLOCK(drvdata);

		/* Disable TGU to program the triggers */
		tgu_writel(drvdata, 0, TGU_CONTROL);
		drvdata->enable = false;

		TGU_LOCK(drvdata);

		dev_dbg(drvdata->dev, "Coresight-TGU disabled\n");
	}

	mutex_unlock(&drvdata->mutex);
	pm_runtime_put_sync(drvdata->dev);
}

static ssize_t enable_tgu_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	unsigned long value;
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	int ret = 0;

	if (kstrtoul(buf, 16, &value))
		return -EINVAL;

	if (value) {
		ret = tgu_enable(drvdata);
		if (ret)
			return ret;
	} else
		tgu_disable(drvdata);

	return size;
}
static DEVICE_ATTR_WO(enable_tgu);

static ssize_t reset_tgu_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t size)
{
	unsigned long value;
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	int ret;

	if (kstrtoul(buf, 16, &value))
		return -EINVAL;

	if (!drvdata->enable) {
		/* Enable clock */
		ret = pm_runtime_resume_and_get(drvdata->dev);
		if (ret < 0)
			return ret;
	}

	mutex_lock(&drvdata->mutex);

	if (value) {
		/* Disable TGU to program the triggers */
		if (drvdata->tgu_id)
			coresight_qmi_tgu_set_state(drvdata->tgu_id,
						CORESIGHT_QDCP_STATE_DISABLED_V01);
		else {
			/* Unlock the TGU LAR */
			TGU_UNLOCK(drvdata);
			tgu_writel(drvdata, 0, TGU_CONTROL);
			TGU_LOCK(drvdata);
		}

		/* Reset the Reference counters*/
		drvdata->grp_refcnt = 0;
		drvdata->cond_refcnt = 0;
		drvdata->select_refcnt = 0;
		drvdata->timer_refcnt = 0;
		drvdata->counter_refcnt = 0;

		dev_dbg(dev, "Coresight-TGU disabled\n");
	} else
		dev_dbg(dev, "Invalid input to reset the TGU\n");

	mutex_unlock(&drvdata->mutex);
	pm_runtime_put_sync(drvdata->dev);
	return size;
}
static DEVICE_ATTR_WO(reset_tgu);

static ssize_t set_group_store(struct device *dev, struct device_attribute
					*attr, const char *buf, size_t size)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	int grp, reg, step, ret;
	unsigned long value;

	if (drvdata->grp_refcnt >= MAX_GROUP_SETS) {
		dev_err(drvdata->dev, " Too many groups are being configured\n");
		return -EINVAL;
	}

	if (sscanf(buf, "%d %d %d %lx", &grp, &reg, &step, &value) != 4)
		return -EINVAL;

	mutex_lock(&drvdata->mutex);
	if ((grp <= MAX_GROUPS) && (reg <= drvdata->max_regs)) {
		drvdata->grp_data[drvdata->grp_refcnt].grpaddr =
						GROUP_REG_STEP(grp, reg, step);
		drvdata->grp_data[drvdata->grp_refcnt].value = value;
		drvdata->grp_refcnt++;

		if (drvdata->tgu_id) {
			/* Enable clock */
			ret = pm_runtime_resume_and_get(drvdata->dev);
			if (ret < 0) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}

			ret = coresight_qmi_tgu_set_group(drvdata->tgu_id, grp, reg, step, value);
			if (ret) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}
			pm_runtime_put_sync(drvdata->dev);
		}

	} else
		dev_err(drvdata->dev, "Invalid group data\n");

	mutex_unlock(&drvdata->mutex);

	return size;
}
static DEVICE_ATTR_WO(set_group);

static ssize_t set_condition_store(struct device *dev, struct device_attribute
					*attr, const char *buf, size_t size)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long value;
	int cond, step, ret;

	if (drvdata->cond_refcnt >= MAX_CONDITION_SETS) {
		dev_err(drvdata->dev, " Too many groups are being configured\n");
		return -EINVAL;
	}

	if (sscanf(buf, "%d %d %lx", &cond, &step, &value) != 3)
		return -EINVAL;

	mutex_lock(&drvdata->mutex);
	if ((cond <= drvdata->max_conditions) && (step <=
						drvdata->max_steps)) {
		drvdata->condition_data[drvdata->cond_refcnt].condaddr =
					CONDITION_DECODE_STEP(cond, step);
		drvdata->condition_data[drvdata->cond_refcnt].value = value;
		drvdata->cond_refcnt++;
		if (drvdata->tgu_id) {
			/* Enable clock */
			ret = pm_runtime_resume_and_get(drvdata->dev);
			if (ret < 0) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}

			ret = coresight_qmi_tgu_set_condition_decode(drvdata->tgu_id,
				cond, step, value);
			if (ret) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}
			pm_runtime_put_sync(drvdata->dev);
		}
	} else
		dev_err(drvdata->dev, "Invalid condition decode data\n");

	mutex_unlock(&drvdata->mutex);

	return size;
}
static DEVICE_ATTR_WO(set_condition);

static ssize_t set_select_store(struct device *dev, struct device_attribute
					*attr, const char *buf, size_t size)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long value;
	int select, step, ret;

	if (drvdata->select_refcnt >= MAX_CONDITION_SETS) {
		dev_err(drvdata->dev, " Too many groups are being configured\n");
		return -EINVAL;
	}

	if (sscanf(buf, "%d %d %lx", &select, &step, &value) != 3)
		return -EINVAL;

	mutex_lock(&drvdata->mutex);

	if ((select <= drvdata->max_conditions) && (step <=
					drvdata->max_steps)) {
		drvdata->select_data[drvdata->select_refcnt].selectaddr =
					CONDITION_SELECT_STEP(select, step);
		drvdata->select_data[drvdata->select_refcnt].value = value;
		drvdata->select_refcnt++;
		if (drvdata->tgu_id) {
			/* Enable clock */
			ret = pm_runtime_resume_and_get(drvdata->dev);
			if (ret < 0) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}

			ret = coresight_qmi_tgu_set_condition_select(drvdata->tgu_id,
						select, step, value);
			if (ret) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}
			pm_runtime_put_sync(drvdata->dev);
		}
	} else
		dev_err(drvdata->dev, "Invalid select decode data\n");

	mutex_unlock(&drvdata->mutex);

	return size;
}
static DEVICE_ATTR_WO(set_select);

static ssize_t set_timer_store(struct device *dev, struct device_attribute
					*attr, const char *buf, size_t size)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long value;
	int step, ret;

	if (drvdata->timer_refcnt >= MAX_TIMER_COUNTER_SETS) {
		dev_err(drvdata->dev, " Too many groups are being configured\n");
		return -EINVAL;
	}

	if (sscanf(buf, "%d %lx", &step, &value) != 2)
		return -EINVAL;

	mutex_lock(&drvdata->mutex);
	if (step <= drvdata->max_steps) {
		drvdata->timer_data[drvdata->timer_refcnt].timeraddr =
						TIMER0_COMPARE_STEP(step);
		drvdata->timer_data[drvdata->timer_refcnt].value = value;
		drvdata->timer_refcnt++;
		if (drvdata->tgu_id) {
			/* Enable clock */
			ret = pm_runtime_resume_and_get(drvdata->dev);
			if (ret < 0) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}

			ret = coresight_qmi_tgu_set_timer(drvdata->tgu_id, step, value);
			if (ret) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}
			pm_runtime_put_sync(drvdata->dev);
		}
	} else
		dev_err(drvdata->dev, "Invalid TGU timer data\n");

	mutex_unlock(&drvdata->mutex);

	return size;
}
static DEVICE_ATTR_WO(set_timer);

static ssize_t set_counter_store(struct device *dev, struct device_attribute
					*attr, const char *buf, size_t size)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev->parent);
	unsigned long value;
	int step, ret;

	if (drvdata->counter_refcnt >= MAX_TIMER_COUNTER_SETS) {
		dev_err(drvdata->dev, " Too many groups are being configured\n");
		return -EINVAL;
	}

	if (sscanf(buf, "%d %lx", &step, &value) != 2)
		return -EINVAL;

	mutex_lock(&drvdata->mutex);
	if (step <= drvdata->max_steps) {
		drvdata->counter_data[drvdata->counter_refcnt].counteraddr =
						COUNTER0_COMPARE_STEP(step);
		drvdata->counter_data[drvdata->counter_refcnt].value = value;
		drvdata->counter_refcnt++;
		if (drvdata->tgu_id) {
			ret = pm_runtime_resume_and_get(drvdata->dev);
			if (ret < 0) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}

			ret = coresight_qmi_tgu_set_counter(drvdata->tgu_id, step, value);
			if (ret) {
				mutex_unlock(&drvdata->mutex);
				return ret;
			}
			pm_runtime_put_sync(drvdata->dev);
		}
	} else
		dev_err(drvdata->dev, "Invalid TGU counter data\n");

	mutex_unlock(&drvdata->mutex);

	return size;
}
static DEVICE_ATTR_WO(set_counter);

static struct attribute *tgu_attrs[] = {
	&dev_attr_enable_tgu.attr,
	&dev_attr_reset_tgu.attr,
	&dev_attr_set_group.attr,
	&dev_attr_set_condition.attr,
	&dev_attr_set_select.attr,
	&dev_attr_set_timer.attr,
	&dev_attr_set_counter.attr,
	NULL,
};

static struct attribute_group tgu_attr_grp = {
	.attrs = tgu_attrs,
};

static const struct attribute_group *tgu_attr_grps[] = {
	&tgu_attr_grp,
	NULL,
};

static int __tgu_probe(struct device *dev, struct resource *res, bool get_pclk)
{
	int ret = 0;
	struct coresight_platform_data *pdata;
	struct tgu_drvdata *drvdata;
	struct coresight_desc desc = { 0 };

	desc.name = coresight_alloc_device_name(&tgu_devs, dev);
	if (!desc.name)
		return -ENOMEM;
	pdata = coresight_get_platform_data(dev);
	if (IS_ERR(pdata))
		return PTR_ERR(pdata);
	dev->platform_data = pdata;

	drvdata = devm_kzalloc(dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	fwnode_property_read_u64(dev->fwnode, "qcom,tgu-id", &drvdata->tgu_id);
	if (drvdata->tgu_id) {
		if (!is_qdcp_service_connected())
			return -EPROBE_DEFER;
	}
	/*
	 * For amba devices the AMBA bus core already gets and enables the
	 * "apb_pclk" clock before invoking the probe callback, so doing it
	 * again here is redundant. Only the platform probe path needs to
	 * explicitly get/enable the APB pclk.
	 */
	if (get_pclk) {
		drvdata->pclk = coresight_get_enable_apb_pclk(dev);
		if (IS_ERR(drvdata->pclk))
			return -ENODEV;
	}

	drvdata->dev = dev;

	dev_set_drvdata(dev, drvdata);

	if (!drvdata->tgu_id) {
		drvdata->base = devm_ioremap_resource(dev, res);
		if (!drvdata->base)
			return -ENOMEM;
	}

	mutex_init(&drvdata->mutex);

	ret = of_property_read_u32(dev->of_node, "tgu-steps",
						&drvdata->max_steps);
	if (ret)
		return -EINVAL;

	ret = of_property_read_u32(dev->of_node, "tgu-conditions",
						&drvdata->max_conditions);
	if (ret)
		return -EINVAL;

	ret = of_property_read_u32(dev->of_node, "tgu-regs",
							&drvdata->max_regs);
	if (ret)
		return -EINVAL;

	/* Alloc memory for Grps, Conditions and Steps */
	drvdata->grp_data = devm_kzalloc(dev, MAX_GROUP_SETS *
				       sizeof(*drvdata->grp_data),
				       GFP_KERNEL);
	if (!drvdata->grp_data)
		return -ENOMEM;

	drvdata->condition_data = devm_kzalloc(dev, MAX_CONDITION_SETS *
				       sizeof(*drvdata->condition_data),
				       GFP_KERNEL);

	if (!drvdata->condition_data)
		return -ENOMEM;

	drvdata->select_data = devm_kzalloc(dev, MAX_CONDITION_SETS *
				       sizeof(*drvdata->select_data),
				       GFP_KERNEL);
	if (!drvdata->select_data)
		return -ENOMEM;

	drvdata->timer_data = devm_kzalloc(dev, MAX_TIMER_COUNTER_SETS *
				       sizeof(*drvdata->timer_data),
				       GFP_KERNEL);
	if (!drvdata->timer_data)
		return -ENOMEM;

	drvdata->counter_data = devm_kzalloc(dev, MAX_TIMER_COUNTER_SETS *
				       sizeof(*drvdata->counter_data),
				       GFP_KERNEL);
	if (!drvdata->counter_data)
		return -ENOMEM;

	drvdata->enable = false;

	desc.type = CORESIGHT_DEV_TYPE_HELPER;
	desc.pdata = dev->platform_data;
	desc.dev = dev;
	desc.groups = tgu_attr_grps;
	drvdata->csdev = coresight_register(&desc);
	if (IS_ERR(drvdata->csdev)) {
		ret = PTR_ERR(drvdata->csdev);
		return ret;
	}

	return 0;

}

static int tgu_probe(struct amba_device *adev, const struct amba_id *id)
{
	int ret = 0;
	struct device *dev = &adev->dev;

	/*
	 * The AMBA bus core already gets and enables the "apb_pclk" clock
	 * before calling this probe, so there is no need to call
	 * coresight_get_enable_apb_pclk() again here.
	 */
	ret = __tgu_probe(dev, &adev->res, false);
	pm_runtime_put_sync(&adev->dev);
	return ret;
}

static int tgu_platform_probe(struct platform_device *pdev)
{
	int ret = 0;

	pm_runtime_get_noresume(&pdev->dev);
	pm_runtime_set_active(&pdev->dev);
	pm_runtime_enable(&pdev->dev);
	ret = __tgu_probe(&pdev->dev, NULL, true);
	pm_runtime_put(&pdev->dev);
	if (ret)
		pm_runtime_disable(&pdev->dev);

	return ret;
}

static void __tgu_remove(struct device *dev)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev);

	coresight_unregister(drvdata->csdev);
}

static void tgu_remove(struct amba_device *adev)
{
	__tgu_remove(&adev->dev);
}

static void tgu_platform_remove(struct platform_device *pdev)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(&pdev->dev);

	if (WARN_ON(!drvdata))
		return;

	__tgu_remove(&pdev->dev);
	pm_runtime_disable(&pdev->dev);
	if (!IS_ERR_OR_NULL(drvdata->pclk))
		clk_put(drvdata->pclk);
}

#ifdef CONFIG_PM
static int tgu_runtime_suspend(struct device *dev)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev);

	if (drvdata && !IS_ERR_OR_NULL(drvdata->pclk))
		clk_disable_unprepare(drvdata->pclk);
	return 0;
}

static int tgu_runtime_resume(struct device *dev)
{
	struct tgu_drvdata *drvdata = dev_get_drvdata(dev);

	if (drvdata && !IS_ERR_OR_NULL(drvdata->pclk))
		clk_prepare_enable(drvdata->pclk);
	return 0;
}
#endif

static const struct dev_pm_ops tgu_dev_pm_ops = {
	SET_RUNTIME_PM_OPS(tgu_runtime_suspend, tgu_runtime_resume, NULL)
};

static struct amba_id tgu_ids[] = {
	{
		.id	=	0x0003b999,
		.mask	=	0x0003ffff,
		.data	=	"TGU",
	},
	{},
};

static struct amba_driver tgu_driver = {
	.drv = {
		.name			=	"coresight-tgu",
		.owner			=	THIS_MODULE,
		.suppress_bind_attrs	=	true,
	},
	.probe		=	tgu_probe,
	.remove		=	tgu_remove,
	.id_table	=	tgu_ids,
};

static const struct of_device_id tgu_match[] = {
	{.compatible = "qcom,coresight-tgu-qdcp"},
	{}
};

static struct platform_driver tgu_platform_driver = {
	.probe	= tgu_platform_probe,
	.remove = tgu_platform_remove,
	.driver	= {
		.name			= "coresight-tgu-platform",
		.of_match_table		= tgu_match,
		.suppress_bind_attrs	= true,
		.pm			= &tgu_dev_pm_ops,
	},
};

static int __init tgu_init(void)
{
	return coresight_init_driver("tgu", &tgu_driver, &tgu_platform_driver);
}

static void __exit tgu_exit(void)
{
	coresight_remove_driver(&tgu_driver, &tgu_platform_driver);
}

module_init(tgu_init);
module_exit(tgu_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("CoreSight TGU driver");
