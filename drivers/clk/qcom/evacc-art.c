// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/clk-provider.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>

#include <dt-bindings/clock/qcom,art-evacc.h>

#include "clk-alpha-pll.h"
#include "clk-branch.h"
#include "clk-pll.h"
#include "clk-rcg.h"
#include "clk-regmap.h"
#include "clk-regmap-divider.h"
#include "clk-regmap-mux.h"
#include "common.h"
#include "gdsc.h"
#include "reset.h"
#include "vdd-level.h"

static DEFINE_VDD_REGULATORS(vdd_mm, VDD_NOMINAL + 1, 1, vdd_corner);
static DEFINE_VDD_REGULATORS(vdd_mxc, VDD_NOMINAL + 1, 1, vdd_corner);

static struct clk_vdd_class *eva_cc_art_regulators[] = {
	&vdd_mm,
	&vdd_mxc,
};

enum {
	P_BI_TCXO,
	P_EVA_CC_PLL0_OUT_MAIN,
};

static const struct pll_vco taycan_eha_t_vco[] = {
	{ 249600000, 2500000000, 0 },
};

/* 630.0 MHz Configuration */
static const struct alpha_pll_config eva_cc_pll0_config = {
	.l = 0x20,
	.cal_l = 0x48,
	.alpha = 0xd000,
	.config_ctl_val = 0xa5c400e7,
	.config_ctl_hi_val = 0x0a8060e0,
	.config_ctl_hi1_val = 0xf51dea20,
	.user_ctl_val = 0x00000000,
	.user_ctl_hi_val = 0x00000002,
};

/* 630.0 MHz Configuration */
static const struct alpha_pll_config eva_cc_pll0_config_art_v2 = {
	.l = 0x20,
	.cal_l = 0x42,
	.alpha = 0xd000,
	.config_ctl_val = 0xa5c400e7,
	.config_ctl_hi_val = 0x0a806160,
	.config_ctl_hi1_val = 0xf51dea20,
	.user_ctl_val = 0x00000000,
	.user_ctl_hi_val = 0x00000002,
};

static struct clk_alpha_pll eva_cc_pll0 = {
	.offset = 0x0,
	.vco_table = taycan_eha_t_vco,
	.num_vco = ARRAY_SIZE(taycan_eha_t_vco),
	.regs = clk_alpha_pll_regs[CLK_ALPHA_PLL_TYPE_TAYCAN_EHA_T],
	.clkr = {
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_pll0",
			.parent_data = &(const struct clk_parent_data) {
				.fw_name = "bi_tcxo",
			},
			.num_parents = 1,
			.ops = &clk_alpha_pll_taycan_eha_t_ops,
		},
		.vdd_data = {
			.vdd_class = &vdd_mxc,
			.num_rate_max = VDD_NUM,
			.rate_max = (unsigned long[VDD_NUM]) {
				[VDD_LOWER_D2] = 1600000000,
				[VDD_LOWER_D1] = 1600000000,
				[VDD_LOWER] = 1600000000,
				[VDD_LOW] = 1600000000,
				[VDD_LOW_L1] = 1600000000,
				[VDD_NOMINAL] = 2000000000,
				[VDD_HIGH] = 2500000000},
		},
	},
};

static const struct parent_map eva_cc_parent_map_0[] = {
	{ P_BI_TCXO, 0 },
};

static const struct clk_parent_data eva_cc_parent_data_0[] = {
	{ .fw_name = "bi_tcxo" },
};

static const struct parent_map eva_cc_parent_map_1[] = {
	{ P_BI_TCXO, 0 },
	{ P_EVA_CC_PLL0_OUT_MAIN, 1 },
};

static const struct clk_parent_data eva_cc_parent_data_1[] = {
	{ .fw_name = "bi_tcxo" },
	{ .hw = &eva_cc_pll0.clkr.hw },
};

static const struct freq_tbl ftbl_eva_cc_ahb_clk_src[] = {
	F(19200000, P_BI_TCXO, 1, 0, 0),
	{ }
};

