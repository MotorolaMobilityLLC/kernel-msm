// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#include <linux/delay.h>
#include <linux/eom_ioctl.h>
#include <linux/module.h>
#include <linux/phy_core.h>
#include <linux/slab.h>

#include "buffer_manager.h"
#include "eom_driver.h"
#include "pcie_eom_art_phy_reg.h"

#if IS_ENABLED(CONFIG_PCI_MSM_EOM)

/**
 * struct eom_reg_seq - Single register write entry in an EOM init sequence
 * @offset:   Register offset from PHY base (before lane adjustment)
 * @value:    Value to write to the register
 * @delay_ns: Nanosecond delay to insert after the write (0 = no delay)
 *
 * Used to describe a flat, ordered table of register writes that make up
 * an EOM initialisation sequence.  The lane-specific address adjustment is
 * applied at run-time by art_eom_write_seq(), so the offsets stored here
 * are always the lane-0 base offsets defined in pcie_eom_art_phy_reg.h.
 */
struct eom_reg_seq {
	u32 offset;
	u32 value;
	u32 delay_ns;
};

/*
 * PCIe0 (Gen3x2) EOM initialisation sequence
 *
 * Each row maps to one phy_write() call followed by an optional ndelay().
 * The delay_ns field captures the ndelay(EOM_REG_WRITE_DELAY_NS) that
 * appears after writing RCLK_AUXDATA_SEL = 0xFC the second time.
 */
static const struct eom_reg_seq art_pcie0_eom_init_seq[] = {
	/* TX lane mode setup */
	{ HWIO_PCIE0_QSERDES_TX_LANE_MODE_1_OFFSET,            0x04, 0 },
	{ HWIO_PCIE0_QSERDES_TX_LANE_MODE_5_OFFSET,            0x08, 0 },

	/* RX auxiliary / DFE / CDR initial configuration */
	{ HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET,            0x40, 0 },
	{ HWIO_PCIE0_QSERDES_RX_DFE_4_OFFSET,                  0x00, 0 },
	{ HWIO_PCIE0_QSERDES_RX_AUX_DATA_TCOARSE_TFINE_OFFSET, 0x00, 0 },
	{ HWIO_PCIE0_QSERDES_RX_RCLK_AUXDATA_SEL_OFFSET,       0xFC, 0 },
	{ HWIO_PCIE0_QSERDES_RX_CDR_RESET_OVERRIDE_OFFSET,     0x0A, 0 },

	/* TX reset gen (assert) */
	{ HWIO_PCIE0_QSERDES_TX_RESET_GEN_OFFSET,              0x00, 0 },

	/* CDR / AUX re-arm sequence */
	{ HWIO_PCIE0_QSERDES_RX_CDR_RESET_OVERRIDE_OFFSET,     0x02, 0 },
	{ HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET,            0x40, 0 },

	/* Clear IA counter — delay required after this write */
	{ HWIO_PCIE0_QSERDES_RX_RCLK_AUXDATA_SEL_OFFSET,       0xFC, EOM_REG_WRITE_DELAY_NS },

	/* Remove IA counter clear */
	{ HWIO_PCIE0_QSERDES_RX_RCLK_AUXDATA_SEL_OFFSET,       0xF4, 0 },

	/* Final AUX / TX lane mode teardown */
	{ HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET,            0x00, 0 },
	{ HWIO_PCIE0_QSERDES_TX_LANE_MODE_5_OFFSET,            0x18, 0 },
	{ HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET,            0x00, 0 },
	{ HWIO_PCIE0_QSERDES_TX_LANE_MODE_5_OFFSET,            0x08, 0 },
};

/*
 * PCIe0 (Gen3x2) per-sample register write sequence
 *
 * These are the fixed-value writes performed for every eye sample point in
 * art_pcie0_eom_process_eye_sample().  The two AUX_CONTROL writes that
 * bracket this sequence are omitted here because their values are computed
 * from xcoord at run-time and must be written inline.
 */
