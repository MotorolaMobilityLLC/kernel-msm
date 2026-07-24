// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include "phy-qcom-ufs-qmp-v5-art.h"

#define UFS_PHY_NAME "ufs_phy_qmp_v5_art"

static inline void ufs_qcom_phy_qmp_v5_start_serdes(struct ufs_qcom_phy *phy);
static int ufs_qcom_phy_qmp_v5_is_pcs_ready(struct ufs_qcom_phy *phy_common);

static void ufs_qcom_phy_bsp_tuning(struct ufs_qcom_phy *ufs_qcom_phy)
{
	struct device *dev = ufs_qcom_phy->dev;
	struct phy_tuning_entry *entries;
	int i;

	if (!ufs_qcom_phy->tuning.entries)
		return;

	entries = ufs_qcom_phy->tuning.entries;
	for (i = 0; i < ufs_qcom_phy->tuning.count; i++) {
		/* device_id == 0 means apply the setting for all vendors */
		if (!entries[i].device_id ||
			entries[i].device_id == ufs_qcom_phy->device_id) {
			writel_relaxed(entries[i].tuning_val,
				ufs_qcom_phy->mmio + entries[i].reg_offset);
			dev_dbg(dev, "ufs phy tuning: offset=0x%x, val=0x%x\n",
				entries[i].reg_offset, entries[i].tuning_val);
		}
	}
}

static int ufs_qcom_phy_qmp_v5_phy_calibrate(struct phy *generic_phy)
{
	struct ufs_qcom_phy *ufs_qcom_phy = get_ufs_qcom_phy(generic_phy);
	struct device *dev = ufs_qcom_phy->dev;
	int submode;
	int err;

	err = reset_control_assert(ufs_qcom_phy->ufs_reset);
	if (err) {
		dev_err(dev, "Failed to assert UFS PHY reset %d\n", err);
		goto out;
	}

	submode = ufs_qcom_phy->submode;
	if (submode != UFS_QCOM_PHY_SUBMODE_G5 &&
		submode != UFS_QCOM_PHY_SUBMODE_G6) {
		dev_err(dev, "%s: unsupported submode.\n", __func__);
		return -EOPNOTSUPP;
	}

	writel_relaxed(0x01, ufs_qcom_phy->mmio + UFS_PHY_SW_RESET);
	/* Ensure PHY is in reset before writing PHY calibration data */
	wmb();

	/* Same PHY HSG6 settings are used for HSG5 */
	ufs_qcom_phy_write_tbl(ufs_qcom_phy, phy_cal_table_g6,
			       ARRAY_SIZE(phy_cal_table_g6));

	if (ufs_qcom_phy->lanes_per_direction == 2)
		ufs_qcom_phy_write_tbl(ufs_qcom_phy,
				phy_cal_table_2nd_lane,
				ARRAY_SIZE(phy_cal_table_2nd_lane));

	ufs_qcom_phy_bsp_tuning(ufs_qcom_phy);

	writel_relaxed(0x00, ufs_qcom_phy->mmio + UFS_PHY_SW_RESET);
	/* flush buffered writes */
	wmb();

	ufs_qcom_phy->tx_hs_equalizer_configured = false;

	err = reset_control_deassert(ufs_qcom_phy->ufs_reset);
	if (err) {
		dev_err(dev, "Failed to deassert UFS PHY reset %d\n", err);
		goto out;
	}

	ufs_qcom_phy_qmp_v5_start_serdes(ufs_qcom_phy);

	err = ufs_qcom_phy_qmp_v5_is_pcs_ready(ufs_qcom_phy);

out:
	return err;
}

