// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "clk: %s: " fmt, __func__

#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#include "clk-debug.h"
#include "common.h"

static struct measure_clk_data debug_mux_priv = {
	.ctl_reg = 0x62048,
	.status_reg = 0x6204C,
	.xo_div4_cbcr = 0x62008,
};

static const char *const apss_cc_debug_mux_parent_names[] = {
	"pi_xo_src",
	"ncc_cc_debug_mux",
};

static int apss_cc_debug_mux_sels[] = {
	0x00,		/* pi_xo_src */
	0x11,		/* ncc_cc_debug_mux */
};

static struct clk_debug_mux apss_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x6000,
	.post_div_offset = 0x6004,
	.cbcr_offset = 0x6008,
	.src_sel_mask = 0x1FF,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 4,
	.mux_sels = apss_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(apss_cc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "apss_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = apss_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(apss_cc_debug_mux_parent_names),
	},
};

static const char *const ncc_cc_debug_mux_parent_names[] = {
	"ncc_cc_cg0_debug_mux",
	"ncc_cc_cg1_debug_mux",
	"ncc_cc_cg2_debug_mux",
};

static int ncc_cc_debug_mux_sels[] = {
	0x0,		/* ncc_cc_cg0_debug_mux */
	0x2,		/* ncc_cc_cg1_debug_mux */
	0x4,		/* ncc_cc_cg2_debug_mux */
};

static struct clk_debug_mux ncc_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x199B8060,
	.post_div_offset = U32_MAX,
	.cbcr_offset = 0x199B8060,
	.src_sel_mask = 0xE00,
	.src_sel_shift = 9,
	.post_div_mask = 0x1,
	.post_div_shift = 0,
	.post_div_val = 16,
	.en_mask = 0x10,
	.mux_sels = ncc_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(ncc_cc_debug_mux_sels),
	.secure_io = true,
	.hw.init = &(const struct clk_init_data){
		.name = "ncc_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = ncc_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(ncc_cc_debug_mux_parent_names),
	},
};

static const char *const ncc_cc_cg0_debug_mux_parent_names[] = {
	"measure_only_ncc0_cg0_clk",
};

static int ncc_cc_cg0_debug_mux_sels[] = {
	0x0,		/* measure_only_ncc0_cg0_clk */
};

static struct clk_debug_mux ncc_cc_cg0_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x199B3830,
	.post_div_offset = U32_MAX,
	.cbcr_offset = U32_MAX,
	.src_sel_mask = 0x40000000,
	.src_sel_shift = 30,
	.post_div_mask = 0x1,
	.post_div_shift = 0,
	.post_div_val = 1,
	.mux_sels = ncc_cc_cg0_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(ncc_cc_cg0_debug_mux_sels),
	.secure_io = true,
	.hw.init = &(const struct clk_init_data){
		.name = "ncc_cc_cg0_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = ncc_cc_cg0_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(ncc_cc_cg0_debug_mux_parent_names),
	},
};

static const char *const ncc_cc_cg1_debug_mux_parent_names[] = {
	"measure_only_ncc0_cg1_clk",
};

static int ncc_cc_cg1_debug_mux_sels[] = {
	0x0,		/* measure_only_ncc0_cg1_clk */
};

static struct clk_debug_mux ncc_cc_cg1_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x199B5030,
	.post_div_offset = U32_MAX,
	.cbcr_offset = U32_MAX,
	.src_sel_mask = 0x40000000,
	.src_sel_shift = 30,
	.post_div_mask = 0x1,
	.post_div_shift = 0,
	.post_div_val = 1,
	.mux_sels = ncc_cc_cg1_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(ncc_cc_cg1_debug_mux_sels),
	.secure_io = true,
	.hw.init = &(const struct clk_init_data){
		.name = "ncc_cc_cg1_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = ncc_cc_cg1_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(ncc_cc_cg1_debug_mux_parent_names),
	},
};

static const char *const ncc_cc_cg2_debug_mux_parent_names[] = {
	"measure_only_ncc0_cg2_clk",
};

static int ncc_cc_cg2_debug_mux_sels[] = {
	0x0,		/* measure_only_ncc0_cg2_clk */
};

static struct clk_debug_mux ncc_cc_cg2_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x199B6830,
	.post_div_offset = U32_MAX,
	.cbcr_offset = U32_MAX,
	.src_sel_mask = 0x40000000,
	.src_sel_shift = 30,
	.post_div_mask = 0x1,
	.post_div_shift = 0,
	.post_div_val = 1,
	.mux_sels = ncc_cc_cg2_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(ncc_cc_cg2_debug_mux_sels),
	.secure_io = true,
	.hw.init = &(const struct clk_init_data){
		.name = "ncc_cc_cg2_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = ncc_cc_cg2_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(ncc_cc_cg2_debug_mux_parent_names),
	},
};

static const char *const cam_bist_mclk_cc_debug_mux_parent_names[] = {
	"cam_bist_mclk_cc_mclk0_clk",
	"cam_bist_mclk_cc_mclk1_clk",
	"cam_bist_mclk_cc_mclk2_clk",
	"cam_bist_mclk_cc_mclk3_clk",
	"cam_bist_mclk_cc_mclk4_clk",
	"cam_bist_mclk_cc_mclk5_clk",
	"cam_bist_mclk_cc_mclk6_clk",
	"cam_bist_mclk_cc_mclk7_clk",
	"measure_only_cam_bist_mclk_cc_sleep_clk",
};

static int cam_bist_mclk_cc_debug_mux_sels[] = {
	0x1,		/* cam_bist_mclk_cc_mclk0_clk */
	0x2,		/* cam_bist_mclk_cc_mclk1_clk */
	0x3,		/* cam_bist_mclk_cc_mclk2_clk */
	0x4,		/* cam_bist_mclk_cc_mclk3_clk */
	0x5,		/* cam_bist_mclk_cc_mclk4_clk */
	0x6,		/* cam_bist_mclk_cc_mclk5_clk */
	0x7,		/* cam_bist_mclk_cc_mclk6_clk */
	0x8,		/* cam_bist_mclk_cc_mclk7_clk */
	0x9,		/* measure_only_cam_bist_mclk_cc_sleep_clk */
};

static struct clk_debug_mux cam_bist_mclk_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x5000,
	.post_div_offset = 0x40E8,
	.cbcr_offset = 0x40EC,
	.src_sel_mask = 0x3F,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 16,
	.mux_sels = cam_bist_mclk_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(cam_bist_mclk_cc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "cam_bist_mclk_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = cam_bist_mclk_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(cam_bist_mclk_cc_debug_mux_parent_names),
	},
};