static const struct eom_reg_seq art_pcie0_eom_sample_seq[] = {
	/* TX_LANE_MODE_5 toggle — delay required after each write */
	{ HWIO_PCIE0_QSERDES_TX_LANE_MODE_5_OFFSET,      0x18, EOM_REG_WRITE_DELAY_NS },
	{ HWIO_PCIE0_QSERDES_TX_LANE_MODE_5_OFFSET,      0x08, EOM_REG_WRITE_DELAY_NS },

	/* Clear IA counter, then remove clear — delay required after assert */
	{ HWIO_PCIE0_QSERDES_RX_RCLK_AUXDATA_SEL_OFFSET, 0xFC, EOM_REG_WRITE_DELAY_NS },
	{ HWIO_PCIE0_QSERDES_RX_RCLK_AUXDATA_SEL_OFFSET, 0xF4, 0 },
};

/*
 * PCIe1 (Gen4x1) EOM initialisation sequences
 *
 * The init sequence is split into three parts because two entries cannot be
 * expressed as plain {offset, value, delay} writes:
 *
 *   EOM_CTRL1  — value depends on the direction parameter (positive/negative)
 *   EOM_CTRL2  — requires a read-modify-write (reg_val | 0x8)
 *
 * art_pcie1_eom_init_seq_pre[] covers the two fixed writes that precede those
 * special cases; art_pcie1_eom_init_seq_post[] covers all remaining fixed
 * writes, including the PAM4_EYE_SEL_CTRL triple-write with its delay.
 */
static const struct eom_reg_seq art_pcie1_eom_init_seq_pre[] = {
	{ HWIO_PCIE1_QSERDES_TXRX_RESET_GEN_MUXES_OFFSET,    0x03, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_CDR_RESET_OVERRIDE_OFFSET, 0x0A, 0 },
};

static const struct eom_reg_seq art_pcie1_eom_init_seq_post[] = {
	{ HWIO_PCIE1_QSERDES_TXRX_AUX_CONTROL_OFFSET,        0x40, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL2_OFFSET,      0xEA, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL1_OFFSET,      0x02, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_RCLK_AUXDATA_SEL_OFFSET,   0xFC, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_AUXDATA_TB_OFFSET,         0x80, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_PAM4_EYE_SEL_CTRL_OFFSET,  0x16, 0 },
	/* delay required after this write */
	{ HWIO_PCIE1_QSERDES_TXRX_PAM4_EYE_SEL_CTRL_OFFSET,  0x17, EOM_REG_WRITE_DELAY_NS },
	{ HWIO_PCIE1_QSERDES_TXRX_PAM4_EYE_SEL_CTRL_OFFSET,  0x16, 0 },
};

/*
 * PCIe1 (Gen4x1) per-sample register write sequence
 *
 * These are the fixed-value writes performed for every eye sample point in
 * art_pcie1_eom_process_eye_sample().  The EOM_CTRL1 (direction-dependent),
 * EOM_CTRL2 (read-modify-write), AUXDATA_TB and AUX_CONTROL writes are
 * omitted here because their values are computed at run-time and must be
 * written inline.
 */
static const struct eom_reg_seq art_pcie1_eom_sample_seq[] = {
	/* RX_MARG_CTRL2 measurement sequence */
	{ HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL2_OFFSET,    0xEA, 0 },
	{ HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL2_OFFSET,    0xEB, 0 },
	/* delay required after this write */
	{ HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL2_OFFSET,    0xEF, EOM_REG_WRITE_DELAY_NS },
	{ HWIO_PCIE1_QSERDES_TXRX_RX_MARG_CTRL2_OFFSET,    0xEB, 0 },

	/* Clear IA counter, then remove clear — delay required after assert */
	{ HWIO_PCIE1_QSERDES_TXRX_RCLK_AUXDATA_SEL_OFFSET, 0xFC, EOM_REG_WRITE_DELAY_NS },
	{ HWIO_PCIE1_QSERDES_TXRX_RCLK_AUXDATA_SEL_OFFSET, 0xF4, 0 },
};

