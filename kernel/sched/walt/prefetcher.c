// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include "walt.h"
#include "voter.h"

/*
 * Standalone re-implementation of the smart_freq "reason" checks
 * (TRAILBLAZER_SMART_FREQ, SBT_SMART_FREQ, BIG_TASKCNT_SMART_FREQ), plus
 * the plenty_giant_tasks and is_obet signals, decoupled from the smart_freq
 * cluster participation-mask/cluster_reasons machinery. These are plain
 * point-in-time condition checks with no notion of per-cluster
 * participation or frequency voting.
 *
 * PREFETCH_GPU_BOOST is not one of those checks: instead of mirroring
 * BOOST_SMART_FREQ's aggregated-boost condition, it tracks only the GPU
 * client's own boost request placed through walt_gpu_boost().
 *
 * Each reason is a client of a single VOTE_SET_ANY votable, so the
 * aggregate (any reason active) is maintained by the voter framework
 * instead of a hand-rolled bitmask, and cpucp's adaptive prefetch
 * throttle hint is pushed out through walt_invoke_cpuctl_hint() only
 * when that aggregate actually changes.
 */
enum prefetch_reason {
	PREFETCH_GPU_BOOST,
	PREFETCH_TRAILBLAZER,
	PREFETCH_SBT,
	PREFETCH_BIG_TASKCNT,
	PREFETCH_GIANT_TASKS,
	PREFETCH_OBET,
	PREFETCH_REASON_MAX
};

/* mirrors smart_freq.c's local WAKEUP_CNT threshold, kept private here too */
#define PREFETCH_WAKEUP_CNT 100

static struct votable *prefetch_votable;

static inline bool prefetch_check_gpu_boost(void)
{
	return walt_gpu_boost_active;
}

static inline bool prefetch_check_trailblazer(void)
{
	return trailblazer_boost_state_ns ? true : false;
}

static inline bool prefetch_check_sbt(void)
{
	return prev_is_sbt;
}

static inline bool prefetch_check_big_taskcnt(void)
{
	/*
	 * Reads the snapshot cached by walt_irq_work() rather than summing
	 * per-cpu wakeup_ctr directly, since that array is reset under all
	 * online rq locks there - re-summing it here without a lock would
	 * race with that reset.
	 */
	return (last_nr_big >= big_task_cnt) && (last_wakeup_ctr_sum < PREFETCH_WAKEUP_CNT);
}

static inline bool prefetch_check_giant_tasks(void)
{
	return plenty_giant_tasks;
}

static inline bool prefetch_check_obet(void)
{
	return is_obet;
}

/*
 * Evaluates the window-latched conditions as votes. PREFETCH_GPU_BOOST is
 * deliberately absent here: it is driven out of band by
 * prefetcher_gpu_boost_update() below so that it never waits for a rollover.
 */
static void prefetcher_update_window_votes(void)
{
	vote(prefetch_votable, PREFETCH_TRAILBLAZER, prefetch_check_trailblazer(), 0);
	vote(prefetch_votable, PREFETCH_SBT, prefetch_check_sbt(), 0);
	vote(prefetch_votable, PREFETCH_BIG_TASKCNT, prefetch_check_big_taskcnt(), 0);
	vote(prefetch_votable, PREFETCH_GIANT_TASKS, prefetch_check_giant_tasks(), 0);
	vote(prefetch_votable, PREFETCH_OBET, prefetch_check_obet(), 0);
}

/*
 * cpucp only wants to know whether to engage its adaptive prefetch throttle,
 * not why, so the whole set of reasons collapses to one boolean via
 * VOTE_SET_ANY: enabled if any reason is active. vote() only invokes this
 * callback when that effective result changes, so the hint push below is
 * already de-duplicated.
 */
static int prefetch_vote_unlocked_cb(struct votable *votable, void *data,
		int eff_result, int eff_client)
{
	walt_invoke_cpuctl_hint(eff_result ? 0 : 1);
	return 0;
}

/*
 * Called from walt_module_init() rather than from walt_init(), which is the
 * deferred walt_init_work worker: that worker blocks on
 * tick_sched_clock_completion, i.e. on the first scheduler tick, so anything
 * initialised there happens an unbounded time after sched-walt.ko load.
 * walt_register_cpuctl_hint_cb() is exported and callable as soon as the
 * module's symbols are live, so qcom_cpuctl can register its writer while
 * that worker is still parked. Creating the votable here keeps it valid
 * before any registration can be observed.
 */
void prefetcher_init(void)
{
	prefetch_votable = create_votable("prefetch", VOTE_SET_ANY, NULL,
					   prefetch_vote_unlocked_cb, NULL);
	if (IS_ERR(prefetch_votable)) {
		pr_crit("Unable to get votable for prefetch %ld\n",
			PTR_ERR(prefetch_votable));
		prefetch_votable = NULL;
		return;
	}

	/*
	 * The reverse order is also possible: qcom_cpuctl may have mapped its
	 * fastchannel and registered the writer before this ran, in which case
	 * its own resend found a NULL votable and was dropped. Push the current
	 * aggregate now so the hint is armed under either ordering.
	 */
	prefetcher_resend_hint();
}

/*
 * Entry point called once per window rollover, from update_running_avg()
 * immediately after smart_freq_update_reason_common(), so that the checks
 * above observe exactly the same per-window state smart_freq does.
 */
void prefetcher_window_rollover(void)
{
	prefetcher_update_window_votes();
}

/*
 * Out-of-band entry point for PREFETCH_GPU_BOOST, called from
 * walt_gpu_boost() once the GPU client's request has been accepted. Those
 * requests are rare and externally triggered, so reacting to them at the next
 * window rollover would add up to a full window of latency; voting from the
 * writer side instead makes the change visible immediately.
 */
void prefetcher_gpu_boost_update(void)
{
	vote(prefetch_votable, PREFETCH_GPU_BOOST, prefetch_check_gpu_boost(), 0);
}

/*
 * Re-pushes the current aggregate to cpucp. qcom_cpuctl's adpt_hint
 * fastchannel can come up several seconds into boot -- and only once it is
 * mapped does qcom_cpuctl register the hint writer -- so any vote taken
 * before that point was dispatched into a NULL callback and dropped. Without
 * a resend cpucp would keep its default until the aggregate next happened to
 * change, which under sustained load may never happen.
 *
 * rerun_election() re-invokes the vote callback with the current effective
 * result unconditionally, which is exactly what is wanted here. It is
 * NULL-safe, so a resend arriving before prefetcher_init() has created the
 * votable is dropped rather than dereferencing anything -- prefetcher_init()
 * repeats the push itself to cover exactly that case.
 */
void prefetcher_resend_hint(void)
{
	rerun_election(prefetch_votable);
}