static const char *const cam_cc_debug_mux_parent_names[] = {
	"cam_cc_cam_top_ahb_clk",
	"cam_cc_cam_top_fast_ahb_clk",
	"cam_cc_camnoc_nrt_axi_clk",
	"cam_cc_camnoc_nrt_cre_clk",
	"cam_cc_camnoc_nrt_ipe_nps_clk",
	"cam_cc_camnoc_nrt_ipe_scalers_clk",
	"cam_cc_camnoc_nrt_ofe_main_clk",
	"cam_cc_camnoc_nrt_sqpf_clk",
	"cam_cc_camnoc_rt_axi_clk",
	"cam_cc_camnoc_rt_ife_lite_clk",
	"cam_cc_camnoc_rt_tfe_0_main_clk",
	"cam_cc_camnoc_rt_tfe_1_main_clk",
	"cam_cc_camnoc_rt_tfe_2_main_clk",
	"cam_cc_cci_0_clk",
	"cam_cc_cci_1_clk",
	"cam_cc_cci_2_clk",
	"cam_cc_core_ahb_clk",
	"cam_cc_cre_ahb_clk",
	"cam_cc_cre_clk",
	"cam_cc_csi0phytimer_clk",
	"cam_cc_csi1phytimer_clk",
	"cam_cc_csi2phytimer_clk",
	"cam_cc_csi3phytimer_clk",
	"cam_cc_csi4phytimer_clk",
	"cam_cc_csi5phytimer_clk",
	"cam_cc_csid_clk",
	"cam_cc_csid_csiphy_rx_clk",
	"cam_cc_csiphy0_clk",
	"cam_cc_csiphy1_clk",
	"cam_cc_csiphy2_clk",
	"cam_cc_csiphy3_clk",
	"cam_cc_csiphy4_clk",
	"cam_cc_csiphy5_clk",
	"cam_cc_icp_0_ahb_clk",
	"cam_cc_icp_0_clk",
	"cam_cc_icp_1_ahb_clk",
	"cam_cc_icp_1_clk",
	"cam_cc_ife_lite_ahb_clk",
	"cam_cc_ife_lite_clk",
	"cam_cc_ife_lite_cphy_rx_clk",
	"cam_cc_ife_lite_csid_clk",
	"cam_cc_ipe_nps_ahb_clk",
	"cam_cc_ipe_nps_clk",
	"cam_cc_ipe_nps_fast_ahb_clk",
	"cam_cc_ipe_pps_clk",
	"cam_cc_ipe_pps_fast_ahb_clk",
	"cam_cc_ipe_scalers_clk",
	"cam_cc_ipe_scalers_fast_ahb_clk",
	"cam_cc_jpeg_clk",
	"cam_cc_mmss_ahb_clk",
	"cam_cc_ofe_ahb_clk",
	"cam_cc_ofe_anchor_clk",
	"cam_cc_ofe_anchor_fast_ahb_clk",
	"cam_cc_ofe_hdr_clk",
	"cam_cc_ofe_hdr_fast_ahb_clk",
	"cam_cc_ofe_main_clk",
	"cam_cc_ofe_main_fast_ahb_clk",
	"cam_cc_ofe_mp_clk",
	"cam_cc_ofe_mp_fast_ahb_clk",
	"cam_cc_qdss_debug_clk",
	"cam_cc_qdss_debug_xo_clk",
	"cam_cc_sqpf_ahb_clk",
	"cam_cc_sqpf_clk",
	"cam_cc_sqpf_fast_ahb_clk",
	"cam_cc_tfe_0_bayer_clk",
	"cam_cc_tfe_0_bayer_fast_ahb_clk",
	"cam_cc_tfe_0_main_clk",
	"cam_cc_tfe_0_main_fast_ahb_clk",
	"cam_cc_tfe_1_bayer_clk",
	"cam_cc_tfe_1_bayer_fast_ahb_clk",
	"cam_cc_tfe_1_main_clk",
	"cam_cc_tfe_1_main_fast_ahb_clk",
	"cam_cc_tfe_2_bayer_clk",
	"cam_cc_tfe_2_bayer_fast_ahb_clk",
	"cam_cc_tfe_2_main_clk",
	"cam_cc_tfe_2_main_fast_ahb_clk",
	"cam_cc_titan_atb_clk",
	"cam_cc_titan_mnoc_hf_clk",
	"cam_cc_titan_mnoc_sf_clk",
	"cam_cc_titan_ts_clk",
	"cam_cc_tracenoc_tpdm_1_cmb_clk",
	"measure_only_cam_cc_camnoc_dcd_xo_clk",
	"measure_only_cam_cc_cx_gdsc_clk",
	"measure_only_cam_cc_drv_ahb_clk",
	"measure_only_cam_cc_drv_xo_clk",
	"measure_only_cam_cc_gdsc_clk",
	"measure_only_cam_cc_sleep_clk",
	"measure_only_cam_cc_titan_camnoc_xo_clk",
};

static int cam_cc_debug_mux_sels[] = {
	0x60,		/* cam_cc_cam_top_ahb_clk */
	0x5E,		/* cam_cc_cam_top_fast_ahb_clk */
	0x55,		/* cam_cc_camnoc_nrt_axi_clk */
	0x43,		/* cam_cc_camnoc_nrt_cre_clk */
	0x1C,		/* cam_cc_camnoc_nrt_ipe_nps_clk */
	0x78,		/* cam_cc_camnoc_nrt_ipe_scalers_clk */
	0x13,		/* cam_cc_camnoc_nrt_ofe_main_clk */
	0x77,		/* cam_cc_camnoc_nrt_sqpf_clk */
	0x53,		/* cam_cc_camnoc_rt_axi_clk */
	0x3D,		/* cam_cc_camnoc_rt_ife_lite_clk */
	0x24,		/* cam_cc_camnoc_rt_tfe_0_main_clk */
	0x2C,		/* cam_cc_camnoc_rt_tfe_1_main_clk */
	0x34,		/* cam_cc_camnoc_rt_tfe_2_main_clk */
	0x4E,		/* cam_cc_cci_0_clk */
	0x4F,		/* cam_cc_cci_1_clk */
	0x50,		/* cam_cc_cci_2_clk */
	0x5B,		/* cam_cc_core_ahb_clk */
	0x44,		/* cam_cc_cre_ahb_clk */
	0x42,		/* cam_cc_cre_clk */
	0x1,		/* cam_cc_csi0phytimer_clk */
	0x4,		/* cam_cc_csi1phytimer_clk */
	0x6,		/* cam_cc_csi2phytimer_clk */
	0x8,		/* cam_cc_csi3phytimer_clk */
	0xA,		/* cam_cc_csi4phytimer_clk */
	0xC,		/* cam_cc_csi5phytimer_clk */
	0x51,		/* cam_cc_csid_clk */
	0x3,		/* cam_cc_csid_csiphy_rx_clk */
	0x2,		/* cam_cc_csiphy0_clk */
	0x5,		/* cam_cc_csiphy1_clk */
	0x7,		/* cam_cc_csiphy2_clk */
	0x9,		/* cam_cc_csiphy3_clk */
	0xB,		/* cam_cc_csiphy4_clk */
	0xD,		/* cam_cc_csiphy5_clk */
	0x4C,		/* cam_cc_icp_0_ahb_clk */
	0x48,		/* cam_cc_icp_0_clk */
	0x4D,		/* cam_cc_icp_1_ahb_clk */
	0x4A,		/* cam_cc_icp_1_clk */
	0x41,		/* cam_cc_ife_lite_ahb_clk */
	0x3B,		/* cam_cc_ife_lite_clk */
	0x40,		/* cam_cc_ife_lite_cphy_rx_clk */
	0x3E,		/* cam_cc_ife_lite_csid_clk */
	0x20,		/* cam_cc_ipe_nps_ahb_clk */
	0x1A,		/* cam_cc_ipe_nps_clk */
	0x21,		/* cam_cc_ipe_nps_fast_ahb_clk */
	0x1D,		/* cam_cc_ipe_pps_clk */
	0x22,		/* cam_cc_ipe_pps_fast_ahb_clk */
	0x6F,		/* cam_cc_ipe_scalers_clk */
	0x71,		/* cam_cc_ipe_scalers_fast_ahb_clk */
	0x45,		/* cam_cc_jpeg_clk */
	0x86,		/* cam_cc_mmss_ahb_clk */
	0x11,		/* cam_cc_ofe_ahb_clk */
	0x15,		/* cam_cc_ofe_anchor_clk */
	0xF,		/* cam_cc_ofe_anchor_fast_ahb_clk */
	0x17,		/* cam_cc_ofe_hdr_clk */
	0x10,		/* cam_cc_ofe_hdr_fast_ahb_clk */
	0x12,		/* cam_cc_ofe_main_clk */
	0xE,		/* cam_cc_ofe_main_fast_ahb_clk */
	0x6D,		/* cam_cc_ofe_mp_clk */
	0x6C,		/* cam_cc_ofe_mp_fast_ahb_clk */
	0x59,		/* cam_cc_qdss_debug_clk */
	0x5A,		/* cam_cc_qdss_debug_xo_clk */
	0x75,		/* cam_cc_sqpf_ahb_clk */
	0x72,		/* cam_cc_sqpf_clk */
	0x76,		/* cam_cc_sqpf_fast_ahb_clk */
	0x26,		/* cam_cc_tfe_0_bayer_clk */
	0x2A,		/* cam_cc_tfe_0_bayer_fast_ahb_clk */
	0x23,		/* cam_cc_tfe_0_main_clk */
	0x29,		/* cam_cc_tfe_0_main_fast_ahb_clk */
	0x2E,		/* cam_cc_tfe_1_bayer_clk */
	0x32,		/* cam_cc_tfe_1_bayer_fast_ahb_clk */
	0x2B,		/* cam_cc_tfe_1_main_clk */
	0x31,		/* cam_cc_tfe_1_main_fast_ahb_clk */
	0x36,		/* cam_cc_tfe_2_bayer_clk */
	0x3A,		/* cam_cc_tfe_2_bayer_fast_ahb_clk */
	0x33,		/* cam_cc_tfe_2_main_clk */
	0x39,		/* cam_cc_tfe_2_main_fast_ahb_clk */
	0x80,		/* cam_cc_titan_atb_clk */
	0x7B,		/* cam_cc_titan_mnoc_hf_clk */
	0x7D,		/* cam_cc_titan_mnoc_sf_clk */
	0x82,		/* cam_cc_titan_ts_clk */
	0x63,		/* cam_cc_tracenoc_tpdm_1_cmb_clk */
	0x57,		/* measure_only_cam_cc_camnoc_dcd_xo_clk */
	0x7F,		/* measure_only_cam_cc_cx_gdsc_clk */
	0x64,		/* measure_only_cam_cc_drv_ahb_clk */
	0x62,		/* measure_only_cam_cc_drv_xo_clk */
	0x5C,		/* measure_only_cam_cc_gdsc_clk */
	0x5D,		/* measure_only_cam_cc_sleep_clk */
	0x58,		/* measure_only_cam_cc_titan_camnoc_xo_clk */
};