/**
 * art_eom_write_seq - Execute a register write sequence
 * @phy:         EOM PHY device structure
 * @lanenum:     Lane number (used to compute the lane-adjusted register address)
 * @lane_stride: Per-lane address stride in bytes
 * @seq:         Pointer to the first entry of the register sequence table
 * @count:       Number of entries in @seq (use ARRAY_SIZE())
 *
 * Iterates over @seq and for each entry:
 *   1. Computes the lane-adjusted address as offset + lanenum * lane_stride.
 *   2. Writes @entry.value to that address via phy_write().
 *   3. If @entry.delay_ns is non-zero, inserts an ndelay() after the write.
 *
 * On the first write failure the function returns immediately with the
 * negative error code from phy_write(), logging the failing offset and
 * sequence index for easy debugging.
 *
 * Return: 0 on success, negative error code on failure.
 */
static int art_eom_write_seq(struct eom_phy_device *phy, u32 lanenum,
			     u32 lane_stride,
			     const struct eom_reg_seq *seq, size_t count)
{
	u32 rc_idx = phy->index;
	u32 reg_addr;
	size_t i;
	int ret;

	for (i = 0; i < count; i++) {
		reg_addr = seq[i].offset + lanenum * lane_stride;
		ret = phy_write(phy, reg_addr, seq[i].value);
		if (ret < 0) {
			pr_err("RC%d: Failed to write reg offset=0x%x val=0x%x at seq[%zu]\n",
			       rc_idx, seq[i].offset, seq[i].value, i);
			return ret;
		}
		if (seq[i].delay_ns)
			ndelay(seq[i].delay_ns);
	}

	return 0;
}

/**
 * art_pcie0_eom_init - Initialize PCIe EOM sequence for ART PCIe0 PHY
 * @phy:  EOM PHY device structure
 * @lane: EOM lane structure
 *
 * Initializes the ART PCIe0 Gen3x2 PHY registers for EOM by executing the
 * art_pcie0_eom_init_seq[] table through art_eom_write_seq().
 * Only positive (upper) eye direction is supported.
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie0_eom_init(struct eom_phy_device *phy, struct eom_lane *lane)
{
	u32 lanenum = lane->lane_num;
	u32 rc_idx = phy->index;
	int ret;

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	pr_info("PHY RC%d EOM Initializing lane %d\n", rc_idx, lanenum);

	ret = art_eom_write_seq(phy, lanenum, ART_PHY_QSERDES_OFFSET_SIZE, art_pcie0_eom_init_seq,
				ARRAY_SIZE(art_pcie0_eom_init_seq));
	if (ret < 0) {
		pr_err("RC%d: EOM init sequence failed for lane %d\n", rc_idx, lanenum);
		return ret;
	}

	pr_info("PHY RC%d EOM Initialization completed for lane %d\n", rc_idx, lanenum);

	return 0;
}

/**
 * art_pcie0_eom_process_eye_sample - Process a single eye sample point
 * @lane: EOM lane structure
 * @phy: EOM PHY device structure
 * @lanenum: Lane number
 * @xcoord: X coordinate (horizontal offset, 0 to MAX_EYE_WIDTH-1)
 * @ycoord: Y coordinate (vertical threshold code)
 * @vth_control: Vertical threshold control (0, 2, 4, 6)
 * @dtime: Dwell time in milliseconds for error accumulation
 *
 * Processes a single point in the eye diagram by programming the PHY
 * registers and collecting error count data.
 * Only positive (upper) eye direction is supported.
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie0_eom_process_eye_sample(struct eom_lane *lane,
					    struct eom_phy_device *phy,
					    u32 lanenum, u32 xcoord, u32 ycoord,
					    u32 vth_control, u32 dtime)
{
	u32 temp_err_low, temp_err_high;
	u32 rc_idx = phy->index;
	struct eom_entry entry;
	u32 absolute_ycoord;
	u32 errorcntr;
	u32 reg_addr;
	ssize_t wret;
	int ret;

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	/* Set horizontal offset in AUX_CONTROL */
	reg_addr = ART_PHY_REG_ADDR(HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET, lanenum);
	ret = phy_write(phy, reg_addr, (xcoord ^ 0x20) | 0x40);
	if (ret < 0) {
		pr_err("RC%d: Failed to write AUX_CONTROL (set horiz)\n", rc_idx);
		return ret;
	}

	ndelay(EOM_REG_WRITE_DELAY_NS);

	ret = art_eom_write_seq(phy, lanenum, ART_PHY_QSERDES_OFFSET_SIZE,
				art_pcie0_eom_sample_seq, ARRAY_SIZE(art_pcie0_eom_sample_seq));
	if (ret < 0) {
		pr_err("RC%d: Failed to execute sample sequence for lane %d\n", rc_idx, lanenum);
		return ret;
	}

	/* Clear AUX_CONTROL bit 6 */
	reg_addr = ART_PHY_REG_ADDR(HWIO_PCIE0_QSERDES_RX_AUX_CONTROL_OFFSET, lanenum);
	ret = phy_write(phy, reg_addr, (xcoord ^ 0x20) & (~0x40));
	if (ret < 0) {
		pr_err("RC%d: Failed to write AUX_CONTROL\n", rc_idx);
		return ret;
	}

	/* Dwell time for error accumulation */
	msleep(dtime);

	/* Read IA_ERROR_COUNTER_LOW */
	reg_addr = ART_PHY_REG_ADDR(HWIO_PCIE0_QSERDES_TX_IA_ERROR_COUNTER_LOW_OFFSET, lanenum);
	ret = phy_read(phy, reg_addr, &temp_err_low);
	if (ret < 0) {
		pr_err("RC%d: Failed to read IA_ERROR_COUNTER_LOW\n", rc_idx);
		return ret;
	}

	/* Read IA_ERROR_COUNTER_HIGH */
	reg_addr = ART_PHY_REG_ADDR(HWIO_PCIE0_QSERDES_TX_IA_ERROR_COUNTER_HIGH_OFFSET, lanenum);
	ret = phy_read(phy, reg_addr, &temp_err_high);
	if (ret < 0) {
		pr_err("RC%d: Failed to read IA_ERROR_COUNTER_HIGH\n", rc_idx);
		return ret;
	}

	/* Combine 16-bit error counter from two 8-bit registers */
	errorcntr = (temp_err_low & 0xff) | ((temp_err_high & 0xff) << 8);

	/* Compute absolute Y coordinate */
	absolute_ycoord = ycoord + (ART_PHY_VTH_YCOORD_MULT * vth_control);

	/* Store the sample in the EOM buffer (positive/upper eye) */
	entry.x = xcoord;
	entry.y = absolute_ycoord;
	entry.error_count = errorcntr;

	wret = eom_buffer_write(lane->buffer, (char *)&entry, sizeof(entry));
	if (wret < 0) {
		pr_err("RC%d Lane:%d Failed to write EOM buffer x=%d y=%d: %zd\n",
			rc_idx, lanenum, xcoord, absolute_ycoord, wret);
		return (int)wret;
	}

	pr_debug("RC%d Lane:%d vth_ctrl=%d ycoord=%d abs_y=%d xcoord=%d errors=%d\n",
		rc_idx, lanenum, vth_control, ycoord, absolute_ycoord, xcoord, errorcntr);

	return 0;
}