static int ufs_qcom_phy_qmp_v5_init(struct phy *generic_phy)
{
	struct ufs_qcom_phy_qmp_v5 *phy = phy_get_drvdata(generic_phy);
	struct ufs_qcom_phy *phy_common = &phy->common_cfg;
	int err;

	err = ufs_qcom_phy_init_clks(phy_common);
	if (err) {
		dev_err(phy_common->dev, "%s: ufs_qcom_phy_init_clks() failed %d\n",
			__func__, err);
		return err;
	}

	err = ufs_qcom_phy_init_vregulators(phy_common);
	if (err) {
		dev_err(phy_common->dev, "%s: ufs_qcom_phy_init_vregulators() failed %d\n",
			__func__, err);
		return err;
	}

	/* Optional */
	ufs_qcom_phy_get_reset(phy_common);

	if (!phy_common->vdd_phy_gdsc.reg)
		pm_runtime_enable(phy_common->dev);

	return 0;
}

static int ufs_qcom_phy_qmp_v5_exit(struct phy *generic_phy)
{
	return 0;
}

static
int ufs_qcom_phy_qmp_v5_set_mode(struct phy *generic_phy,
				   enum phy_mode mode, int submode)
{
	struct ufs_qcom_phy *phy_common = get_ufs_qcom_phy(generic_phy);

	phy_common->mode = PHY_MODE_INVALID;

	if (mode > 0)
		phy_common->mode = mode;

	phy_common->submode = submode;

	return 0;
}

static inline
void ufs_qcom_phy_qmp_v5_tx_pull_down_ctrl(struct ufs_qcom_phy *phy,
						bool enable)
{
	u32 temp;

	temp = readl_relaxed(phy->mmio + QSERDES_L0_RX_INTERFACE_MODE);
	if (enable)
		temp |= QSERDES_L0_RX_CLOCK_EDGE_BIT;
	else
		temp &= ~QSERDES_L0_RX_CLOCK_EDGE_BIT;
	writel_relaxed(temp, phy->mmio + QSERDES_L0_RX_INTERFACE_MODE);

	if (phy->lanes_per_direction == 1)
		goto out;

	temp = readl_relaxed(phy->mmio + QSERDES_L1_RX_INTERFACE_MODE);
	if (enable)
		temp |= QSERDES_L1_RX_CLOCK_EDGE_BIT;
	else
		temp &= ~QSERDES_L1_RX_CLOCK_EDGE_BIT;
	writel_relaxed(temp, phy->mmio + QSERDES_L1_RX_INTERFACE_MODE);

out:
	/* ensure register value is committed */
	mb();
}

static
void ufs_qcom_phy_qmp_v5_power_control(struct ufs_qcom_phy *phy,
					 bool power_ctrl)
{
	struct device *dev = phy->dev;
	int err;

	if (!power_ctrl) {
		writel(0x8, phy->mmio + QSERDES_L0_CDR_RESET_OVERRIDE);
		writel(0x8, phy->mmio + QSERDES_L1_CDR_RESET_OVERRIDE);
		/* Make sure DFE_RESET_MUX is set before going power OFF. */
		mb();

		/* apply analog power collapse */
		writel_relaxed(0x0, phy->mmio + UFS_PHY_POWER_DOWN_CONTROL);
		/*
		 * Make sure that PHY knows its analog rail is going to be
		 * powered OFF.
		 */
		mb();
		ufs_qcom_phy_qmp_v5_tx_pull_down_ctrl(phy, true);

		/*
		 * The Art's platform supports the retention of the PHY registers
		 * when the phy power is collapsed.
		 * Ensure the target's "gcc_ufs_phy_gdsc" DT entry has the support
		 * by having the "qcom,retain-regs" flag. The gdsc driver would
		 * enable the ufs phy retention support during its probe.
		 * Turn off the PHY gdsc here as the phy retention support is
		 * platform specific.
		 */
		if (phy->vdd_phy_gdsc.reg) {
			err = ufs_qcom_phy_disable_vreg(dev, &phy->vdd_phy_gdsc);
			if (err)
				dev_err(dev, "%s disable phy_gdsc err = %d\n",
				__func__, err);
		} else {
			pm_runtime_put_sync(dev);
		}
	} else {
		if (!phy->vdd_phy_gdsc.reg)
			pm_runtime_get_sync(dev);

		ufs_qcom_phy_qmp_v5_tx_pull_down_ctrl(phy, false);
		/* bring PHY out of analog power collapse */
		writel_relaxed(0x1, phy->mmio + UFS_PHY_POWER_DOWN_CONTROL);

		/*
		 * Before any transactions involving PHY, ensure PHY knows
		 * that it's analog rail is powered ON.
		 */
		mb();

		writel(0x0, phy->mmio + QSERDES_L0_CDR_RESET_OVERRIDE);
		writel(0x0, phy->mmio + QSERDES_L1_CDR_RESET_OVERRIDE);
		/* Make sure DFE_RESET_MUX is cleared before hibern8 exit. */
		mb();
	}
}