static struct clk_debug_mux cam_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x26000,
	.post_div_offset = 0x22004,
	.cbcr_offset = 0x22008,
	.src_sel_mask = 0xFF,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 4,
	.mux_sels = cam_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(cam_cc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "cam_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = cam_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(cam_cc_debug_mux_parent_names),
	},
};

static const char *const eva_cc_debug_mux_parent_names[] = {
	"eva_cc_cx_axi0_clk",
	"eva_cc_mvs0_clk",
	"eva_cc_mvs0_shift_clk",
	"eva_cc_mvs0c_clk",
	"eva_cc_mvs0c_ctl_freerun_clk",
	"eva_cc_mvs0c_debug_clk",
	"eva_cc_mvs0c_freerun_clk",
	"eva_cc_mvs0c_shift_clk",
	"measure_only_eva_cc_ahb_clk",
	"measure_only_eva_cc_cx_dbgch_xo_clk",
	"measure_only_eva_cc_cx_xo_clk",
	"measure_only_eva_cc_sleep_clk",
	"measure_only_eva_cc_ts_xo_clk",
	"measure_only_eva_cc_xo_clk",
};

static int eva_cc_debug_mux_sels[] = {
	0x17,		/* eva_cc_cx_axi0_clk */
	0xC,		/* eva_cc_mvs0_clk */
	0x12,		/* eva_cc_mvs0_shift_clk */
	0x8,		/* eva_cc_mvs0c_clk */
	0xA,		/* eva_cc_mvs0c_ctl_freerun_clk */
	0x7,		/* eva_cc_mvs0c_debug_clk */
	0x9,		/* eva_cc_mvs0c_freerun_clk */
	0x13,		/* eva_cc_mvs0c_shift_clk */
	0xE,		/* measure_only_eva_cc_ahb_clk */
	0x16,		/* measure_only_eva_cc_cx_dbgch_xo_clk */
	0x15,		/* measure_only_eva_cc_cx_xo_clk */
	0x14,		/* measure_only_eva_cc_sleep_clk */
	0x10,		/* measure_only_eva_cc_ts_xo_clk */
	0xF,		/* measure_only_eva_cc_xo_clk */
};

static struct clk_debug_mux eva_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x9A4C,
	.post_div_offset = 0x80A0,
	.cbcr_offset = 0x80A4,
	.src_sel_mask = 0x3F,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 3,
	.mux_sels = eva_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(eva_cc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "eva_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = eva_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(eva_cc_debug_mux_parent_names),
	},
};