/**
 * art_pcie0_eom_eye_seq - Execute the eye diagram measurement sequence
 * @lane: EOM lane structure
 * @lanenum: Lane number
 *
 * Executes the complete half-eye (positive/upper) diagram measurement
 * sequence for ART PCIe0 Gen3x2 PHY.
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie0_eom_eye_seq(struct eom_lane *lane, u32 lanenum)
{
	u32 dtime = max(1U, lane->dwell_time_us / 1000); /* Convert us to ms */
	struct eom_phy_device *phy = lane->phy_dev;
	u32 vth_control, ycoord, xcoord;
	u32 rc_idx = phy->index;
	u32 reg_addr;
	int ret = 0;

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	pr_info("PHY RC%d Starting EOM eye sequence for lane %d\n", rc_idx, lanenum);

	/* Main measurement loops */
	for (vth_control = 0; vth_control < ART_PHY_MAX_VTH_CONTROL;
		vth_control += ART_PHY_VTH_CONTROL_STEP) {

		if (atomic_read(&lane->eom_seq_stop))
			break;

		/* Set tcoarse value in AUX_DATA_TCOARSE_TFINE register */
		reg_addr = ART_PHY_REG_ADDR(HWIO_PCIE0_QSERDES_RX_AUX_DATA_TCOARSE_TFINE_OFFSET,
					    lanenum);
		ret = phy_write(phy, reg_addr, 0x80 | (0x70 & (vth_control << 4)));
		if (ret < 0) {
			pr_err("RC%d: Failed to write AUX_DATA_TCOARSE_TFINE vth=%d\n",
				rc_idx, vth_control);
			return ret;
		}

		for (ycoord = 0; ycoord < ART_PHY_MAX_EYE_HEIGHT;
			ycoord += ART_PHY_YCOORD_STEP) {

			if (atomic_read(&lane->eom_seq_stop))
				break;

			reg_addr = ART_PHY_REG_ADDR(HWIO_PCIE0_QSERDES_RX_VTH_CODE_OFFSET,
						    lanenum);
			ret = phy_write(phy, reg_addr, ycoord);
			if (ret < 0) {
				pr_err("RC%d: Failed to write VTH_CODE y=%d\n",
					rc_idx, ycoord);
				return ret;
			}

			for (xcoord = 0; xcoord < ART_PHY_MAX_EYE_WIDTH; xcoord++) {

				if (atomic_read(&lane->eom_seq_stop))
					break;

				ret = art_pcie0_eom_process_eye_sample(lane, phy, lanenum, xcoord,
								       ycoord, vth_control, dtime);
				if (ret < 0) {
					pr_err("RC%d: Eye sample failed x=%d y=%d vth=%d\n",
						rc_idx, xcoord, ycoord, vth_control);
					return ret;
				}
			}
		}
	}

	pr_info("PHY RC%d EOM eye sequence completed for lane %d\n", rc_idx, lanenum);

	return 0;
}

