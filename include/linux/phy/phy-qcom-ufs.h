/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2013-2021, Linux Foundation. All rights reserved.
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef PHY_QCOM_UFS_H_
#define PHY_QCOM_UFS_H_

struct phy;
struct seq_file;

enum ufs_eom_eye_pos {
	UFS_EOM_EYE_M,
	UFS_EOM_EYE_L,
	UFS_EOM_EYE_U,
};

void ufs_qcom_phy_ctrl_rx_linecfg(struct phy *generic_phy, bool ctrl);
void ufs_qcom_phy_set_tx_lane_enable(struct phy *generic_phy, u32 tx_lanes);
int ufs_qcom_phy_tx_hs_equalizer_config(struct phy *generic_phy);
int ufs_qcom_phy_get_tx_hs_equalizer(struct phy *generic_phy, u32 gear, u32 *val);
void ufs_qcom_phy_dbg_register_dump(struct phy *generic_phy);
void ufs_qcom_phy_dbg_register_save(struct phy *generic_phy);
void ufs_qcom_phy_dbg_register_seq_dump(struct phy *generic_phy, struct seq_file *s);
void ufs_qcom_phy_set_src_clk_h8_enter(struct phy *generic_phy);
void ufs_qcom_phy_set_src_clk_h8_exit(struct phy *generic_phy);
void ufs_qcom_phy_save_controller_version(struct phy *generic_phy,
					u8 major, u16 minor, u16 step);
void ufs_qcom_phy_set_device_id(struct phy *generic_phy, u32 vendor_id);
int ufs_qcom_phy_eom_pam4_eye_sel(struct phy *generic_phy, u32 lane, u32 sel);
int ufs_qcom_phy_eom_vstep_set(struct phy *generic_phy, u32 lane, u32 dir, u32 sel);
int ufs_qcom_phy_eom_vstep_clear(struct phy *generic_phy, u32 lane);
u32 ufs_qcom_phy_get_vth_status(struct phy *generic_phy, u32 lane, enum ufs_eom_eye_pos eye_pos);

#endif /* PHY_QCOM_UFS_H_ */