static const char *const gcc_debug_mux_parent_names[] = {
	"apss_cc_debug_mux",
	"cam_bist_mclk_cc_debug_mux",
	"cam_cc_debug_mux",
	"eva_cc_debug_mux",
	"gcc_aggre_noc_pcie_axi_clk",
	"gcc_aggre_stardustnoc_usb3_prim_axi_clk",
	"gcc_aggre_ufs_phy_axi_clk",
	"gcc_boot_rom_ahb_clk",
	"gcc_camera_hf_axi_clk",
	"gcc_camera_sf_axi_clk",
	"gcc_cfg_noc_pcie_anoc_ahb_clk",
	"gcc_cfg_noc_usb3_prim_axi_clk",
	"gcc_cnoc_pcie_sf_axi_clk",
	"gcc_eva_axi0_clk",
	"gcc_eva_axi0c_clk",
	"gcc_gp1_clk",
	"gcc_gp2_clk",
	"gcc_gp3_clk",
	"gcc_gpu_gemnoc_gfx_clk",
	"gcc_gpu_gpll0_clk_src",
	"gcc_gpu_gpll0_div_clk_src",
	"gcc_pcie_0_aux_clk",
	"gcc_pcie_0_cfg_ahb_clk",
	"gcc_pcie_0_mstr_axi_clk",
	"gcc_pcie_0_phy_aux_clk",
	"gcc_pcie_0_phy_rchng_clk",
	"gcc_pcie_0_pipe_clk",
	"gcc_pcie_0_pipe_div2_clk",
	"gcc_pcie_0_slv_axi_clk",
	"gcc_pcie_0_slv_q2a_axi_clk",
	"gcc_pcie_1_aux_clk",
	"gcc_pcie_1_cfg_ahb_clk",
	"gcc_pcie_1_mstr_axi_clk",
	"gcc_pcie_1_phy_aux_clk",
	"gcc_pcie_1_phy_rchng_clk",
	"gcc_pcie_1_pipe_clk",
	"gcc_pcie_1_pipe_div2_clk",
	"gcc_pcie_1_slv_axi_clk",
	"gcc_pcie_1_slv_q2a_axi_clk",
	"gcc_pcie_link_ahb_clk",
	"gcc_pdm2_clk",
	"gcc_pdm_ahb_clk",
	"gcc_pdm_xo4_clk",
	"gcc_qupv3_i2c_core_clk",
	"gcc_qupv3_i2c_s0_clk",
	"gcc_qupv3_i2c_s1_clk",
	"gcc_qupv3_i2c_s2_clk",
	"gcc_qupv3_i2c_s3_clk",
	"gcc_qupv3_i2c_s4_clk",
	"gcc_qupv3_i2c_s_ahb_clk",
	"gcc_qupv3_wrap1_core_2x_clk",
	"gcc_qupv3_wrap1_core_clk",
	"gcc_qupv3_wrap1_qspi_ref_clk",
	"gcc_qupv3_wrap1_s0_clk",
	"gcc_qupv3_wrap1_s1_clk",
	"gcc_qupv3_wrap1_s2_clk",
	"gcc_qupv3_wrap1_s3_clk",
	"gcc_qupv3_wrap1_s4_clk",
	"gcc_qupv3_wrap1_s5_clk",
	"gcc_qupv3_wrap1_s6_clk",
	"gcc_qupv3_wrap1_s7_clk",
	"gcc_qupv3_wrap2_core_2x_clk",
	"gcc_qupv3_wrap2_core_clk",
	"gcc_qupv3_wrap2_s0_clk",
	"gcc_qupv3_wrap2_s1_clk",
	"gcc_qupv3_wrap2_s2_clk",
	"gcc_qupv3_wrap2_s3_clk",
	"gcc_qupv3_wrap2_s4_clk",
	"gcc_qupv3_wrap3_core_2x_clk",
	"gcc_qupv3_wrap3_core_clk",
	"gcc_qupv3_wrap3_qspi_ref_clk",
	"gcc_qupv3_wrap3_s0_clk",
	"gcc_qupv3_wrap3_s1_clk",
	"gcc_qupv3_wrap3_s2_clk",
	"gcc_qupv3_wrap3_s3_clk",
	"gcc_qupv3_wrap3_s4_clk",
	"gcc_qupv3_wrap3_s5_clk",
	"gcc_qupv3_wrap4_core_2x_clk",
	"gcc_qupv3_wrap4_core_clk",
	"gcc_qupv3_wrap4_s0_clk",
	"gcc_qupv3_wrap4_s1_clk",
	"gcc_qupv3_wrap4_s2_clk",
	"gcc_qupv3_wrap4_s3_clk",
	"gcc_qupv3_wrap4_s4_clk",
	"gcc_qupv3_wrap_1_m_axi_clk",
	"gcc_qupv3_wrap_1_s_ahb_clk",
	"gcc_qupv3_wrap_2_m_ahb_clk",
	"gcc_qupv3_wrap_2_s_ahb_clk",
	"gcc_qupv3_wrap_3_m_ahb_clk",
	"gcc_qupv3_wrap_3_s_ahb_clk",
	"gcc_qupv3_wrap_4_m_ahb_clk",
	"gcc_qupv3_wrap_4_s_ahb_clk",
	"gcc_sdcc2_ahb_clk",
	"gcc_sdcc2_apps_clk",
	"gcc_sdcc4_ahb_clk",
	"gcc_sdcc4_apps_clk",
	"gcc_ufs_phy_ahb_clk",
	"gcc_ufs_phy_axi_clk",
	"gcc_ufs_phy_ice_core_clk",
	"gcc_ufs_phy_phy_aux_clk",
	"gcc_ufs_phy_rx_symbol_0_clk",
	"gcc_ufs_phy_rx_symbol_1_clk",
	"gcc_ufs_phy_tx_symbol_0_clk",
	"gcc_ufs_phy_unipro_5_core_clk",
	"gcc_usb30_prim_master_clk",
	"gcc_usb30_prim_mock_utmi_clk",
	"gcc_usb30_prim_sleep_clk",
	"gcc_usb3_prim_phy_aux_clk",
	"gcc_usb3_prim_phy_com_aux_clk",
	"gcc_usb3_prim_phy_pipe_clk",
	"gcc_video_axi0_clk",
	"gcc_video_axi0c_clk",
	"gpu_cc_debug_mux",
	"mc_cc_debug_mux",
	"measure_only_cnoc_clk",
	"measure_only_gcc_cam_bist_mclk_ahb_clk",
	"measure_only_gcc_camera_ahb_clk",
	"measure_only_gcc_camera_rsc_core_clk",
	"measure_only_gcc_camera_xo_clk",
	"measure_only_gcc_eva_ahb_clk",
	"measure_only_gcc_eva_xo_clk",
	"measure_only_gcc_gpu_cfg_ahb_clk",
	"measure_only_gcc_gpu_rsc_core_clk",
	"measure_only_gcc_pcie_1_rsc_core_clk",
	"measure_only_gcc_pcie_link_xo_clk",
	"measure_only_gcc_pcie_rsc_core_clk",
	"measure_only_gcc_pcie_rscc_cfg_ahb_clk",
	"measure_only_gcc_pcie_rscc_xo_clk",
	"measure_only_gcc_video_ahb_clk",
	"measure_only_gcc_video_xo_clk",
	"measure_only_ipa_2x_clk",
	"measure_only_memnoc_clk",
	"measure_only_pcie_0_pipe_clk",
	"measure_only_pcie_1_pipe_clk",
	"measure_only_snoc_clk",
	"measure_only_ufs_phy_rx_symbol_0_clk",
	"measure_only_ufs_phy_rx_symbol_1_clk",
	"measure_only_ufs_phy_tx_symbol_0_clk",
	"measure_only_usb3_phy_wrapper_gcc_usb30_pipe_clk",
	"video_cc_debug_mux",
};