/*
 * (RC0) - Gen3x2 - Half eye (positive/upper only)
 */
static int phy_pcie0_eom_sequence(struct eom_lane *lane)
{
	struct eom_phy_device *phy = lane->phy_dev;
	u32 rc_idx = phy->index;
	int ret = 0;

	/* Initialize the PHY for EOM */
	ret = art_pcie0_eom_init(phy, lane);
	if (ret < 0) {
		pr_err("PHY RC%d EOM initialization failed: %d\n", rc_idx, ret);
		return ret;
	}

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	/* Execute the half-eye (positive/upper) diagram sequence */
	ret = art_pcie0_eom_eye_seq(lane, lane->lane_num);
	if (ret < 0) {
		pr_err("PHY RC%d EOM eye sequence failed: %d\n", rc_idx, ret);
		return ret;
	}

	pr_info("PHY RC%d EOM sequence completed successfully\n", rc_idx);

	return 0;
}

/**
 * art_pcie1_eom_init - Initialize PCIe1 EOM for ART PHY (Gen4x1)
 * @phy:       EOM PHY device structure
 * @lane:      EOM lane structure
 * @direction: 1 for positive/upper eye, -1 for negative/lower eye
 *
 * Initializes the ART PCIe1 Gen4x1 PHY registers for EOM by executing:
 *   1. art_pcie1_eom_init_seq_pre[] — fixed writes before the special cases
 *   2. EOM_CTRL1 write — direction-dependent value, handled inline
 *   3. EOM_CTRL2 read-modify-write — cannot be expressed as a plain write
 *   4. art_pcie1_eom_init_seq_post[] — remaining fixed writes
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie1_eom_init(struct eom_phy_device *phy, struct eom_lane *lane,
			      int direction)
{
	u32 lanenum = lane->lane_num;
	u32 rc_idx = phy->index;
	u32 reg_addr;
	u32 reg_val;
	int ret;

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	pr_info("PHY RC%d EOM Init lane %d direction %s\n",
		rc_idx, lanenum, direction > 0 ? "positive" : "negative");

	ret = art_eom_write_seq(phy, lanenum, ART_PCIE1_QSERDES_LANE_OFFSET_SIZE,
				art_pcie1_eom_init_seq_pre, ARRAY_SIZE(art_pcie1_eom_init_seq_pre));
	if (ret < 0) {
		pr_err("RC%d: EOM init pre-sequence failed for lane %d\n", rc_idx, lanenum);
		return ret;
	}

	/*
	 * EOM_CTRL1: set based on direction.
	 *   Positive: 0x28
	 *   Negative: 0x38
	 */
	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_EOM_CTRL1_OFFSET, lanenum);
	ret = phy_write(phy, reg_addr,
			direction > 0 ? ART_PCIE1_EOM_CTRL1_POSITIVE :
					ART_PCIE1_EOM_CTRL1_NEGATIVE);
	if (ret < 0) {
		pr_err("RC%d: Failed to write EOM_CTRL1\n", rc_idx);
		return ret;
	}

	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_EOM_CTRL2_OFFSET, lanenum);
	ret = phy_read(phy, reg_addr, &reg_val);
	if (ret < 0) {
		pr_err("RC%d: Failed to read EOM_CTRL2\n", rc_idx);
		return ret;
	}
	ret = phy_write(phy, reg_addr, reg_val | 0x8);
	if (ret < 0) {
		pr_err("RC%d: Failed to write EOM_CTRL2\n", rc_idx);
		return ret;
	}

	ret = art_eom_write_seq(phy, lanenum, ART_PCIE1_QSERDES_LANE_OFFSET_SIZE,
				art_pcie1_eom_init_seq_post,
				ARRAY_SIZE(art_pcie1_eom_init_seq_post));
	if (ret < 0) {
		pr_err("RC%d: EOM init post-sequence failed for lane %d\n", rc_idx, lanenum);
		return ret;
	}

	pr_info("PHY RC%d EOM Init completed for lane %d direction %s\n",
		rc_idx, lanenum, direction > 0 ? "positive" : "negative");

	return 0;
}