static inline
void ufs_qcom_phy_qmp_v5_tx_hs_equalizer_config(struct ufs_qcom_phy *phy)
{
	/* HSG5 de-emphasis setting 4 = -3.5db. HSG4 uses default setting */
	u32 value = TX_POST_EMP_MODE_1 | TX_POST_EMP_SETTING_HSG5_4;

	writel_relaxed(value, phy->mmio + UFS_PHY_TX_POST_EMP_G4_G5);
	/* Similar to wmb(), this read ensures the previous write has completed */
	readl_relaxed(phy->mmio + UFS_PHY_TX_POST_EMP_G4_G5);

	phy->tx_hs_equalizer_configured = true;
	/*
	 * Note:
	 * In case HS Gears 1-4 support de-emphasis setting, add the settings
	 * here as well as in the phy calibration setting.
	 */
}

static inline
void ufs_qcom_phy_qmp_v5_set_tx_lane_enable(struct ufs_qcom_phy *phy, u32 val)
{
	/*
	 * v5 PHY does not have TX_LANE_ENABLE register.
	 * Implement this function so as not to propagate error to caller.
	 */
}

static
void ufs_qcom_phy_qmp_v5_ctrl_rx_linecfg(struct ufs_qcom_phy *phy, bool ctrl)
{
	u32 temp;

	temp = readl_relaxed(phy->mmio + UFS_PHY_LINECFG_DISABLE);

	if (ctrl) /* enable RX LineCfg */
		temp &= ~UFS_PHY_RX_LINECFG_DISABLE_BIT;
	else /* disable RX LineCfg */
		temp |= UFS_PHY_RX_LINECFG_DISABLE_BIT;

	writel_relaxed(temp, phy->mmio + UFS_PHY_LINECFG_DISABLE);
	/* make sure that RX LineCfg config applied before we return */
	mb();
}

static inline void ufs_qcom_phy_qmp_v5_start_serdes(struct ufs_qcom_phy *phy)
{
	u32 tmp;

	tmp = readl_relaxed(phy->mmio + UFS_PHY_PHY_START);
	tmp &= ~MASK_SERDES_START;
	tmp |= (1 << OFFSET_SERDES_START);
	writel_relaxed(tmp, phy->mmio + UFS_PHY_PHY_START);
	/* Ensure register value is committed */
	mb();
}

static int ufs_qcom_phy_qmp_v5_is_pcs_ready(struct ufs_qcom_phy *phy_common)
{
	int err = 0;
	u32 val;

	err = readl_poll_timeout(phy_common->mmio + UFS_PHY_PCS_READY_STATUS,
		val, (val & MASK_PCS_READY), 10, 1000000);
	if (err) {
		dev_err(phy_common->dev, "%s: poll for pcs failed err = %d\n",
			__func__, err);
		goto out;
	}

out:
	return err;
}

static void ufs_qcom_phy_qmp_v5_dbg_register_dump(struct ufs_qcom_phy *phy)
{
	ufs_qcom_phy_dump_regs(phy, COM_BASE, COM_SIZE,
					"PHY QSERDES COM Registers ");
	ufs_qcom_phy_dump_regs(phy, PCS2_BASE, PCS2_SIZE,
					"PHY PCS2 Registers ");
	ufs_qcom_phy_dump_regs(phy, PHY_BASE, PHY_SIZE,
					"PHY Registers ");
	ufs_qcom_phy_dump_regs(phy, L0_BASE, L0_SIZE,
					"PHY L0 Registers ");
	ufs_qcom_phy_dump_regs(phy, L1_BASE, L1_SIZE,
					"PHY L1 Registers ");
}