static int gcc_debug_mux_sels[] = {
	0x173,		/* apss_cc_debug_mux */
	0x7C,		/* cam_bist_mclk_cc_debug_mux */
	0x7A,		/* cam_cc_debug_mux */
	0x92,		/* eva_cc_debug_mux */
	0x49,		/* gcc_aggre_noc_pcie_axi_clk */
	0x4A,		/* gcc_aggre_stardustnoc_usb3_prim_axi_clk */
	0x4B,		/* gcc_aggre_ufs_phy_axi_clk */
	0x10C,		/* gcc_boot_rom_ahb_clk */
	0x76,		/* gcc_camera_hf_axi_clk */
	0x77,		/* gcc_camera_sf_axi_clk */
	0x34,		/* gcc_cfg_noc_pcie_anoc_ahb_clk */
	0x22,		/* gcc_cfg_noc_usb3_prim_axi_clk */
	0x1D,		/* gcc_cnoc_pcie_sf_axi_clk */
	0x8F,		/* gcc_eva_axi0_clk */
	0x90,		/* gcc_eva_axi0c_clk */
	0x184,		/* gcc_gp1_clk */
	0x185,		/* gcc_gp2_clk */
	0x186,		/* gcc_gp3_clk */
	0x1DA,		/* gcc_gpu_gemnoc_gfx_clk */
	0x1DE,		/* gcc_gpu_gpll0_clk_src */
	0x1DF,		/* gcc_gpu_gpll0_div_clk_src */
	0x18C,		/* gcc_pcie_0_aux_clk */
	0x18B,		/* gcc_pcie_0_cfg_ahb_clk */
	0x18A,		/* gcc_pcie_0_mstr_axi_clk */
	0x18D,		/* gcc_pcie_0_phy_aux_clk */
	0x190,		/* gcc_pcie_0_phy_rchng_clk */
	0x18F,		/* gcc_pcie_0_pipe_clk */
	0x18E,		/* gcc_pcie_0_pipe_div2_clk */
	0x189,		/* gcc_pcie_0_slv_axi_clk */
	0x188,		/* gcc_pcie_0_slv_q2a_axi_clk */
	0x198,		/* gcc_pcie_1_aux_clk */
	0x197,		/* gcc_pcie_1_cfg_ahb_clk */
	0x196,		/* gcc_pcie_1_mstr_axi_clk */
	0x199,		/* gcc_pcie_1_phy_aux_clk */
	0x19C,		/* gcc_pcie_1_phy_rchng_clk */
	0x19B,		/* gcc_pcie_1_pipe_clk */
	0x19A,		/* gcc_pcie_1_pipe_div2_clk */
	0x195,		/* gcc_pcie_1_slv_axi_clk */
	0x194,		/* gcc_pcie_1_slv_q2a_axi_clk */
	0x120,		/* gcc_pcie_link_ahb_clk */
	0xFB,		/* gcc_pdm2_clk */
	0xF9,		/* gcc_pdm_ahb_clk */
	0xFA,		/* gcc_pdm_xo4_clk */
	0xC9,		/* gcc_qupv3_i2c_core_clk */
	0xCA,		/* gcc_qupv3_i2c_s0_clk */
	0xCB,		/* gcc_qupv3_i2c_s1_clk */
	0xCC,		/* gcc_qupv3_i2c_s2_clk */
	0xCD,		/* gcc_qupv3_i2c_s3_clk */
	0xCE,		/* gcc_qupv3_i2c_s4_clk */
	0xC8,		/* gcc_qupv3_i2c_s_ahb_clk */
	0xD2,		/* gcc_qupv3_wrap1_core_2x_clk */
	0xD1,		/* gcc_qupv3_wrap1_core_clk */
	0xDB,		/* gcc_qupv3_wrap1_qspi_ref_clk */
	0xD3,		/* gcc_qupv3_wrap1_s0_clk */
	0xD4,		/* gcc_qupv3_wrap1_s1_clk */
	0xD5,		/* gcc_qupv3_wrap1_s2_clk */
	0xD6,		/* gcc_qupv3_wrap1_s3_clk */
	0xD7,		/* gcc_qupv3_wrap1_s4_clk */
	0xD8,		/* gcc_qupv3_wrap1_s5_clk */
	0xD9,		/* gcc_qupv3_wrap1_s6_clk */
	0xDA,		/* gcc_qupv3_wrap1_s7_clk */
	0xDF,		/* gcc_qupv3_wrap2_core_2x_clk */
	0xDE,		/* gcc_qupv3_wrap2_core_clk */
	0xE0,		/* gcc_qupv3_wrap2_s0_clk */
	0xE1,		/* gcc_qupv3_wrap2_s1_clk */
	0xE2,		/* gcc_qupv3_wrap2_s2_clk */
	0xE3,		/* gcc_qupv3_wrap2_s3_clk */
	0xE4,		/* gcc_qupv3_wrap2_s4_clk */
	0xE8,		/* gcc_qupv3_wrap3_core_2x_clk */
	0xE7,		/* gcc_qupv3_wrap3_core_clk */
	0xEF,		/* gcc_qupv3_wrap3_qspi_ref_clk */
	0xE9,		/* gcc_qupv3_wrap3_s0_clk */
	0xEA,		/* gcc_qupv3_wrap3_s1_clk */
	0xEB,		/* gcc_qupv3_wrap3_s2_clk */
	0xEC,		/* gcc_qupv3_wrap3_s3_clk */
	0xED,		/* gcc_qupv3_wrap3_s4_clk */
	0xEE,		/* gcc_qupv3_wrap3_s5_clk */
	0xF3,		/* gcc_qupv3_wrap4_core_2x_clk */
	0xF2,		/* gcc_qupv3_wrap4_core_clk */
	0xF4,		/* gcc_qupv3_wrap4_s0_clk */
	0xF5,		/* gcc_qupv3_wrap4_s1_clk */
	0xF6,		/* gcc_qupv3_wrap4_s2_clk */
	0xF7,		/* gcc_qupv3_wrap4_s3_clk */
	0xF8,		/* gcc_qupv3_wrap4_s4_clk */
	0xCF,		/* gcc_qupv3_wrap_1_m_axi_clk */
	0xD0,		/* gcc_qupv3_wrap_1_s_ahb_clk */
	0xDC,		/* gcc_qupv3_wrap_2_m_ahb_clk */
	0xDD,		/* gcc_qupv3_wrap_2_s_ahb_clk */
	0xE5,		/* gcc_qupv3_wrap_3_m_ahb_clk */
	0xE6,		/* gcc_qupv3_wrap_3_s_ahb_clk */
	0xF0,		/* gcc_qupv3_wrap_4_m_ahb_clk */
	0xF1,		/* gcc_qupv3_wrap_4_s_ahb_clk */
	0xC3,		/* gcc_sdcc2_ahb_clk */
	0xC2,		/* gcc_sdcc2_apps_clk */
	0xC6,		/* gcc_sdcc4_ahb_clk */
	0xC5,		/* gcc_sdcc4_apps_clk */
	0x1A1,		/* gcc_ufs_phy_ahb_clk */
	0x1A0,		/* gcc_ufs_phy_axi_clk */
	0x1A7,		/* gcc_ufs_phy_ice_core_clk */
	0x1A8,		/* gcc_ufs_phy_phy_aux_clk */
	0x1A3,		/* gcc_ufs_phy_rx_symbol_0_clk */
	0x1A9,		/* gcc_ufs_phy_rx_symbol_1_clk */
	0x1A2,		/* gcc_ufs_phy_tx_symbol_0_clk */
	0x1A6,		/* gcc_ufs_phy_unipro_5_core_clk */
	0xB5,		/* gcc_usb30_prim_master_clk */
	0xB7,		/* gcc_usb30_prim_mock_utmi_clk */
	0xB6,		/* gcc_usb30_prim_sleep_clk */
	0xB9,		/* gcc_usb3_prim_phy_aux_clk */
	0xBA,		/* gcc_usb3_prim_phy_com_aux_clk */
	0xBB,		/* gcc_usb3_prim_phy_pipe_clk */
	0x8A,		/* gcc_video_axi0_clk */
	0x8B,		/* gcc_video_axi0c_clk */
	0x1D9,		/* gpu_cc_debug_mux */
	0x13E,		/* mc_cc_debug_mux */
	0x17,		/* measure_only_cnoc_clk */
	0x7B,		/* measure_only_gcc_cam_bist_mclk_ahb_clk */
	0x72,		/* measure_only_gcc_camera_ahb_clk */
	0x79,		/* measure_only_gcc_camera_rsc_core_clk */
	0x78,		/* measure_only_gcc_camera_xo_clk */
	0x8E,		/* measure_only_gcc_eva_ahb_clk */
	0x91,		/* measure_only_gcc_eva_xo_clk */
	0x1D6,		/* measure_only_gcc_gpu_cfg_ahb_clk */
	0x1DC,		/* measure_only_gcc_gpu_rsc_core_clk */
	0x19D,		/* measure_only_gcc_pcie_1_rsc_core_clk */
	0x121,		/* measure_only_gcc_pcie_link_xo_clk */
	0x191,		/* measure_only_gcc_pcie_rsc_core_clk */
	0x1ED,		/* measure_only_gcc_pcie_rscc_cfg_ahb_clk */
	0x1EE,		/* measure_only_gcc_pcie_rscc_xo_clk */
	0x85,		/* measure_only_gcc_video_ahb_clk */
	0x8C,		/* measure_only_gcc_video_xo_clk */
	0x1BE,		/* measure_only_ipa_2x_clk */
	0x131,		/* measure_only_memnoc_clk */
	0x192,		/* measure_only_pcie_0_pipe_clk */
	0x19E,		/* measure_only_pcie_1_pipe_clk */
	0xB,		/* measure_only_snoc_clk */
	0x1A5,		/* measure_only_ufs_phy_rx_symbol_0_clk */
	0x1AB,		/* measure_only_ufs_phy_rx_symbol_1_clk */
	0x1A4,		/* measure_only_ufs_phy_tx_symbol_0_clk */
	0xBF,		/* measure_only_usb3_phy_wrapper_gcc_usb30_pipe_clk */
	0x8D,		/* video_cc_debug_mux */
};

