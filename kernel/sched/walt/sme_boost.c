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
 *          Also triggers an immediate active migration to a large CPU if
 *          the task is currently running on a smaller cluster.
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
/* Active migration to a large CPU                                     */
/* ------------------------------------------------------------------ */

/*
 * sme_boost_migrate - trigger active migration of @task to a large CPU.
 * @task: the task that triggered SMSTART (must be current)
 *
 * Called directly from the SMSTART trap handler after sme_boost is set.
 * If the task is already on a large CPU, returns immediately.
 * Otherwise, finds a large CPU via walt_find_energy_efficient_cpu and
 * initiates active migration using stop_one_cpu_nowait,
 * mirroring walt_lb_tick.
 *
 * Acquires rq->__lock (a raw spinlock) — safe in exception context.
 */
static void sme_boost_migrate(struct task_struct *task)
{
	int prev_cpu = task_cpu(task);
	int new_cpu;
	struct rq *rq;
	struct walt_rq *wrq;
	unsigned long flags;

	if (!walt_fair_task(task))
		return;

	/* Already on a large CPU — nothing to do */
	if (is_max_possible_cluster_cpu(prev_cpu))
		return;

	local_irq_save(flags);
	rcu_read_lock();
	new_cpu = walt_find_energy_efficient_cpu(task, prev_cpu, 0, 1);
	rcu_read_unlock();
	local_irq_restore(flags);

	if (new_cpu < 0 || new_cpu == prev_cpu)
		return;

	rq = task_rq(task);
	wrq = &per_cpu(walt_rq, prev_cpu);

	raw_spin_lock_irqsave(&rq->__lock, flags);

	/* Bail if active balance is already in progress on this rq */
	if (rq->active_balance)
		goto unlock;

	rq->active_balance = 1;
	rq->push_cpu = new_cpu;
	get_task_struct(task);
	wrq->push_task = task;
	raw_spin_unlock_irqrestore(&rq->__lock, flags);

	mark_reserved(new_cpu);

	if (!stop_one_cpu_nowait(prev_cpu, stop_walt_lb_active_migration,
			    rq, &rq->active_balance_work))
		clear_reserved(new_cpu);
	return;

unlock:
	raw_spin_unlock_irqrestore(&rq->__lock, flags);
}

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

	/*
	 * Trigger immediate migration to a large CPU so the task benefits
	 * from higher capacity for its SME workload without waiting for
	 * the next scheduler tick.
	 */
	sme_boost_migrate(task);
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
 * high-capacity CPUs and triggers immediate migration if needed.
 * Fired exactly once per task on the first SME access trap (EC=0x1D).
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
 *   0xD503477F -> SMSTART: set sme_boost flag and migrate to large CPU.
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