/**
 * art_pcie1_eom_process_eye_sample - Process a single PCIe1 eye sample point
 * @lane: EOM lane structure
 * @phy: EOM PHY device structure
 * @lanenum: Lane number
 * @xcoord: X coordinate (horizontal offset, -31 to 31)
 * @ycoord: Y coordinate (vertical offset, positive or negative)
 * @dtime: Dwell time in milliseconds for error accumulation
 *
 * Processes a single point in the full eye diagram by setting the
 * appropriate registers and collecting error count data.
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie1_eom_process_eye_sample(struct eom_lane *lane,
					    struct eom_phy_device *phy,
					    u32 lanenum, int xcoord, int ycoord,
					    u32 dtime)
{
	u32 temp_err_low, temp_err_high;
	u32 rc_idx = phy->index;
	struct eom_entry entry;
	u32 errorcntr;
	u32 reg_addr;
	u32 reg_val;
	ssize_t wret;
	int ret;

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	/*
	 * Set Vth Aux offset Direction:
	 * EOM_CTRL1 = 0x28 if y > 0 (positive), 0x38 if y <= 0 (negative)
	 */
	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_EOM_CTRL1_OFFSET, lanenum);
	ret = phy_write(phy, reg_addr,
			ycoord > 0 ? ART_PCIE1_EOM_CTRL1_POSITIVE : ART_PCIE1_EOM_CTRL1_NEGATIVE);
	if (ret < 0) {
		pr_err("RC%d: Failed to write EOM_CTRL1 x=%d y=%d\n", rc_idx, xcoord, ycoord);
		return ret;
	}

	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_EOM_CTRL2_OFFSET, lanenum);
	ret = phy_read(phy, reg_addr, &reg_val);
	if (ret < 0) {
		pr_err("RC%d: Failed to read EOM_CTRL2\n", rc_idx);
		return ret;
	}
	ret = phy_write(phy, reg_addr, reg_val | 0x8);
	if (ret < 0) {
		pr_err("RC%d: Failed to write EOM_CTRL2\n", rc_idx);
		return ret;
	}

	/* Set sampling point */
	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_AUXDATA_TB_OFFSET, lanenum);
	ret = phy_write(phy, reg_addr, 0x80 | (u32)abs(ycoord));
	if (ret < 0) {
		pr_err("RC%d: Failed to write AUXDATA_TB y=%d\n", rc_idx, ycoord);
		return ret;
	}

	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_AUX_CONTROL_OFFSET, lanenum);
	ret = phy_write(phy, reg_addr, 0xC0 | (u32)abs(xcoord));
	if (ret < 0) {
		pr_err("RC%d: Failed to write AUX_CONTROL x=%d\n", rc_idx, xcoord);
		return ret;
	}

	ret = art_eom_write_seq(phy, lanenum, ART_PCIE1_QSERDES_LANE_OFFSET_SIZE,
				art_pcie1_eom_sample_seq, ARRAY_SIZE(art_pcie1_eom_sample_seq));
	if (ret < 0) {
		pr_err("RC%d: Failed to execute sample sequence for lane %d\n", rc_idx, lanenum);
		return ret;
	}

	/* Dwell time for error accumulation */
	msleep(dtime);

	/* ReadIAError: read IA_ERROR_COUNTER_LOW and HIGH */
	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_IA_ERROR_COUNTER_LOW_OFFSET,
					  lanenum);
	ret = phy_read(phy, reg_addr, &temp_err_low);
	if (ret < 0) {
		pr_err("RC%d: Failed to read IA_ERROR_COUNTER_LOW\n", rc_idx);
		return ret;
	}

	reg_addr = ART_PCIE1_PHY_REG_ADDR(HWIO_PCIE1_QSERDES_TXRX_IA_ERROR_COUNTER_HIGH_OFFSET,
					  lanenum);
	ret = phy_read(phy, reg_addr, &temp_err_high);
	if (ret < 0) {
		pr_err("RC%d: Failed to read IA_ERROR_COUNTER_HIGH\n", rc_idx);
		return ret;
	}

	/* Combine 16-bit error counter from two 8-bit registers */
	errorcntr = (temp_err_low & 0xFF) | ((temp_err_high & 0xFF) << 8);

	/* Store the sample in the EOM buffer */
	entry.x = (u32)xcoord;
	entry.y = (u32)ycoord;
	entry.error_count = errorcntr;

	wret = eom_buffer_write(lane->buffer, (char *)&entry, sizeof(entry));
	if (wret < 0) {
		pr_err("RC%d Lane:%d Failed to write EOM buffer x=%d y=%d: %zd\n",
			rc_idx, lanenum, xcoord, ycoord, wret);
		return (int)wret;
	}

	pr_debug("RC%d Lane:%d x=%d y=%d errors=%d\n",
		rc_idx, lanenum, xcoord, ycoord, errorcntr);

	return 0;
}