static struct clk_debug_mux gcc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x62024,
	.post_div_offset = 0x62000,
	.cbcr_offset = 0x62004,
	.src_sel_mask = 0x3FF,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 2,
	.mux_sels = gcc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(gcc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "gcc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = gcc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(gcc_debug_mux_parent_names),
	},
};

static const char *const gpu_cc_debug_mux_parent_names[] = {
	"gpu_cc_ahb_clk",
	"gpu_cc_cx_accu_shift_clk",
	"gpu_cc_cx_gmu_clk",
	"gpu_cc_cxo_clk",
	"gpu_cc_demet_clk",
	"gpu_cc_dpm_clk",
	"gpu_cc_ff_mxg_clk",
	"gpu_cc_freq_measure_clk",
	"gpu_cc_gx_accu_shift_clk",
	"gpu_cc_hub_aon_clk",
	"gpu_cc_hub_cx_int_clk",
	"gpu_cc_memnoc_gfx_clk",
	"gpu_cc_mxg_ahb_clk",
	"gpu_cc_mxg_xo_clk",
	"gpu_cc_sleep_clk",
	"gx_clkctl_debug_mux",
	"measure_only_gpu_cc_cb_clk",
	"measure_only_gpu_cc_cxo_aon_clk",
	"measure_only_gpu_cc_rscc_hub_aon_clk",
	"measure_only_gpu_cc_rscc_xo_aon_clk",
};

static int gpu_cc_debug_mux_sels[] = {
	0x14,		/* gpu_cc_ahb_clk */
	0x20,		/* gpu_cc_cx_accu_shift_clk */
	0x1A,		/* gpu_cc_cx_gmu_clk */
	0x1B,		/* gpu_cc_cxo_clk */
	0x10,		/* gpu_cc_demet_clk */
	0x21,		/* gpu_cc_dpm_clk */
	0x29,		/* gpu_cc_ff_mxg_clk */
	0xF,		/* gpu_cc_freq_measure_clk */
	0x12,		/* gpu_cc_gx_accu_shift_clk */
	0x28,		/* gpu_cc_hub_aon_clk */
	0x1C,		/* gpu_cc_hub_cx_int_clk */
	0x1D,		/* gpu_cc_memnoc_gfx_clk */
	0x2A,		/* gpu_cc_mxg_ahb_clk */
	0x2F,		/* gpu_cc_mxg_xo_clk */
	0x18,		/* gpu_cc_sleep_clk */
	0xB,		/* gx_clkctl_debug_mux */
	0x26,		/* measure_only_gpu_cc_cb_clk */
	0xE,		/* measure_only_gpu_cc_cxo_aon_clk */
	0x27,		/* measure_only_gpu_cc_rscc_hub_aon_clk */
	0xD,		/* measure_only_gpu_cc_rscc_xo_aon_clk */
};

static struct clk_debug_mux gpu_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x9564,
	.post_div_offset = 0x9278,
	.cbcr_offset = 0x9280,
	.src_sel_mask = 0xFF,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 2,
	.mux_sels = gpu_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(gpu_cc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "gpu_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = gpu_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(gpu_cc_debug_mux_parent_names),
	},
};

static const char *const gx_clkctl_debug_mux_parent_names[] = {
	"measure_only_gx_clkctl_acd_ahb_ff_clk",
	"measure_only_gx_clkctl_acd_gfx3d_clk",
	"measure_only_gx_clkctl_ahb_ff_clk",
	"measure_only_gx_clkctl_demet_clk",
	"measure_only_gx_clkctl_gx_gfx3d_clk",
	"measure_only_gx_clkctl_gx_gfx3d_rdvm_clk",
	"measure_only_gx_clkctl_mnd1x_gfx3d_clk",
	"measure_only_gx_clkctl_rcg_ahb_ff_clk",
};

static int gx_clkctl_debug_mux_sels[] = {
	0x15,		/* measure_only_gx_clkctl_acd_ahb_ff_clk */
	0x8,		/* measure_only_gx_clkctl_acd_gfx3d_clk */
	0x14,		/* measure_only_gx_clkctl_ahb_ff_clk */
	0x2,		/* measure_only_gx_clkctl_demet_clk */
	0x3,		/* measure_only_gx_clkctl_gx_gfx3d_clk */
	0x6,		/* measure_only_gx_clkctl_gx_gfx3d_rdvm_clk */
	0x7,		/* measure_only_gx_clkctl_mnd1x_gfx3d_clk */
	0x16,		/* measure_only_gx_clkctl_rcg_ahb_ff_clk */
};

static struct clk_debug_mux gx_clkctl_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x4144,
	.post_div_offset = U32_MAX,
	.cbcr_offset = 0x4088,
	.src_sel_mask = 0xFF,
	.src_sel_shift = 0,
	.post_div_mask = 0x1,
	.post_div_shift = 0,
	.post_div_val = 1,
	.mux_sels = gx_clkctl_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(gx_clkctl_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "gx_clkctl_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = gx_clkctl_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(gx_clkctl_debug_mux_parent_names),
	},
};

static const char *const video_cc_debug_mux_parent_names[] = {
	"measure_only_video_cc_ahb_clk",
	"measure_only_video_cc_cx_dbgch_xo_clk",
	"measure_only_video_cc_cx_xo_clk",
	"measure_only_video_cc_sleep_clk",
	"measure_only_video_cc_ts_xo_clk",
	"measure_only_video_cc_xo_clk",
	"video_cc_cx_axi0_clk",
	"video_cc_mvs0_clk",
	"video_cc_mvs0_shift_clk",
	"video_cc_mvs0_vpp0_clk",
	"video_cc_mvs0_vpp0_vpp1_gating_clk",
	"video_cc_mvs0_vpp1_clk",
	"video_cc_mvs0a_clk",
	"video_cc_mvs0b_clk",
	"video_cc_mvs0c_clk",
	"video_cc_mvs0c_ctl_freerun_clk",
	"video_cc_mvs0c_debug_clk",
	"video_cc_mvs0c_freerun_clk",
	"video_cc_mvs0c_shift_clk",
};

