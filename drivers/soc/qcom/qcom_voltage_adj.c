// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/debugfs.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/slab.h>
#include <linux/soc/qcom/qcom_aoss.h>
#include <linux/types.h>
#include <soc/qcom/qcom_voltage_adj.h>

int qvadj_get_cur_voltage_overrides(u8 *global_rails_index, u8 *cpu_rails_index, u32 sdam_reg)
{
	int ret;
	u32 current_index = 0;

	if (!global_rails_index || !cpu_rails_index)
		return -EINVAL;

	mutex_lock(&pd->lock);
	ret = regmap_read(pd->regmap, sdam_reg, &current_index);
	if (ret < 0)
		pr_err("get current voltage overrides failed: %d\n", ret);
	mutex_unlock(&pd->lock);

	if (!(current_index & GLOBAL_VALID_MASK)) {
		*global_rails_index = 0;
		pr_err("get global rails overrides failed\n");
	} else {
		*global_rails_index = (u8)(current_index & GLOBAL_MASK);
	}

	if (!(current_index & CPU_VALID_MASK)) {
		*cpu_rails_index = 0;
		pr_err("get cpu rails overrides failed\n");
	} else {
		*cpu_rails_index = (u8)((current_index & CPU_MASK) >> CPU_SHFT);
	}

	return ret;
}
EXPORT_SYMBOL_GPL(qvadj_get_cur_voltage_overrides);

int qvadj_set_next_voltage_overrides(u8 global_rails_index, u8 cpu_rails_index, u32 sdam_reg)
{
	int ret;
	u32 current_index = 0;

	if ((global_rails_index > MAX_IDX) || (cpu_rails_index > MAX_IDX)) {
		pr_err("set next voltage overrides failed. Invalid argument\n");
		return -EINVAL;
	}

	current_index = global_rails_index | (cpu_rails_index << CPU_SHFT);
	current_index |= VALID_MASK;

	mutex_lock(&pd->lock);
	ret = regmap_write(pd->regmap, sdam_reg, current_index);
	if (ret < 0)
		pr_err("set next voltage overrides failed: %d\n", ret);
	mutex_unlock(&pd->lock);

	return ret;
}
EXPORT_SYMBOL_GPL(qvadj_set_next_voltage_overrides);

int qvadj_set_rail_voltage_adj(char *rail, u8 corner, int adj)
{
	char qmp_buf[MAX_QMP_MSG_SIZE] = {};
	int ret = 0;

	if (!rail)
		return -EINVAL;

	if (!g_pd)
		return -ENOMEM;

	if (IS_ERR(g_pd->qmp))
		return -EINVAL;

	mutex_lock(&g_pd->lock);
	scnprintf(qmp_buf, sizeof(qmp_buf),
		"{class: vpadj, rail: %s, corner: %d, adj: %d}", rail, corner, adj);
	ret = qmp_send(g_pd->qmp, qmp_buf, sizeof(qmp_buf));
	if (ret)
		pr_err("Error sending qmp message: %d\n", ret);
	else
		pr_err("Request to adjust rail : %s, corner: %d, adjust : %d\n", rail, corner, adj);

	mutex_unlock(&g_pd->lock);

	return ret;
}
EXPORT_SYMBOL_GPL(qvadj_set_rail_voltage_adj);

int qvadj_get_rail_voltage_adj(struct qvadj_stats_info *info)
{
	if (!info)
		return -ENODEV;

	if (!g_pd)
		return -ENOMEM;

	if (IS_ERR_OR_NULL(g_pd->base)) {
		pr_err("Failed: Get rail voltage adjust status not supported\n");
		return -EINVAL;
	}

	mutex_lock(&g_pd->lock);
	memcpy_fromio(info, g_pd->base + stats_offset, sizeof(*info));
	mutex_unlock(&g_pd->lock);

	return 0;
}
EXPORT_SYMBOL_GPL(qvadj_get_rail_voltage_adj);