/**
 * art_pcie1_eom_sweep_x - Sweep all X coordinates for a given Y row
 * @lane: EOM lane structure
 * @phy: EOM PHY device structure
 * @lanenum: Lane number
 * @ycoord: Y coordinate (vertical offset) for this row
 * @dtime: Dwell time in milliseconds for error accumulation
 *
 * Iterates over the full horizontal range and collects one eye sample per
 * X position. Shared by both the positive and negative eye sweeps to avoid
 * code duplication.
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie1_eom_sweep_x(struct eom_lane *lane, struct eom_phy_device *phy,
				 u32 lanenum, int ycoord, u32 dtime)
{
	u32 rc_idx = phy->index;
	int xcoord;
	int ret;

	for (xcoord = ART_PCIE1_NEG_X_LIMIT; xcoord <= ART_PCIE1_POS_X_LIMIT;
		xcoord += ART_PCIE1_X_STEP) {

		if (atomic_read(&lane->eom_seq_stop))
			break;

		ret = art_pcie1_eom_process_eye_sample(lane, phy, lanenum, xcoord, ycoord, dtime);
		if (ret < 0) {
			pr_err("RC%d: PCIe1 eye sample failed x=%d y=%d\n",
				rc_idx, xcoord, ycoord);
			return ret;
		}
	}

	return 0;
}

/**
 * art_pcie1_eom_eye_seq - Execute PCIe1 eye diagram measurement sequence
 * @lane: EOM lane structure
 * @lanenum: Lane number
 * @direction: 1 for positive/upper eye, -1 for negative/lower eye
 *
 * Executes the eye diagram sweep for ART PCIe1 Gen4x1 PHY.
 *
 * Return: 0 on success, negative error code on failure
 */