static int video_cc_debug_mux_sels[] = {
	0x17,		/* measure_only_video_cc_ahb_clk */
	0x1F,		/* measure_only_video_cc_cx_dbgch_xo_clk */
	0x1E,		/* measure_only_video_cc_cx_xo_clk */
	0x1D,		/* measure_only_video_cc_sleep_clk */
	0x19,		/* measure_only_video_cc_ts_xo_clk */
	0x18,		/* measure_only_video_cc_xo_clk */
	0x20,		/* video_cc_cx_axi0_clk */
	0xC,		/* video_cc_mvs0_clk */
	0x1B,		/* video_cc_mvs0_shift_clk */
	0x10,		/* video_cc_mvs0_vpp0_clk */
	0xB,		/* video_cc_mvs0_vpp0_vpp1_gating_clk */
	0xE,		/* video_cc_mvs0_vpp1_clk */
	0x7,		/* video_cc_mvs0a_clk */
	0x9,		/* video_cc_mvs0b_clk */
	0x13,		/* video_cc_mvs0c_clk */
	0x15,		/* video_cc_mvs0c_ctl_freerun_clk */
	0x12,		/* video_cc_mvs0c_debug_clk */
	0x14,		/* video_cc_mvs0c_freerun_clk */
	0x1C,		/* video_cc_mvs0c_shift_clk */
};

static struct clk_debug_mux video_cc_debug_mux = {
	.priv = &debug_mux_priv,
	.debug_offset = 0x9A4C,
	.post_div_offset = 0x816C,
	.cbcr_offset = 0x8170,
	.src_sel_mask = 0x3F,
	.src_sel_shift = 0,
	.post_div_mask = 0xF,
	.post_div_shift = 0,
	.post_div_val = 3,
	.mux_sels = video_cc_debug_mux_sels,
	.num_mux_sels = ARRAY_SIZE(video_cc_debug_mux_sels),
	.hw.init = &(const struct clk_init_data){
		.name = "video_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = video_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(video_cc_debug_mux_parent_names),
	},
};

static const char *const mc_cc_debug_mux_parent_names[] = {
	"measure_only_mccc_clk",
};

static struct clk_debug_mux mc_cc_debug_mux = {
	.period_offset = 0x50,
	.hw.init = &(struct clk_init_data){
		.name = "mc_cc_debug_mux",
		.ops = &clk_debug_mux_ops,
		.parent_names = mc_cc_debug_mux_parent_names,
		.num_parents = ARRAY_SIZE(mc_cc_debug_mux_parent_names),
	},
};

static struct mux_regmap_names mux_list[] = {
	{ .mux = &mc_cc_debug_mux, .regmap_name = "qcom,mccc" },
	{ .mux = &video_cc_debug_mux, .regmap_name = "qcom,videocc" },
	{ .mux = &gx_clkctl_debug_mux, .regmap_name = "qcom,gxclkctl" },
	{ .mux = &gpu_cc_debug_mux, .regmap_name = "qcom,gpucc" },
	{ .mux = &eva_cc_debug_mux, .regmap_name = "qcom,evacc" },
	{ .mux = &cam_cc_debug_mux, .regmap_name = "qcom,camcc" },
	{ .mux = &cam_bist_mclk_cc_debug_mux, .regmap_name = "qcom,cambistmclkcc" },
	{ .mux = &ncc_cc_cg2_debug_mux, .regmap_name = "qcom,ncccccg2" },
	{ .mux = &ncc_cc_cg1_debug_mux, .regmap_name = "qcom,ncccccg1" },
	{ .mux = &ncc_cc_cg0_debug_mux, .regmap_name = "qcom,ncccccg0" },
	{ .mux = &ncc_cc_debug_mux, .regmap_name = "qcom,ncccc" },
	{ .mux = &apss_cc_debug_mux, .regmap_name = "qcom,apsscc" },
	{ .mux = &gcc_debug_mux, .regmap_name = "qcom,gcc" },
};

static struct clk_dummy measure_only_cam_bist_mclk_cc_sleep_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_bist_mclk_cc_sleep_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_camnoc_dcd_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_camnoc_dcd_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_cx_gdsc_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_cx_gdsc_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_drv_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_drv_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_drv_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_drv_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_gdsc_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_gdsc_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_sleep_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_sleep_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cam_cc_titan_camnoc_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cam_cc_titan_camnoc_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_cnoc_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_cnoc_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_eva_cc_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_eva_cc_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_eva_cc_cx_dbgch_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_eva_cc_cx_dbgch_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_eva_cc_cx_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_eva_cc_cx_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_eva_cc_sleep_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_eva_cc_sleep_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_eva_cc_ts_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_eva_cc_ts_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_eva_cc_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_eva_cc_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_cam_bist_mclk_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_cam_bist_mclk_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_camera_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_camera_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_camera_rsc_core_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_camera_rsc_core_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_camera_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_camera_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_eva_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_eva_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_eva_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_eva_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_gpu_cfg_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_gpu_cfg_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_gpu_rsc_core_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_gpu_rsc_core_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_pcie_1_rsc_core_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_pcie_1_rsc_core_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_pcie_link_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_pcie_link_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_pcie_rsc_core_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_pcie_rsc_core_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_pcie_rscc_cfg_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_pcie_rscc_cfg_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_pcie_rscc_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_pcie_rscc_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_video_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_video_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gcc_video_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gcc_video_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gpu_cc_cb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gpu_cc_cb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gpu_cc_cxo_aon_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gpu_cc_cxo_aon_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gpu_cc_rscc_hub_aon_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gpu_cc_rscc_hub_aon_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gpu_cc_rscc_xo_aon_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gpu_cc_rscc_xo_aon_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_acd_ahb_ff_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_acd_ahb_ff_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_acd_gfx3d_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_acd_gfx3d_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_ahb_ff_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_ahb_ff_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_demet_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_demet_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_gx_gfx3d_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_gx_gfx3d_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_gx_gfx3d_rdvm_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_gx_gfx3d_rdvm_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_mnd1x_gfx3d_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_mnd1x_gfx3d_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_gx_clkctl_rcg_ahb_ff_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_gx_clkctl_rcg_ahb_ff_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ipa_2x_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ipa_2x_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_mccc_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_mccc_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_memnoc_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_memnoc_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ncc0_cg0_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ncc0_cg0_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ncc0_cg1_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ncc0_cg1_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ncc0_cg2_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ncc0_cg2_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_pcie_0_pipe_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_pcie_0_pipe_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_pcie_1_pipe_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_pcie_1_pipe_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_snoc_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_snoc_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ufs_phy_rx_symbol_0_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ufs_phy_rx_symbol_0_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ufs_phy_rx_symbol_1_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ufs_phy_rx_symbol_1_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_ufs_phy_tx_symbol_0_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_ufs_phy_tx_symbol_0_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_usb3_phy_wrapper_gcc_usb30_pipe_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_usb3_phy_wrapper_gcc_usb30_pipe_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_video_cc_ahb_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_video_cc_ahb_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_video_cc_cx_dbgch_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_video_cc_cx_dbgch_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_video_cc_cx_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_video_cc_cx_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_video_cc_sleep_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_video_cc_sleep_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_video_cc_ts_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_video_cc_ts_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_dummy measure_only_video_cc_xo_clk = {
	.rrate = 1000,
	.hw.init = &(const struct clk_init_data){
		.name = "measure_only_video_cc_xo_clk",
		.ops = &clk_dummy_ops,
	},
};

