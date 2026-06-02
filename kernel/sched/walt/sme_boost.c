// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SME boost manager for Qualcomm SoCs.
 *
 * Manages per-task scheduling boost for SME (Scalable Matrix Extension)
 * instructions trapped via the IMP_DEF (EC=0x1f) exception.
 *
 * SMSTART: sets sme_boost flag in walt_task_struct to keep the task on
 *          high-capacity CPUs and prevent migration to lower clusters.
 * SMSTOP:  clears the sme_boost flag.
 *
 */

#include <linux/init.h>
#include <linux/sched.h>
#include <linux/sched/task.h>
#include <trace/hooks/fpsimd.h>
#include <trace/hooks/traps.h>
#include <asm/esr.h>
#include "walt.h"

/*
 * IMP_DEF (EC=0x1f) ESR field accessors.
 *
 * ESR_ELx[63:32]   - trapped instruction opcode.
 * ESR_ELx.ISS[2:0] - opcode register that matched the trap.
 *
 * ISS[2:0] identifies which hardware register triggered the trap and
 * is not needed for SMSTART/SMSTOP detection: the opcode in ESR[63:32]
 * already fully identifies the instruction and its variant. It is
 * available to future drivers via ESR_ELx_ISS(esr) & 0x7 if needed.
 */
#define SME_IMP_DEF_OPCODE(esr)		((u32)((esr) >> 32))
/*
 * OR with 0x600 sets CRm bits [10:9], normalising all SMSTART/SMSTOP
 * variants (SM-only, ZA-only, combined) to a single canonical value:
 *   SMSTART SM/ZA/SM+ZA -> 0xD503477F
 *   SMSTOP  SM/ZA/SM+ZA -> 0xD503467F
 */
#define SME_OPCODE_CRM_MASK		0x600U
#define SME_OPCODE_SMSTART		0xD503477FU
#define SME_OPCODE_SMSTOP		0xD503467FU

/* ------------------------------------------------------------------ */
/* Exception-context helpers — set/clear flag directly, cannot sleep   */
/* ------------------------------------------------------------------ */

static void walt_sme_set_task_boost(struct task_struct *task)
{
	/*
	 * TIF_SME must be set — task must have SME state allocated and
	 * be actively using SME. This is the authoritative check.
	 */
	if (!test_tsk_thread_flag(task, TIF_SME))
		return;

	if (walt_flag_test(task, WALT_SME_BOOST_BIT))
		return;

	walt_flag_set(task, WALT_SME_BOOST_BIT, 1);
}

static void walt_sme_remove_task_boost(struct task_struct *task)
{
	if (!walt_flag_test(task, WALT_SME_BOOST_BIT))
		return;

	walt_flag_set(task, WALT_SME_BOOST_BIT, 0);
}

/* ------------------------------------------------------------------ */
/* Vendor hook handlers                                                 */
/* ------------------------------------------------------------------ */

/*
 * sme_smstart_handler - android_rvh_sme_smstart hook.
 *
 * Called from do_sme_acc() after TIF_SME is set and SME state is
 * fully initialised. Sets the sme_boost flag to keep the task on
 * high-capacity CPUs. Fired exactly once per task on the first SME
 * access trap (EC=0x1D).
 */
static void sme_smstart_handler(void *data, struct task_struct *task)
{
	walt_sme_set_task_boost(task);
}

/*
 * el0_impdef_exception_handler - android_rvh_el0_impdef_exception hook.
 *
 * Called from el0_inv() for every IMP_DEF (EC=0x1f, IL=1) exception.
 * Decodes ESR_ELx[63:32] | 0x600 (CRm normalisation) and dispatches:
 *   0xD503477F -> SMSTART: set sme_boost flag.
 *                          Handles all SMSTART traps after the first
 *                          (do_sme_acc fires android_rvh_sme_smstart
 *                          for the first enable via EC=0x1D).
 *   0xD503467F -> SMSTOP:  clear sme_boost flag.
 */
static void el0_impdef_exception_handler(void *data, struct pt_regs *regs,
				    unsigned long esr, bool *handled)
{
	u32 opcode;

	/*
	 * The hook fires for all unrecognised EL0 sync exceptions.
	 * Only handle IMP_DEF (EC=0x1f) with IL=1 (32-bit instruction).
	 */
	if (ESR_ELx_EC(esr) != ESR_ELx_EC_IMP_DEF || !(esr & ESR_ELx_IL))
		return;

	opcode = SME_IMP_DEF_OPCODE(esr) | SME_OPCODE_CRM_MASK;

	if (opcode == SME_OPCODE_SMSTART) {
		walt_sme_set_task_boost(current);
		*handled = true;
	} else if (opcode == SME_OPCODE_SMSTOP) {
		walt_sme_remove_task_boost(current);
		*handled = true;
	}
}

/* ------------------------------------------------------------------ */
/* Module init                                                          */
/* ------------------------------------------------------------------ */

void sme_boost_init(void)
{
	register_trace_android_rvh_sme_smstart(sme_smstart_handler, NULL);
	register_trace_android_rvh_el0_impdef_exception(
					el0_impdef_exception_handler, NULL);
}