static int qvadj_get_overrides_show(struct seq_file *s, void *data)
{
	u8 global_rails_index = 0;
	u8 cpu_rails_index = 0;

	qvadj_get_cur_voltage_overrides(&global_rails_index, &cpu_rails_index, sdam_reg);
	seq_printf(s, "CPUSS rails index: %u\n", cpu_rails_index);
	seq_printf(s, "Global rails index: %u\n", global_rails_index);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(qvadj_get_overrides);

static int qvadj_set_overrides(void *data, u64 val)
{
	u8 global_rails_index = (u8)val & GLOBAL_MASK;
	u8 cpu_rails_index = ((u8)val & CPU_MASK) >> CPU_SHFT;

	qvadj_set_next_voltage_overrides(global_rails_index, cpu_rails_index, sdam_reg);

	return 0;
}
DEFINE_DEBUGFS_ATTRIBUTE(qvadj_set_overrides_fops, NULL, qvadj_set_overrides, "%llu\n");

static const struct qvadj_device_data qvadj_chora = {
	.sdam_reg = SDAM2_MEM17,
};

static const struct qvadj_device_data qvadj_canoe = {
	.sdam_reg = SDAM2_MEM17,
};

static const struct qvadj_device_data qvadj_art = {
	.sdam_reg = SDAM2_MEM17,
	.stats_addr = 0x0C30F000,
	.stats_map_size = 0x400,
	.stats_offset = 0x3A0,
	.support_get_rail_stats = true,
};

static const struct qvadj_device_data qvadj_pebble = {
	.sdam_reg = SDAM2_MEM17,
	.stats_addr = 0x0C30F000,
	.stats_map_size = 0x400,
	.stats_offset = 0x3A0,
	.support_get_rail_stats = true,
};

static const struct of_device_id qvadj_table[] = {
	{
		.compatible = "qcom,vadj-chora",
		.data = &qvadj_chora,
	},

	{
		.compatible = "qcom,vadj-canoe",
		.data = &qvadj_canoe,
	},

	{
		.compatible = "qcom,vadj-art",
		.data = &qvadj_art,
	},

	{
		.compatible = "qcom,vadj-pebble",
		.data = &qvadj_pebble,
	},

	{ .compatible = "qcom,vadj" },
	{ }
};
MODULE_DEVICE_TABLE(of, qvadj_table);

static int qvadj_probe(struct platform_device *pdev)
{
	const struct qvadj_device_data *device_data;
	const struct of_device_id *match;
	struct device *dev = &pdev->dev;
	void __iomem *reg = NULL;
	struct regmap *regmap;
	struct dentry *root;
	int ret;

	match = of_match_node(qvadj_table, dev->of_node);
	if (match && match->data) {
		device_data = match->data;
		sdam_reg = device_data->sdam_reg;
	} else
		return -ENODEV;

	g_pd = pd = devm_kzalloc(dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	regmap = dev_get_regmap(dev->parent, NULL);
	if (!regmap)
		return -ENODEV;

	root = debugfs_create_dir("qcom_voltage_adj", NULL);

	debugfs_create_file("get_overrides", 0400, root, &sdam_reg, &qvadj_get_overrides_fops);
	debugfs_create_file("set_overrides", 0600, root, &sdam_reg, &qvadj_set_overrides_fops);

	pd->regmap = regmap;
	pd->root = root;

	if (device_data->support_get_rail_stats) {
		reg = ioremap(device_data->stats_addr, device_data->stats_map_size);
		if (IS_ERR_OR_NULL(reg)) {
			ret = -ENODEV;
			goto fail;
		}

		pd->base = reg;
		stats_offset = device_data->stats_offset;
		pd->qmp = qmp_get(&pdev->dev);
		if (IS_ERR(pd->qmp)) {
			ret = PTR_ERR(pd->qmp);
			goto fail;
		}
	}

	mutex_init(&pd->lock);

	platform_set_drvdata(pdev, pd);

	return 0;

fail:
	if (reg)
		iounmap(reg);

	debugfs_remove_recursive(root);
	return ret;
}

static void qvadj_remove(struct platform_device *pdev)
{
	struct qvadj_platform_data *pd = platform_get_drvdata(pdev);

	if (pd->base)
		iounmap(pd->base);

	qmp_put(pd->qmp);
	debugfs_remove_recursive(pd->root);
}

static struct platform_driver qvadj_driver = {
	.probe = qvadj_probe,
	.remove = qvadj_remove,
	.driver = {
		.name = "qcom_voltage_adj",
		.of_match_table = qvadj_table,
	},
};
module_platform_driver(qvadj_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Qualcomm Technologies, Inc. (QTI) QVADJ driver");