static struct clk_hw *debugcc_art_hws[] = {
	&measure_only_cam_bist_mclk_cc_sleep_clk.hw,
	&measure_only_cam_cc_camnoc_dcd_xo_clk.hw,
	&measure_only_cam_cc_cx_gdsc_clk.hw,
	&measure_only_cam_cc_drv_ahb_clk.hw,
	&measure_only_cam_cc_drv_xo_clk.hw,
	&measure_only_cam_cc_gdsc_clk.hw,
	&measure_only_cam_cc_sleep_clk.hw,
	&measure_only_cam_cc_titan_camnoc_xo_clk.hw,
	&measure_only_cnoc_clk.hw,
	&measure_only_eva_cc_ahb_clk.hw,
	&measure_only_eva_cc_cx_dbgch_xo_clk.hw,
	&measure_only_eva_cc_cx_xo_clk.hw,
	&measure_only_eva_cc_sleep_clk.hw,
	&measure_only_eva_cc_ts_xo_clk.hw,
	&measure_only_eva_cc_xo_clk.hw,
	&measure_only_gcc_cam_bist_mclk_ahb_clk.hw,
	&measure_only_gcc_camera_ahb_clk.hw,
	&measure_only_gcc_camera_rsc_core_clk.hw,
	&measure_only_gcc_camera_xo_clk.hw,
	&measure_only_gcc_eva_ahb_clk.hw,
	&measure_only_gcc_eva_xo_clk.hw,
	&measure_only_gcc_gpu_cfg_ahb_clk.hw,
	&measure_only_gcc_gpu_rsc_core_clk.hw,
	&measure_only_gcc_pcie_1_rsc_core_clk.hw,
	&measure_only_gcc_pcie_link_xo_clk.hw,
	&measure_only_gcc_pcie_rsc_core_clk.hw,
	&measure_only_gcc_pcie_rscc_cfg_ahb_clk.hw,
	&measure_only_gcc_pcie_rscc_xo_clk.hw,
	&measure_only_gcc_video_ahb_clk.hw,
	&measure_only_gcc_video_xo_clk.hw,
	&measure_only_gpu_cc_cb_clk.hw,
	&measure_only_gpu_cc_cxo_aon_clk.hw,
	&measure_only_gpu_cc_rscc_hub_aon_clk.hw,
	&measure_only_gpu_cc_rscc_xo_aon_clk.hw,
	&measure_only_gx_clkctl_acd_ahb_ff_clk.hw,
	&measure_only_gx_clkctl_acd_gfx3d_clk.hw,
	&measure_only_gx_clkctl_ahb_ff_clk.hw,
	&measure_only_gx_clkctl_demet_clk.hw,
	&measure_only_gx_clkctl_gx_gfx3d_clk.hw,
	&measure_only_gx_clkctl_gx_gfx3d_rdvm_clk.hw,
	&measure_only_gx_clkctl_mnd1x_gfx3d_clk.hw,
	&measure_only_gx_clkctl_rcg_ahb_ff_clk.hw,
	&measure_only_ipa_2x_clk.hw,
	&measure_only_mccc_clk.hw,
	&measure_only_memnoc_clk.hw,
	&measure_only_ncc0_cg0_clk.hw,
	&measure_only_ncc0_cg1_clk.hw,
	&measure_only_ncc0_cg2_clk.hw,
	&measure_only_pcie_0_pipe_clk.hw,
	&measure_only_pcie_1_pipe_clk.hw,
	&measure_only_snoc_clk.hw,
	&measure_only_ufs_phy_rx_symbol_0_clk.hw,
	&measure_only_ufs_phy_rx_symbol_1_clk.hw,
	&measure_only_ufs_phy_tx_symbol_0_clk.hw,
	&measure_only_usb3_phy_wrapper_gcc_usb30_pipe_clk.hw,
	&measure_only_video_cc_ahb_clk.hw,
	&measure_only_video_cc_cx_dbgch_xo_clk.hw,
	&measure_only_video_cc_cx_xo_clk.hw,
	&measure_only_video_cc_sleep_clk.hw,
	&measure_only_video_cc_ts_xo_clk.hw,
	&measure_only_video_cc_xo_clk.hw,
};

static const struct of_device_id clk_debug_match_table[] = {
	{ .compatible = "qcom,art-debugcc" },
	{ }
};

static int clk_debug_art_probe(struct platform_device *pdev)
{
	struct clk *clk;
	int ret = 0, i;

	BUILD_BUG_ON(ARRAY_SIZE(apss_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(apss_cc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(ncc_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(ncc_cc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(ncc_cc_cg0_debug_mux_parent_names) !=
		ARRAY_SIZE(ncc_cc_cg0_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(ncc_cc_cg1_debug_mux_parent_names) !=
		ARRAY_SIZE(ncc_cc_cg1_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(ncc_cc_cg2_debug_mux_parent_names) !=
		ARRAY_SIZE(ncc_cc_cg2_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(cam_bist_mclk_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(cam_bist_mclk_cc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(cam_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(cam_cc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(eva_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(eva_cc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(gcc_debug_mux_parent_names) != ARRAY_SIZE(gcc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(gpu_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(gpu_cc_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(gx_clkctl_debug_mux_parent_names) !=
		ARRAY_SIZE(gx_clkctl_debug_mux_sels));
	BUILD_BUG_ON(ARRAY_SIZE(video_cc_debug_mux_parent_names) !=
		ARRAY_SIZE(video_cc_debug_mux_sels));

	clk = devm_clk_get(&pdev->dev, "xo_clk_src");
	if (IS_ERR(clk)) {
		if (PTR_ERR(clk) != -EPROBE_DEFER)
			dev_err(&pdev->dev, "Unable to get xo clock\n");
		return PTR_ERR(clk);
	}

	debug_mux_priv.cxo = clk;

	for (i = 0; i < ARRAY_SIZE(mux_list); i++) {
		if (IS_ERR_OR_NULL(mux_list[i].mux->regmap)) {
			ret = map_debug_bases(pdev, mux_list[i].regmap_name,
					      mux_list[i].mux);
			if (ret == -EBADR)
				continue;
			else if (ret)
				return ret;
		}
	}

	for (i = 0; i < ARRAY_SIZE(debugcc_art_hws); i++) {
		clk = devm_clk_register(&pdev->dev, debugcc_art_hws[i]);
		if (IS_ERR(clk)) {
			dev_err(&pdev->dev, "Unable to register %s, err:(%ld)\n",
				qcom_clk_hw_get_name(debugcc_art_hws[i]),
				PTR_ERR(clk));
			return PTR_ERR(clk);
		}
	}

	for (i = 0; i < ARRAY_SIZE(mux_list); i++) {
		ret = devm_clk_register_debug_mux(&pdev->dev, mux_list[i].mux);
		if (ret) {
			dev_err(&pdev->dev, "Unable to register mux clk %s, err:(%d)\n",
				qcom_clk_hw_get_name(&mux_list[i].mux->hw),
				ret);
			return ret;
		}
	}

	ret = clk_debug_measure_register(&gcc_debug_mux.hw);
	if (ret) {
		dev_err(&pdev->dev, "Could not register Measure clocks\n");
		return ret;
	}

	dev_info(&pdev->dev, "Registered debug measure clocks\n");

	return ret;
}

static struct platform_driver clk_debug_driver = {
	.probe = clk_debug_art_probe,
	.driver = {
		.name = "art-debugcc",
		.of_match_table = clk_debug_match_table,
	},
};

static int __init clk_debug_art_init(void)
{
	return platform_driver_register(&clk_debug_driver);
}
fs_initcall(clk_debug_art_init);

MODULE_DESCRIPTION("QTI DEBUG CC ART Driver");
MODULE_LICENSE("GPL");
