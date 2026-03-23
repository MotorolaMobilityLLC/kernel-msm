/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-2-Clause) */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _DT_BINDINGS_CLK_QCOM_EVA_CC_ART_H
#define _DT_BINDINGS_CLK_QCOM_EVA_CC_ART_H

/* EVA_CC clocks */
#define EVA_CC_AHB_CLK						0
#define EVA_CC_AHB_CLK_SRC					1
#define EVA_CC_CX_AXI0_CLK					2
#define EVA_CC_CX_DBGCH_XO_CLK					3
#define EVA_CC_CX_XO_CLK					4
#define EVA_CC_MVS0_CLK						5
#define EVA_CC_MVS0_CLK_SRC					6
#define EVA_CC_MVS0_DIV_CLK_SRC					7
#define EVA_CC_MVS0_SHIFT_CLK					8
#define EVA_CC_MVS0C_CLK					9
#define EVA_CC_MVS0C_CTL_FREERUN_CLK				10
#define EVA_CC_MVS0C_DEBUG_CLK					11
#define EVA_CC_MVS0C_DIV2_DIV_CLK_SRC				12
#define EVA_CC_MVS0C_FREERUN_CLK				13
#define EVA_CC_MVS0C_SHIFT_CLK					14
#define EVA_CC_PLL0						15
#define EVA_CC_SLEEP_CLK					16
#define EVA_CC_TS_XO_CLK					17
#define EVA_CC_XO_CLK						18
#define EVA_CC_XO_CLK_SRC					19
#define EVA_CC_MVS0_FREERUN_CLK					20

/* EVA_CC power domains */
#define EVA_CC_AXI0_CX_INT_GDSC					0
#define EVA_CC_MM_INT_GDSC					1
#define EVA_CC_MVS0_GDSC					2
#define EVA_CC_MVS0C_GDSC					3

/* EVA_CC resets */
#define EVA_CC_AXI0_CX_INT_BCR					0
#define EVA_CC_INTERFACE_BCR					1
#define EVA_CC_MM_INT_BCR					2
#define EVA_CC_MVS0_BCR						3
#define EVA_CC_MVS0C_CLK_ARES					4
#define EVA_CC_MVS0C_BCR					5

#endif
