/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#ifndef PCIE_EOM_ART_PHY_REG_H
#define PCIE_EOM_ART_PHY_REG_H

#define EOM_REG_WRITE_DELAY_NS				100 /* in nanoseconds */

/*
 * ART PCIe0 PHY register definitions for EOM (Eye Opening Measurement)
 */

#define ART_PHY_QSERDES_OFFSET_SIZE			0x800
#define ART_PHY_LANE_SIZE(lanenum)			((lanenum) * ART_PHY_QSERDES_OFFSET_SIZE)

/* TX register offsets (lane 0) from PHY base */
#define HWIO_PCIE0_QSERDES_TX_LANE_MODE_1_OFFSET		0x1084
#define HWIO_PCIE0_QSERDES_TX_LANE_MODE_5_OFFSET		0x1094
#define HWIO_PCIE0_QSERDES_TX_RESET_GEN_OFFSET			0x10b8
#define HWIO_PCIE0_QSERDES_TX_IA_ERROR_COUNTER_LOW_OFFSET	0x111c
#define HWIO_PCIE0_QSERDES_TX_IA_ERROR_COUNTER_HIGH_OFFSET	0x1120

/* RX register offsets (lane 0) from PHY base */
#define HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET		0x125c
#define HWIO_PCIE0_QSERDES_RX_AUX_DATA_TCOARSE_TFINE_OFFSET	0x1260
#define HWIO_PCIE0_QSERDES_RX_RCLK_AUXDATA_SEL_OFFSET		0x1264
#define HWIO_PCIE0_QSERDES_RX_DFE_4_OFFSET			0x12c0
#define HWIO_PCIE0_QSERDES_RX_CDR_RESET_OVERRIDE_OFFSET		0x1330
#define HWIO_PCIE0_QSERDES_RX_VTH_CODE_OFFSET			0x13b0

/* Helper macro for PCIe0 register access with lane offset */
#define ART_PHY_REG_ADDR(offset, lanenum)		((offset) + ART_PHY_LANE_SIZE(lanenum))

#define ART_PHY_MAX_EYE_HEIGHT				24
#define ART_PHY_MAX_EYE_WIDTH				64
#define ART_PHY_MAX_VTH_CONTROL				8
#define ART_PHY_VTH_CONTROL_STEP			2
#define ART_PHY_YCOORD_STEP				5
#define ART_PHY_VTH_YCOORD_MULT				12

/* Maximum supported lanes for PCIe0 Gen3x2 */
#define ART_PCIE0_MAX_LANES				2

/*
 * ART PCIe1 PHY register definitions for EOM (Eye Opening Measurement)
 */

/* PCIe1 TXRX lane stride */
#define ART_PCIE1_QSERDES_LANE_OFFSET_SIZE		0x800

#define HWIO_PCIE1_QSERDES_TXRX_RESET_GEN_MUXES_OFFSET		0x0b4
#define HWIO_PCIE1_QSERDES_TXRX_AUX_CONTROL_OFFSET		0x1ec
#define HWIO_PCIE1_QSERDES_TXRX_AUXDATA_TB_OFFSET		0x1f0
#define HWIO_PCIE1_QSERDES_TXRX_RCLK_AUXDATA_SEL_OFFSET		0x20c
#define HWIO_PCIE1_QSERDES_TXRX_EOM_CTRL1_OFFSET		0x210
#define HWIO_PCIE1_QSERDES_TXRX_EOM_CTRL2_OFFSET		0x214
#define HWIO_PCIE1_QSERDES_TXRX_CDR_RESET_OVERRIDE_OFFSET	0x2e8
#define HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL1_OFFSET		0x468
#define HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL2_OFFSET		0x46c
#define HWIO_PCIE1_QSERDES_TXRX_PAM4_EYE_SEL_CTRL_OFFSET	0x568
#define HWIO_PCIE1_QSERDES_TXRX_IA_ERROR_COUNTER_LOW_OFFSET	0x6cc
#define HWIO_PCIE1_QSERDES_TXRX_IA_ERROR_COUNTER_HIGH_OFFSET	0x6d0

/* Helper macro for PCIe1 register access with lane offset. */
#define ART_PCIE1_PHY_REG_ADDR(offset, lanenum) \
	((offset) + ((lanenum) * ART_PCIE1_QSERDES_LANE_OFFSET_SIZE))

/* Helper macro for direction of PCIe1 Positive and negative sequence. */
#define UPPER_EYE	1
#define LOWER_EYE	(-1)

/*
 * EOM_CTRL1 values for PCIe1 Gen4x1 PHY
 * Positive (upper) eye:  (reg_val & 0x28) | 0x28 = 0x28
 * Negative (lower) eye:  (reg_val & 0x38) | 0x38 = 0x38
 */
#define ART_PCIE1_EOM_CTRL1_POSITIVE			0x28
#define ART_PCIE1_EOM_CTRL1_NEGATIVE			0x38

#define ART_PCIE1_POS_Y_LIMIT				127
#define ART_PCIE1_NEG_Y_LIMIT				(-127)
#define ART_PCIE1_POS_X_LIMIT				31
#define ART_PCIE1_NEG_X_LIMIT				(-31)
#define ART_PCIE1_Y_STEP				5
#define ART_PCIE1_X_STEP				1

/* Maximum supported lanes for PCIe1 Gen4x1 */
#define ART_PCIE1_MAX_LANES				1

#define ART_PHY_MAX_RC_INSTANCES			2

#endif /* PCIE_EOM_ART_PHY_REG_H */