static void ufs_qcom_phy_qmp_v5_dbg_register_save(struct ufs_qcom_phy *phy)
{
	ufs_qcom_phy_save_regs(phy, COM_BASE, COM_SIZE,
					"PHY QSERDES COM Registers ");
	ufs_qcom_phy_save_regs(phy, PCS2_BASE, PCS2_SIZE,
					"PHY PCS2 Registers ");
	ufs_qcom_phy_save_regs(phy, PHY_BASE, PHY_SIZE,
					"PHY Registers ");
	ufs_qcom_phy_save_regs(phy, L0_BASE, L0_SIZE,
					"PHY L0 Registers ");
	ufs_qcom_phy_save_regs(phy, L1_BASE, L1_SIZE,
					"PHY L1 Registers ");
}

static
void ufs_qcom_phy_qmp_v5_eom_pam4_eye_sel(struct ufs_qcom_phy *phy, u32 lane, u32 sel)
{
	u32 val = PAM4_EYE_SEL_MUX | PAM4_EYE_SEL_UPDT;
	u32 pam4_eye_sel = 0;

	/*
	 * Map one-hot eye selector to PAM4_EYE_SEL encoding:
	 * 2'b10: Upper eye (default)
	 * 2'b01: Middle eye
	 * 2'b00: Lower eye
	 */
	pam4_eye_sel = ((sel & 0b001) ? 0b01 : 0) | ((sel & 0b100) ? 0b10 : 0);

	val |= FIELD_PREP(PAM4_EYE_SEL_MASK, pam4_eye_sel);
	writel(val, phy->mmio + UFS_MEM_QSERDES_PAM4_EYE_SEL_CTRL(lane));

	val |= PAM4_EYE_SEL_UPDT_MUX;
	writel(val, phy->mmio + UFS_MEM_QSERDES_PAM4_EYE_SEL_CTRL(lane));

	val &= ~PAM4_EYE_SEL_UPDT_MUX;
	writel(val, phy->mmio + UFS_MEM_QSERDES_PAM4_EYE_SEL_CTRL(lane));
}

static
void ufs_qcom_phy_qmp_v5_eom_vstep_set(struct ufs_qcom_phy *phy, u32 lane, u32 dir, u32 vstep)
{
	u32 phy_dir_val = EOM_CTRL1_VTH_DIR_MUX | EOM_MODE_VTH_NO_DFE_IMPACT;
	u32 phy_vstep_val = AUXDATA_THRESH_BIN_MUX;

	phy_dir_val |= FIELD_PREP(EOM_CTRL1_VTH_DIR, dir);
	writel(phy_dir_val, phy->mmio + UFS_MEM_QSERDES_EOM_CTRL1(lane));

	phy_vstep_val |= FIELD_PREP(AUXDATA_THRESH_BIN_MASK, vstep);
	writel(phy_vstep_val, phy->mmio + UFS_MEM_QSERDES_AUXDATA_TB(lane));
}

static void ufs_qcom_phy_qmp_v5_eom_vstep_clear(struct ufs_qcom_phy *phy, u32 lane)
{
	writel(EOM_MODE_VTH_NO_DFE_IMPACT, phy->mmio + UFS_MEM_QSERDES_EOM_CTRL1(lane));
	writel(0, phy->mmio + UFS_MEM_QSERDES_AUXDATA_TB(lane));
}

static
u32 ufs_qcom_phy_qmp_v5_get_vth_status(struct ufs_qcom_phy *phy, u32 lane,
				       enum ufs_eom_eye_pos eye_pos)
{
	u32 reg = 0;