static int art_pcie1_eom_eye_seq(struct eom_lane *lane, u32 lanenum, int direction)
{
	u32 dtime = max(1U, lane->dwell_time_us / 1000); /* Convert us to ms */
	struct eom_phy_device *phy = lane->phy_dev;
	u32 rc_idx = phy->index;
	int ycoord;
	int ret = 0;

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	pr_info("Starting PHY RC%d EOM %s eye sequence for lane %d\n",
		rc_idx, direction > 0 ? "positive" : "negative", lanenum);

	if (direction > 0) {
		/* Positive/upper eye sweep */
		for (ycoord = 0; ycoord <= ART_PCIE1_POS_Y_LIMIT; ycoord += ART_PCIE1_Y_STEP) {
			if (atomic_read(&lane->eom_seq_stop))
				break;

			ret = art_pcie1_eom_sweep_x(lane, phy, lanenum, ycoord, dtime);
			if (ret < 0)
				return ret;
		}
	} else {
		/* Negative/lower eye sweep */
		for (ycoord = -ART_PCIE1_Y_STEP; ycoord >= ART_PCIE1_NEG_Y_LIMIT;
			      ycoord -= ART_PCIE1_Y_STEP) {

			if (atomic_read(&lane->eom_seq_stop))
				break;

			ret = art_pcie1_eom_sweep_x(lane, phy, lanenum, ycoord, dtime);
			if (ret < 0)
				return ret;
		}
	}

	pr_info("RC%d EOM %s eye sequence completed for lane %d\n",
		rc_idx, direction > 0 ? "positive" : "negative", lanenum);

	return 0;
}

/*
 * (RC1) - Gen4x1 - Full eye
 * Call eom_init and eom_seq for both positive and negative eye.
 */
static int phy_pcie1_eom_sequence(struct eom_lane *lane)
{
	struct eom_phy_device *phy = lane->phy_dev;
	u32 rc_idx = phy->index;
	int ret = 0;

	/* Positive (upper) eye */
	ret = art_pcie1_eom_init(phy, lane, UPPER_EYE);
	if (ret < 0) {
		pr_err("PHY RC%d EOM positive init failed: %d\n",
			rc_idx, ret);
		return ret;
	}

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	ret = art_pcie1_eom_eye_seq(lane, lane->lane_num, UPPER_EYE);
	if (ret < 0) {
		pr_err("PHY RC%d EOM positive eye seq failed: %d\n",
			rc_idx, ret);
		return ret;
	}

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	/* Negative (lower) eye */
	ret = art_pcie1_eom_init(phy, lane, LOWER_EYE);
	if (ret < 0) {
		pr_err("PHY RC%d EOM negative init failed: %d\n",
			rc_idx, ret);
		return ret;
	}

	if (atomic_read(&lane->eom_seq_stop))
		return 0;

	ret = art_pcie1_eom_eye_seq(lane, lane->lane_num, LOWER_EYE);
	if (ret < 0) {
		pr_err("PHY RC%d EOM negative eye seq failed: %d\n",
			rc_idx, ret);
		return ret;
	}

	pr_info("PHY RC%d EOM full eye sequence completed\n", rc_idx);

	return 0;
}

/**
 * phy_pcie_eom_sequence - ART PCIe PHY EOM sequence implementation
 * @lane: EOM lane structure
 *
 * Strong symbol that overrides the weak fallback in eom_driver.c when
 * CONFIG_ARCH_ART is enabled.
 *
 * RC index 0 (PCIe0 Gen3x2): half eye - positive/upper direction only.
 * RC index 1 (PCIe1 Gen4x1): full eye - positive/upper + negative/lower.
 *
 * Return: 0 on success, negative error code on failure
 */
int phy_pcie_eom_sequence(struct eom_lane *lane)
{
	struct eom_phy_device *phy = lane->phy_dev;
	u32 rc_idx = phy->index;
	int ret = 0;

	pr_info("Running ART PHY PCIe EOM for RC%u lane %d\n", rc_idx, lane->lane_num);

	/* Validate RC index */
	if (rc_idx >= ART_PHY_MAX_RC_INSTANCES) {
		pr_err("Invalid RC index %d, max supported: %d\n",
				rc_idx, ART_PHY_MAX_RC_INSTANCES - 1);
		return -EINVAL;
	}

	if (rc_idx == 1)
		ret = phy_pcie1_eom_sequence(lane);
	else
		ret = phy_pcie0_eom_sequence(lane);

	return ret;
}
#endif /* CONFIG_PCI_MSM_EOM */