static struct clk_rcg2 eva_cc_ahb_clk_src = {
	.cmd_rcgr = 0x8018,
	.mnd_width = 0,
	.hid_width = 5,
	.parent_map = eva_cc_parent_map_0,
	.freq_tbl = ftbl_eva_cc_ahb_clk_src,
	.enable_safe_config = true,
	.flags = HW_CLK_CTRL_MODE,
	.clkr.hw.init = &(const struct clk_init_data) {
		.name = "eva_cc_ahb_clk_src",
		.parent_data = eva_cc_parent_data_0,
		.num_parents = ARRAY_SIZE(eva_cc_parent_data_0),
		.flags = CLK_SET_RATE_PARENT,
		.ops = &clk_rcg2_ops,
	},
	.clkr.vdd_data = {
		.vdd_class = &vdd_mm,
		.num_rate_max = VDD_NUM,
		.rate_max = (unsigned long[VDD_NUM]) {
			[VDD_LOWER_D2] = 19200000},
	},
};

static const struct freq_tbl ftbl_eva_cc_mvs0_clk_src[] = {
	F(630000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(840000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(1050000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(1125000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(1200000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(1350000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(1500000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	F(1650000000, P_EVA_CC_PLL0_OUT_MAIN, 1, 0, 0),
	{ }
};

static struct clk_rcg2 eva_cc_mvs0_clk_src = {
	.cmd_rcgr = 0x8000,
	.mnd_width = 0,
	.hid_width = 5,
	.parent_map = eva_cc_parent_map_1,
	.freq_tbl = ftbl_eva_cc_mvs0_clk_src,
	.enable_safe_config = true,
	.flags = HW_CLK_CTRL_MODE,
	.clkr.hw.init = &(const struct clk_init_data) {
		.name = "eva_cc_mvs0_clk_src",
		.parent_data = eva_cc_parent_data_1,
		.num_parents = ARRAY_SIZE(eva_cc_parent_data_1),
		.flags = CLK_SET_RATE_PARENT,
		.ops = &clk_rcg2_ops,
	},
	.clkr.vdd_data = {
		.vdd_classes = eva_cc_art_regulators,
		.num_vdd_classes = ARRAY_SIZE(eva_cc_art_regulators),
		.num_rate_max = VDD_NUM,
		.rate_max = (unsigned long[VDD_NUM]) {
			[VDD_LOWER_D2] = 630000000,
			[VDD_LOWER_D1_1] = 840000000,
			[VDD_LOWER_D1] = 1050000000,
			[VDD_LOWER_D0] = 1125000000,
			[VDD_LOWER] = 1200000000,
			[VDD_LOW] = 1350000000,
			[VDD_LOW_L1] = 1500000000,
			[VDD_NOMINAL] = 1650000000},
	},
};

static struct clk_rcg2 eva_cc_xo_clk_src = {
	.cmd_rcgr = 0x80b4,
	.mnd_width = 0,
	.hid_width = 5,
	.parent_map = eva_cc_parent_map_0,
	.freq_tbl = ftbl_eva_cc_ahb_clk_src,
	.enable_safe_config = true,
	.flags = HW_CLK_CTRL_MODE,
	.clkr.hw.init = &(const struct clk_init_data) {
		.name = "eva_cc_xo_clk_src",
		.parent_data = eva_cc_parent_data_0,
		.num_parents = ARRAY_SIZE(eva_cc_parent_data_0),
		.flags = CLK_SET_RATE_PARENT,
		.ops = &clk_rcg2_ops,
	},
	.clkr.vdd_data = {
		.vdd_class = &vdd_mm,
		.num_rate_max = VDD_NUM,
		.rate_max = (unsigned long[VDD_NUM]) {
			[VDD_LOWER_D2] = 19200000},
	},
};

static struct clk_regmap_div eva_cc_mvs0_div_clk_src = {
	.reg = 0x8094,
	.shift = 0,
	.width = 4,
	.clkr.hw.init = &(const struct clk_init_data) {
		.name = "eva_cc_mvs0_div_clk_src",
		.parent_hws = (const struct clk_hw*[]) {
			&eva_cc_mvs0_clk_src.clkr.hw,
		},
		.num_parents = 1,
		.flags = CLK_SET_RATE_PARENT,
		.ops = &clk_regmap_div_ro_ops,
	},
};

static struct clk_regmap_div eva_cc_mvs0c_div2_div_clk_src = {
	.reg = 0x8068,
	.shift = 0,
	.width = 4,
	.clkr.hw.init = &(const struct clk_init_data) {
		.name = "eva_cc_mvs0c_div2_div_clk_src",
		.parent_hws = (const struct clk_hw*[]) {
			&eva_cc_mvs0_clk_src.clkr.hw,
		},
		.num_parents = 1,
		.flags = CLK_SET_RATE_PARENT,
		.ops = &clk_regmap_div_ro_ops,
	},
};

static struct clk_branch eva_cc_cx_axi0_clk = {
	.halt_reg = 0x811c,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x811c,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x811c,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_cx_axi0_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch eva_cc_mvs0_clk = {
	.halt_reg = 0x8084,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x8084,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x8084,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_mvs0_clk",
			.parent_hws = (const struct clk_hw*[]) {
				&eva_cc_mvs0_div_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch eva_cc_mvs0_shift_clk = {
	.halt_reg = 0x80d8,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x80d8,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x80d8,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_mvs0_shift_clk",
			.parent_hws = (const struct clk_hw*[]) {
				&eva_cc_xo_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch eva_cc_mvs0c_clk = {
	.halt_reg = 0x8050,
	.halt_check = BRANCH_HALT,
	.clkr = {
		.enable_reg = 0x8050,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_mvs0c_clk",
			.parent_hws = (const struct clk_hw*[]) {
				&eva_cc_mvs0c_div2_div_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch eva_cc_mvs0c_ctl_freerun_clk = {
	.halt_reg = 0x8064,
	.halt_check = BRANCH_HALT,
	.clkr = {
		.enable_reg = 0x8064,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_mvs0c_ctl_freerun_clk",
			.parent_hws = (const struct clk_hw*[]) {
				&eva_cc_mvs0c_div2_div_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch eva_cc_mvs0c_debug_clk = {
	.halt_reg = 0x804c,
	.halt_check = BRANCH_HALT,
	.clkr = {
		.enable_reg = 0x804c,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_mvs0c_debug_clk",
			.parent_hws = (const struct clk_hw*[]) {
				&eva_cc_mvs0c_div2_div_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch eva_cc_mvs0c_shift_clk = {
	.halt_reg = 0x80dc,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x80dc,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x80dc,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data) {
			.name = "eva_cc_mvs0c_shift_clk",
			.parent_hws = (const struct clk_hw*[]) {
				&eva_cc_xo_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct gdsc eva_cc_mvs0c_gdsc = {
	.gdscr = 0x8034,
	.en_rest_wait_val = 0x2,
	.en_few_wait_val = 0x2,
	.clk_dis_wait_val = 0x6,
	.pd = {
		.name = "eva_cc_mvs0c_gdsc",
	},
	.pwrsts = PWRSTS_OFF_ON,
	.flags = POLL_CFG_GDSCR | RETAIN_FF_ENABLE,
	.supply = "vdd_mm_mxc_voter",
};

static struct gdsc eva_cc_axi0_cx_int_gdsc = {
	.gdscr = 0x8100,
	.en_rest_wait_val = 0x2,
	.en_few_wait_val = 0x2,
	.clk_dis_wait_val = 0xf,
	.pd = {
		.name = "eva_cc_axi0_cx_int_gdsc",
	},
	.pwrsts = PWRSTS_OFF_ON,
	.flags = HW_CTRL_TRIGGER | POLL_CFG_GDSCR | RETAIN_FF_ENABLE,
	.parent = &eva_cc_mvs0c_gdsc.pd,
	.supply = "vdd_cx_mxc_voter",
};

static struct gdsc eva_cc_mm_int_gdsc = {
	.gdscr = 0x80e8,
	.en_rest_wait_val = 0x2,
	.en_few_wait_val = 0x2,
	.clk_dis_wait_val = 0x2,
	.pd = {
		.name = "eva_cc_mm_int_gdsc",
	},
	.pwrsts = PWRSTS_OFF_ON,
	.flags = HW_CTRL_TRIGGER | POLL_CFG_GDSCR | RETAIN_FF_ENABLE,
	.parent = &eva_cc_axi0_cx_int_gdsc.pd,
	.supply = "vdd_mm_mxc_voter",
};

static struct gdsc eva_cc_mvs0_gdsc = {
	.gdscr = 0x8070,
	.en_rest_wait_val = 0x2,
	.en_few_wait_val = 0x2,
	.clk_dis_wait_val = 0x6,
	.pd = {
		.name = "eva_cc_mvs0_gdsc",
	},
	.pwrsts = PWRSTS_OFF_ON,
	.flags = HW_CTRL_TRIGGER | POLL_CFG_GDSCR | RETAIN_FF_ENABLE,
	.parent = &eva_cc_mm_int_gdsc.pd,
	.supply = "vdd_mm_mxc_voter",
};

static struct clk_regmap *eva_cc_art_clocks[] = {
	[EVA_CC_AHB_CLK_SRC] = &eva_cc_ahb_clk_src.clkr,
	[EVA_CC_CX_AXI0_CLK] = &eva_cc_cx_axi0_clk.clkr,
	[EVA_CC_MVS0_CLK] = &eva_cc_mvs0_clk.clkr,
	[EVA_CC_MVS0_CLK_SRC] = &eva_cc_mvs0_clk_src.clkr,
	[EVA_CC_MVS0_DIV_CLK_SRC] = &eva_cc_mvs0_div_clk_src.clkr,
	[EVA_CC_MVS0_SHIFT_CLK] = &eva_cc_mvs0_shift_clk.clkr,
	[EVA_CC_MVS0C_CLK] = &eva_cc_mvs0c_clk.clkr,
	[EVA_CC_MVS0C_CTL_FREERUN_CLK] = &eva_cc_mvs0c_ctl_freerun_clk.clkr,
	[EVA_CC_MVS0C_DEBUG_CLK] = &eva_cc_mvs0c_debug_clk.clkr,
	[EVA_CC_MVS0C_DIV2_DIV_CLK_SRC] = &eva_cc_mvs0c_div2_div_clk_src.clkr,
	[EVA_CC_MVS0C_SHIFT_CLK] = &eva_cc_mvs0c_shift_clk.clkr,
	[EVA_CC_PLL0] = &eva_cc_pll0.clkr,
	[EVA_CC_XO_CLK_SRC] = &eva_cc_xo_clk_src.clkr,
};

static struct gdsc *eva_cc_art_gdscs[] = {
	[EVA_CC_AXI0_CX_INT_GDSC] = &eva_cc_axi0_cx_int_gdsc,
	[EVA_CC_MM_INT_GDSC] = &eva_cc_mm_int_gdsc,
	[EVA_CC_MVS0_GDSC] = &eva_cc_mvs0_gdsc,
	[EVA_CC_MVS0C_GDSC] = &eva_cc_mvs0c_gdsc,
};

static const struct qcom_reset_map eva_cc_art_resets[] = {
	[EVA_CC_AXI0_CX_INT_BCR] = { 0x80fc },
	[EVA_CC_INTERFACE_BCR] = { 0x8098 },
	[EVA_CC_MM_INT_BCR] = { 0x80e4 },
	[EVA_CC_MVS0_BCR] = { 0x806c },
	[EVA_CC_MVS0C_CLK_ARES] = { 0x8050, 2 },
	[EVA_CC_MVS0C_BCR] = { 0x8030 },
};

static const struct regmap_config eva_cc_art_regmap_config = {
	.reg_bits = 32,
	.reg_stride = 4,
	.val_bits = 32,
	.max_register = 0xa00c,
	.fast_io = true,
};

static struct qcom_cc_desc eva_cc_art_desc = {
	.config = &eva_cc_art_regmap_config,
	.clks = eva_cc_art_clocks,
	.num_clks = ARRAY_SIZE(eva_cc_art_clocks),
	.resets = eva_cc_art_resets,
	.num_resets = ARRAY_SIZE(eva_cc_art_resets),
	.clk_regulators = eva_cc_art_regulators,
	.num_clk_regulators = ARRAY_SIZE(eva_cc_art_regulators),
	.gdscs = eva_cc_art_gdscs,
	.num_gdscs = ARRAY_SIZE(eva_cc_art_gdscs),
};

static const struct of_device_id eva_cc_art_match_table[] = {
	{ .compatible = "qcom,art-evacc" },
	{ .compatible = "qcom,art-evacc-v2" },
	{ }
};
MODULE_DEVICE_TABLE(of, eva_cc_art_match_table);

static void eva_cc_art_fixup_artv2(struct regmap *regmap)
{
	clk_taycan_eha_t_pll_configure(&eva_cc_pll0, regmap, &eva_cc_pll0_config_art_v2);
}

static int eva_cc_art_fixup(struct platform_device *pdev, struct regmap *regmap)
{
	const char *compat = NULL;
	int compatlen = 0;

	compat = of_get_property(pdev->dev.of_node, "compatible", &compatlen);
	if (!compat || compatlen <= 0)
		return -EINVAL;

	if (!strcmp(compat, "qcom,art-evacc-v2"))
		eva_cc_art_fixup_artv2(regmap);

	return 0;
}

static int eva_cc_art_probe(struct platform_device *pdev)
{
	struct regmap *regmap;
	int ret;

	regmap = qcom_cc_map(pdev, &eva_cc_art_desc);
	if (IS_ERR(regmap))
		return PTR_ERR(regmap);

	ret = qcom_cc_runtime_init(pdev, &eva_cc_art_desc);
	if (ret)
		return ret;

	ret = pm_runtime_resume_and_get(&pdev->dev);
	if (ret)
		return ret;

	clk_taycan_eha_t_pll_configure(&eva_cc_pll0, regmap, &eva_cc_pll0_config);

	ret = eva_cc_art_fixup(pdev, regmap);
	if (ret)
		return ret;

	/*
	 * Keep clocks always enabled:
	 *	eva_cc_ahb_clk
	 *	eva_cc_cx_dbgch_xo_clk
	 *	eva_cc_cx_xo_clk
	 *	eva_cc_dbgch_xo_clk
	 *	eva_cc_mvs0c_freerun_clk
	 *	eva_cc_sleep_clk
	 *	eva_cc_ts_xo_clk
	 *	eva_cc_xo_clk
	 */
	regmap_update_bits(regmap, 0x809c, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x8118, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x8114, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x80d4, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x8060, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x80e0, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x80d0, BIT(0), BIT(0));
	regmap_update_bits(regmap, 0x80cc, BIT(0), BIT(0));

	ret = qcom_cc_really_probe(&pdev->dev, &eva_cc_art_desc, regmap);
	if (ret) {
		dev_err_probe(&pdev->dev, ret, "Failed to register EVA CC clocks\n");
		goto err;
	}

	dev_info(&pdev->dev, "Registered EVA CC clocks\n");

err:
	pm_runtime_put_sync(&pdev->dev);

	return ret;
}

static void eva_cc_art_sync_state(struct device *dev)
{
	qcom_cc_sync_state(dev, &eva_cc_art_desc);
}

static const struct dev_pm_ops eva_cc_art_pm_ops = {
	SET_RUNTIME_PM_OPS(qcom_cc_runtime_suspend, qcom_cc_runtime_resume, NULL)
	SET_SYSTEM_SLEEP_PM_OPS(pm_runtime_force_suspend,
				pm_runtime_force_resume)
};

static struct platform_driver eva_cc_art_driver = {
	.probe = eva_cc_art_probe,
	.driver = {
		.name = "evacc-art",
		.of_match_table = eva_cc_art_match_table,
		.sync_state = eva_cc_art_sync_state,
		.pm = &eva_cc_art_pm_ops,
	},
};

module_platform_driver(eva_cc_art_driver);

MODULE_DESCRIPTION("QTI EVACC ART Driver");
MODULE_LICENSE("GPL");