	switch (eye_pos) {
	case UFS_EOM_EYE_U:
		reg = FIELD_GET(PAM4_EYE_IDATA_VTH_MASK,
			readl_relaxed(phy->mmio + UFS_MEM_QSERDES_IDATA_H_VTH_STATUS(lane)));
		break;
	case UFS_EOM_EYE_L:
		reg = FIELD_GET(PAM4_EYE_IDATA_VTH_MASK,
			readl_relaxed(phy->mmio + UFS_MEM_QSERDES_IDATA_L_VTH_STATUS(lane)));
		break;
	default:
		dev_err(phy->dev, "%s: Invalid eye position %d\n", __func__, eye_pos);
		break;
	}

	return reg;
}

static const struct phy_ops ufs_qcom_phy_qmp_v5_phy_ops = {
	.init		= ufs_qcom_phy_qmp_v5_init,
	.exit		= ufs_qcom_phy_qmp_v5_exit,
	.power_on	= ufs_qcom_phy_power_on,
	.power_off	= ufs_qcom_phy_power_off,
	.set_mode	= ufs_qcom_phy_qmp_v5_set_mode,
	.calibrate	= ufs_qcom_phy_qmp_v5_phy_calibrate,
	.owner		= THIS_MODULE,
};

static struct ufs_qcom_phy_specific_ops phy_v5_ops = {
	.start_serdes		= ufs_qcom_phy_qmp_v5_start_serdes,
	.is_physical_coding_sublayer_ready = ufs_qcom_phy_qmp_v5_is_pcs_ready,
	.set_tx_lane_enable	= ufs_qcom_phy_qmp_v5_set_tx_lane_enable,
	.ctrl_rx_linecfg	= ufs_qcom_phy_qmp_v5_ctrl_rx_linecfg,
	.power_control		= ufs_qcom_phy_qmp_v5_power_control,
	.tx_hs_equalizer_config = ufs_qcom_phy_qmp_v5_tx_hs_equalizer_config,
	.dbg_register_dump	= ufs_qcom_phy_qmp_v5_dbg_register_dump,
	.dbg_register_save	= ufs_qcom_phy_qmp_v5_dbg_register_save,
	.eom_pam4_eye_sel	= ufs_qcom_phy_qmp_v5_eom_pam4_eye_sel,
	.eom_vstep_set		= ufs_qcom_phy_qmp_v5_eom_vstep_set,
	.eom_vstep_clear	= ufs_qcom_phy_qmp_v5_eom_vstep_clear,
	.get_vth_status		= ufs_qcom_phy_qmp_v5_get_vth_status,
};

static int ufs_qcom_phy_qmp_v5_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct phy *generic_phy;
	struct ufs_qcom_phy_qmp_v5 *phy;
	int err = 0;

	phy = devm_kzalloc(dev, sizeof(*phy), GFP_KERNEL);
	if (!phy) {
		err = -ENOMEM;
		goto out;
	}

	generic_phy = ufs_qcom_phy_generic_probe(pdev, &phy->common_cfg,
				&ufs_qcom_phy_qmp_v5_phy_ops, &phy_v5_ops);

	if (!generic_phy) {
		dev_err(dev, "%s: ufs_qcom_phy_generic_probe() failed\n",
			__func__);
		err = -EIO;
		goto out;
	}

	phy_set_drvdata(generic_phy, phy);

	strscpy(phy->common_cfg.name, UFS_PHY_NAME,
		sizeof(phy->common_cfg.name));

out:
	return err;
}

static const struct of_device_id ufs_qcom_phy_qmp_v5_of_match[] = {
	{.compatible = "qcom,ufs-phy-qmp-v5-art"},
	{},
};
MODULE_DEVICE_TABLE(of, ufs_qcom_phy_qmp_v5_of_match);

static struct platform_driver ufs_qcom_phy_qmp_v5_driver = {
	.probe = ufs_qcom_phy_qmp_v5_probe,
	.driver = {
		.of_match_table = ufs_qcom_phy_qmp_v5_of_match,
		.name = "ufs_qcom_phy_qmp_v5_art",
	},
};

module_platform_driver(ufs_qcom_phy_qmp_v5_driver);

MODULE_DESCRIPTION("Universal Flash Storage (UFS) QCOM PHY QMP v5 ART");
MODULE_LICENSE("GPL");
