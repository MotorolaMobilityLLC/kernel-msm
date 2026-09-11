// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/sort.h>
#include "voter.h"
#include "trace.h"


static DEFINE_RAW_SPINLOCK(pipeline_lock);
static struct walt_task_struct *pipeline_wts[WALT_NR_CPUS];
int pipeline_nr;
static DEFINE_RAW_SPINLOCK(heavy_lock);
static struct walt_task_struct *heavy_wts[MAX_NR_PIPELINE];
unsigned int pipeline_swap_util_th;
cpumask_t available_pipeline_cpus[MAX_CLUSTERS] = { [0 ... MAX_CLUSTERS - 1] = CPU_MASK_NONE };

/* TODO remove this once manual pipeline is move to new design */
cpumask_t available_prime_cpus = CPU_MASK_NONE;
unsigned int pipeline_lower_cluster_id, pipeline_higher_cluster_id;
cpumask_t available_gold_cpus = CPU_MASK_NONE;
cpumask_t current_pipeline_cpus = CPU_MASK_NONE;
int have_heavy_list;
u32 total_util;
u32 least_pipeline_demand;

#define IPC_DEGRADATION_FACTOR 115
#define PIPELINE_2L_FACTOR 95
#define REARRANGE_HYST_MS	100ULL
#define PIPELINE_ENERGY_BAND 6
#define FIND_HEAVY_FAIL -1
#define FIND_HEAVY_WAIT 0
#define FIND_HEAVY_SUCCESS 1
#define CONFIG1 1
#define CONFIG2 2
#define PIPELINE_DEMOTION_HYST_MAX 5

enum pipeline_cpu_action {
	CPU_ALLOCATED, /* pipeline cpu is allocated for task */
	DOWNGRADE, /* based on demand task is allocated a lower cluster */
	UPGRADE, /* based on demand task is allocated a higher cluster */
	NEW_TASK /* new task in heavy_wts */
};

struct pipeline_task_status {
	uint cluster_id;
	enum pipeline_cpu_action action;
	u16  gold_demand;
};
struct pipeline_task_status status[MAX_NR_PIPELINE];

/*
 * This function always returns demand scaled to one cluster
 * configured in pipeline_demand_scaling_factor.
 */
u32 pipeline_demand(struct walt_task_struct *wts)
{
	u64 util =  scale_time_to_util(wts->coloc_demand);
	int scale, cpu = task_cpu(wts_to_ts(wts));
	int cluster_id = cpu_cluster(cpu)->id;

	if (!pipeline_demand_scaling)
		return util;

	scale = pipeline_demand_scaling_factor[cluster_id];
	if (scale == 0)
		return util;
	if (scale < 0)
		util = mult_frac(util, scale * -1, 100);
	if (scale > 0)
		util = mult_frac(util, 100, scale);

	return util;
}

/*
 * Vote on load_sync votables based on which clusters have active pipeline
 * tasks.  For every pair of distinct clusters (i, j), enable
 * load_sync[i][j] if and only if both cluster i and cluster j currently
 * host a pipeline task (i.e. a task with a valid pipeline_cpu in that
 * cluster).  This ensures that clusters actively participating in the
 * pipeline workload sync their loads from each other.
 */
static void pipeline_update_load_sync_votes(void)
{
	static unsigned long old_clusters;
	bool cluster_has_pipeline[MAX_CLUSTERS] = {};
	unsigned long new_clusters = 0;
	unsigned long flags;
	int i, j;

	raw_spin_lock_irqsave(&heavy_lock, flags);

	/* Only enable load sync when there are 3 or more auto pipeline tasks */
	if (have_heavy_list < PIPELINE_SYNC_NR) {
		raw_spin_unlock_irqrestore(&heavy_lock, flags);
		if (old_clusters == 0)
			return;
		/* removing votes */
		goto vote;
	}

	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		if (heavy_wts[i] && heavy_wts[i]->pipeline_cpu >= 0) {
			int cluster_id = cpu_cluster(heavy_wts[i]->pipeline_cpu)->id;

			new_clusters |= BIT(cluster_id);
			cluster_has_pipeline[cluster_id] = true;
		}
	}
	raw_spin_unlock_irqrestore(&heavy_lock, flags);

	if (old_clusters == new_clusters)
		return;

vote:
	/* Vote on each cluster-pair votable */
	for (i = 0; i < num_sched_clusters; i++) {
		for (j = 0; j < num_sched_clusters; j++) {
			if (i == j || !load_sync[i][j])
				continue;
			vote(load_sync[i][j], PIPELINE_SYNC,
			     cluster_has_pipeline[i] && cluster_has_pipeline[j], 0);
		}
	}

	old_clusters = new_clusters;
}

static void pipeline_update_spread_votes(bool enable)
{
	if (spread_tasks[0][1])
		vote(spread_tasks[0][1], PIPELINE_SPREAD, enable, 0);
}

int add_pipeline(struct walt_task_struct *wts)
{
	int i, pos = -1, ret = -ENOSPC;
	unsigned long flags;

	if (unlikely(walt_disabled))
		return -EAGAIN;

	raw_spin_lock_irqsave(&pipeline_lock, flags);

	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		if (wts == pipeline_wts[i]) {
			ret = 0;
			goto out;
		}

		if (pipeline_wts[i] == NULL)
			pos = i;
	}

	if (pos != -1) {
		pipeline_wts[pos] = wts;
		pipeline_nr++;
		ret = 0;
	}
out:
	raw_spin_unlock_irqrestore(&pipeline_lock, flags);
	return ret;
}

int remove_pipeline(struct walt_task_struct *wts)
{
	int i, j, ret = 0;
	unsigned long flags;

	if (unlikely(walt_disabled))
		return -EAGAIN;

	raw_spin_lock_irqsave(&pipeline_lock, flags);

	for (i = 0; i < WALT_NR_CPUS; i++) {
		if (wts == pipeline_wts[i]) {
			wts->low_latency &= ~WALT_LOW_LATENCY_PIPELINE_BIT;
			pipeline_wts[i] = NULL;
			pipeline_nr--;
			for (j = i; j < WALT_NR_CPUS - 1; j++) {
				pipeline_wts[j] = pipeline_wts[j + 1];
				pipeline_wts[j + 1] = NULL;
			}
			goto out;
		}
	}
out:
	raw_spin_unlock_irqrestore(&pipeline_lock, flags);
	return ret;
}

void remove_heavy(struct walt_task_struct *wts)
{
	int i, j;
	unsigned long flags;

	if (unlikely(walt_disabled))
		return;

	raw_spin_lock_irqsave(&heavy_lock, flags);
	if (!(wts->low_latency & WALT_LOW_LATENCY_HEAVY_BIT))
		goto out;

	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		if (wts == heavy_wts[i]) {
			wts->low_latency &= ~WALT_LOW_LATENCY_HEAVY_BIT;
			wts->pipeline_demotion_hyst = 0;
			if (wts->pipeline_cpu > -1)
				have_heavy_list--;
			heavy_wts[i] = NULL;
			for (j = i; j < MAX_NR_PIPELINE - 1; j++) {
				heavy_wts[j] = heavy_wts[j + 1];
				heavy_wts[j + 1] = NULL;
			}
			goto out;
		}
	}
out:
	raw_spin_unlock_irqrestore(&heavy_lock, flags);
}

void remove_special_task(void)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&heavy_lock, flags);
	/*
	 * Although the pipeline special task designation is removed,
	 * if the task is not dead (i.e. this function was called from sysctl context)
	 * the task will continue to enjoy pipeline privileges until the next update in
	 * find_heaviest_topapp()
	 */
	pipeline_special_task = NULL;
	raw_spin_unlock_irqrestore(&heavy_lock, flags);
}

void set_special_task(struct task_struct *pipeline_special_local)
{
	unsigned long flags;
	struct walt_task_struct *wts;

	if (!pipeline_special_local)
		return;
	raw_spin_lock_irqsave(&heavy_lock, flags);
	if (pipeline_special_task == pipeline_special_local) {
		raw_spin_unlock_irqrestore(&heavy_lock, flags);
		return;
	}
	wts = (struct walt_task_struct *)android_task_vendor_data(pipeline_special_local);
	pipeline_special_task = pipeline_special_local;
	/* reset pipeline_cpu and let allocation reassign cpu */
	wts->pipeline_cpu = -1;
	raw_spin_unlock_irqrestore(&heavy_lock, flags);
}

cpumask_t cpus_for_pipeline = { CPU_BITS_NONE };

/* always set unisolation for max cluster, for pipeline tasks */
static inline void pipeline_set_unisolation(bool set, int flag)
{
	static bool unisolation_state;
	static unsigned int enable_pipeline_unisolation;
	static cpumask_t unisolated_cpus = CPU_MASK_NONE;
	static int last_nr;
	cpumask_t new_cpus = CPU_MASK_NONE;
	int cpu, i;
	bool nr_changed = false;

	if (!set)
		enable_pipeline_unisolation &= ~(1 << flag);
	else
		enable_pipeline_unisolation |= (1 << flag);

	if (unisolation_state && !enable_pipeline_unisolation) {
		unisolation_state = false;
		for_each_cpu(cpu, &unisolated_cpus)
			vote(unhalt_votable[cpu], UNHALT_PIPELINE, 1, HALT);
		cpumask_clear(&unisolated_cpus);
		for_each_cpu(cpu, &pipeline_support_cpus)
			vote(unhalt_votable[cpu], UNHALT_PIPELINE_SUPPORT, 1, HALT);
		last_nr = 0;

		return;
	}

	if (!enable_pipeline_unisolation)
		return;

	/* Build new set of actual pipeline CPUs being used */
	/* TODO: remove this after specifically tetsing latest patchset */
	if (flag == AUTO_PIPELINE) {
		if (last_nr != have_heavy_list) {
			nr_changed = true;
			last_nr = have_heavy_list;
		}

		/* heavy_lock is held by caller */
		if (sysctl_single_thread_pipeline) {
			if (heavy_wts[0] && heavy_wts[0]->pipeline_cpu >= 0)
				cpumask_set_cpu(heavy_wts[0]->pipeline_cpu, &new_cpus);
		} else {
			if (nr_changed) {
				for_each_cpu(cpu, &pipeline_support_cpus)
					vote(unhalt_votable[cpu], UNHALT_PIPELINE_SUPPORT, 1,
						(last_nr > 2) ? UNHALT : HALT);
			}
			for (i = 0; i < MAX_NR_PIPELINE; i++) {
				if (heavy_wts[i] && heavy_wts[i]->pipeline_cpu >= 0)
					cpumask_set_cpu(heavy_wts[i]->pipeline_cpu, &new_cpus);
			}
		}
	} else {
		unsigned long flags;
		if (last_nr != pipeline_nr) {
			nr_changed = true;
			last_nr = pipeline_nr;
		}

		raw_spin_lock_irqsave(&pipeline_lock, flags);
		if (nr_changed) {
			for_each_cpu(cpu, &pipeline_support_cpus)
				vote(unhalt_votable[cpu], UNHALT_PIPELINE_SUPPORT, 1,
								(last_nr > 2) ? UNHALT : HALT);
		}
		for (i = 0; i < WALT_NR_CPUS; i++) {
			if (pipeline_wts[i] && pipeline_wts[i]->pipeline_cpu >= 0)
				cpumask_set_cpu(pipeline_wts[i]->pipeline_cpu, &new_cpus);
		}
		raw_spin_unlock_irqrestore(&pipeline_lock, flags);
	}

	/* HALT CPUs that have been dropped from the pipeline */
	for_each_cpu_andnot(cpu, &unisolated_cpus, &new_cpus)
		vote(unhalt_votable[cpu], UNHALT_PIPELINE, 1, HALT);

	/* UNHALT CPUs that have been added to the pipeline */
	for_each_cpu_andnot(cpu, &new_cpus, &unisolated_cpus)
		vote(unhalt_votable[cpu], UNHALT_PIPELINE, 1, UNHALT);

	cpumask_copy(&unisolated_cpus, &new_cpus);
	unisolation_state = true;
}

/*
 * sysctl_sched_heavy_nr or sysctl_sched_pipeline_util_thres can change at any moment in time.
 * as a result, the ability to set/clear unisolation state for a particular type of pipeline, is
 * hindered. Detect a transition and reset the unisolation state of the pipeline method no longer
 * in use.
 */
static inline void pipeline_reset_unisolation_state(void)
{
	static bool last_auto_pipeline;

	if ((sysctl_sched_heavy_nr || sysctl_sched_pipeline_util_thres) && !last_auto_pipeline) {
		pipeline_set_unisolation(false, MANUAL_PIPELINE);
		last_auto_pipeline = true;
	} else if (!sysctl_sched_heavy_nr &&
			!sysctl_sched_pipeline_util_thres && last_auto_pipeline) {
		pipeline_set_unisolation(false, AUTO_PIPELINE);
		last_auto_pipeline = false;
	}
}

static inline bool special_pipeline_thres_valid(void)
{
	struct walt_task_struct *special_wts = (struct walt_task_struct *)
			android_task_vendor_data(pipeline_special_task);

	if (pipeline_demand(special_wts) < sysctl_pipeline_special_task_util_thres)
		return true;

	return false;
}

static inline bool should_pipeline_pin_special(void)
{
	if (!pipeline_special_task)
		return false;

	if (!soc_feat(SOC_ENABLE_SINGLE_THREAD_PIPELINE_PINNING) &&
			!heavy_wts[MAX_NR_PIPELINE - 1])
		return false;

	return special_pipeline_thres_valid();
}

static int load_cmp_func(const void *tsk1, const void *tsk2)
{
	struct walt_task_struct **wts1 = (struct walt_task_struct **)tsk1;
	struct walt_task_struct **wts2 = (struct walt_task_struct **)tsk2;

	if (unlikely(!wts1 || !wts2 || !*wts1 || !*wts2))
		return -1;

	return pipeline_demand(*wts2) - (pipeline_demand(*wts1));
}

#define DEFAULT_PENALTY			10
#define DEFAULT_BONUS			5
#define LST_LOW_DEMAND_PENALTY		5
#define MAX_ACTIVITY_CNT		250
#define LST_PIPELINE_SKIP_THRESHOLD	25
u32 min_activity_cnt;
static int find_heaviest_topapp(u64 window_start)
{
	struct walt_related_thread_group *grp;
	struct walt_task_struct *wts;
	unsigned long flags;
	static u64 last_rearrange_ns;
	u64 rearrange_target_ns = 0;
	int i, j, start, sort_start, delta = 0;
	struct walt_task_struct *heavy_wts_to_drop[MAX_NR_PIPELINE];
	u32 pipeline_demand_to_be, pipeline_demand_heavy;
	int pipeline_cnt = 0;

	if (num_sched_clusters < 2)
		return FIND_HEAVY_FAIL;

	/* lazy enabling disabling until 100mS for colocation or heavy_nr change */
	grp = lookup_related_thread_group(DEFAULT_CGROUP_COLOC_ID);
	if (!grp || (!sysctl_sched_heavy_nr && !sysctl_sched_pipeline_util_thres) ||
		cpumask_empty(&cpus_for_pipeline) || (sysctl_pipeline_force_config <= 0)) {
		if (have_heavy_list) {
			raw_spin_lock_irqsave(&heavy_lock, flags);
			for (i = 0; i < MAX_NR_PIPELINE; i++) {
				if (heavy_wts[i]) {
					heavy_wts[i]->low_latency &= ~WALT_LOW_LATENCY_HEAVY_BIT;
					heavy_wts[i]->pipeline_cpu = -1;
					heavy_wts[i]->pipeline_demotion_hyst = 0;
					heavy_wts[i] = NULL;
				}
			}
			have_heavy_list = 0;
			raw_spin_unlock_irqrestore(&heavy_lock, flags);

			pipeline_set_unisolation(false, AUTO_PIPELINE);
			pipeline_update_spread_votes(false);
			pipeline_update_load_sync_votes();
		}
		last_rearrange_ns = window_start;
		least_pipeline_demand = 0;
		return FIND_HEAVY_FAIL;
	}

	if (likely(heavy_wts[0]))
		rearrange_target_ns = last_rearrange_ns +
				((u64)sysctl_pipeline_rearrange_delay_ms[0] * MSEC_TO_NSEC);
	else
		rearrange_target_ns = last_rearrange_ns + (250ULL * MSEC_TO_NSEC);

	if (last_rearrange_ns && (window_start < rearrange_target_ns))
		return FIND_HEAVY_WAIT;

	last_rearrange_ns = window_start;
	raw_spin_lock_irqsave(&grp->lock, flags);
	raw_spin_lock(&heavy_lock);

	/* remember the old ones in _to_drop[] */
	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		heavy_wts_to_drop[i] = heavy_wts[i];
		heavy_wts[i] = NULL;
	}

	/* Assign user specified one (if exists) to slot 0*/
	if (pipeline_special_task && special_pipeline_thres_valid()) {
		heavy_wts[0] = (struct walt_task_struct *)android_task_vendor_data(
				pipeline_special_task);
		start = 1;
	} else {
		start = 0;
	}

	/*
	 * Ensure that heavy_wts either contains the top 3 top-app tasks,
	 * or the user defined heavy task followed by the top 2 top-app tasks
	 */
	list_for_each_entry(wts, &grp->tasks, grp_list) {
		struct walt_task_struct *to_be_placed_wts = wts;
		unsigned int win_cnt = 0;
		int penalty = 0;
		bool skip = false;

		if (have_heavy_list) {
			win_cnt = atomic_read(&to_be_placed_wts->event_windows);
			to_be_placed_wts->prev_event_windows = win_cnt;
		} else {
			to_be_placed_wts->pipeline_activity_cnt = 0;
			to_be_placed_wts->active_frame_ns = 0;
			to_be_placed_wts->prev_event_windows = 0;
		}

		atomic_set(&to_be_placed_wts->event_windows, 0);

		pipeline_demand_to_be = pipeline_demand(to_be_placed_wts);
		/*
		 * Apply a penalty of DEFAULT_PENALTY to "to_be_placed_wts", assuming it won't
		 * be selected as a pipeline task.
		 * If it is later selected as a pipeline task, this penalty will be removed.
		 */
		if ((to_be_placed_wts->pipeline_cpu == -1) && (win_cnt < min_activity_cnt))
			to_be_placed_wts->pipeline_activity_cnt =
				max(to_be_placed_wts->pipeline_activity_cnt - DEFAULT_PENALTY, 0);

		/*
		 * Penalty is applied on the tasks which have less demand and
		 * were active for less than 4 windows.
		 */
		if ((pipeline_demand_to_be < min_demand_for_activity_cnt) && (win_cnt < 4)) {
			to_be_placed_wts->pipeline_activity_cnt =
					max(to_be_placed_wts->pipeline_activity_cnt -
									DEFAULT_PENALTY, 0);

			if (to_be_placed_wts->pipeline_cpu == -1)
				continue;
		}

		/*
		 * Calculate penalty for tasks:
		 * This is to ensure older pipeline task, which are currently not active gets
		 * filtered out from pipeline selection.
		 *
		 * If task is big (bigger than smallest pipeline task) then it's active
		 * window count is added to improve it's pipeline selection chances.
		 *
		 * If task is small in demand than the least heavy pipeline tasks then
		 * apply penalty of LST_LOW_DEMAND_PENALTY.
		 *
		 * If task is marked as LST add LST_LOW_DEMAND_PENALTY more to penalty.
		 */
		delta = pipeline_demand_to_be - least_pipeline_demand;
		if (delta >= 0) {
			if (pipeline_demand_to_be >= min_demand_for_activity_cnt)
				to_be_placed_wts->pipeline_activity_cnt += win_cnt;
		} else {
			penalty += LST_LOW_DEMAND_PENALTY;
		}

		if (to_be_placed_wts->lst)
			penalty += LST_LOW_DEMAND_PENALTY;

		to_be_placed_wts->pipeline_activity_cnt =
				max(to_be_placed_wts->pipeline_activity_cnt - penalty, 0);

		/*
		 * Ignore any LST task with either small pipeline count or task is not
		 * a pipeline task.
		 */
		if (to_be_placed_wts->lst &&
		    ((to_be_placed_wts->pipeline_activity_cnt < LST_PIPELINE_SKIP_THRESHOLD) ||
						(to_be_placed_wts->pipeline_cpu == -1))) {
			continue;
		}

		/* saturate pipeline count so that we have deterministic decay */
		if (to_be_placed_wts->pipeline_activity_cnt > MAX_ACTIVITY_CNT)
			to_be_placed_wts->pipeline_activity_cnt = MAX_ACTIVITY_CNT;

		/* skip user defined task as it's already part of the list */
		if (pipeline_special_task && (to_be_placed_wts == heavy_wts[0]))
			continue;

		/* skip recently forked thread, at least until next 2 evaluations */
		if ((to_be_placed_wts->mark_start_birth_ts > window_start) ||
			((window_start - to_be_placed_wts->mark_start_birth_ts) <
								(200ULL * MSEC_TO_NSEC)))
			continue;

		/* ensure the task can be placed on any of the potential pipeline cpus(NR3) */
		if (!cpumask_subset(&pipeline_config[sysctl_pipeline_force_config][NR_3],
				    &(wts_to_ts(wts)->cpus_mask)))
			continue;

		/* skip tasks which are not active since last 2 windows */
		if (sysctl_frame_rate) {
			if (likely(wts->active_frame_ns > 0))
				skip = (wts->active_frame_ns < (READ_ONCE(global_frame_ns) -
									(2 * frame_size_ns)));
			else
				wts->active_frame_ns = READ_ONCE(global_frame_ns);
		} else {
			skip = (to_be_placed_wts->mark_start <
						(window_start - (sched_ravg_window * 2)));
		}
		if (skip)
			continue;

		/* evaluate task for pipeline based on the pipeline_activity_cnt */
		for (i = start; i < MAX_NR_PIPELINE; i++) {
			if (!heavy_wts[i]) {
				heavy_wts[i] = to_be_placed_wts;
				break;
			} else if (to_be_placed_wts->pipeline_activity_cnt >=
					heavy_wts[i]->pipeline_activity_cnt) {
				struct walt_task_struct *tmp;

				pipeline_demand_heavy = pipeline_demand(heavy_wts[i]);

				if (to_be_placed_wts->pipeline_activity_cnt ==
							heavy_wts[i]->pipeline_activity_cnt) {
					if (pipeline_demand_to_be <= pipeline_demand_heavy)
						continue;
				}
				tmp = heavy_wts[i];
				heavy_wts[i] = to_be_placed_wts;
				to_be_placed_wts = tmp;
			}
		}
	}

	/*
	 * Determine how many of the top three pipeline tasks
	 * If "sched_heavy_nr" node is set, the util threshold is ignored.
	 */
	total_util = 0;
	if (sysctl_sched_heavy_nr) {
		for (i = sysctl_sched_heavy_nr; i < MAX_NR_PIPELINE; i++)
			heavy_wts[i] = NULL;
	} else {
		for (i = 0; i < MAX_NR_PIPELINE; i++) {
			if (i < 3) {
				if (heavy_wts[i])
					total_util += pipeline_demand(heavy_wts[i]);
				else
					heavy_wts[i] = NULL;
			}
		}

		/*
		 * Note : For NR4 this is Not applicable, current design is NR4 always via
		 * force
		 */
		if (total_util < sysctl_sched_pipeline_util_thres) {
			for (i = 2; i < MAX_NR_PIPELINE; i++)
				heavy_wts[i] = NULL;
		}
	}

	/* reset tasks that are no longer eligible for pipeline */
	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		bool reset = true;

		if (!heavy_wts_to_drop[i])
			continue;
		for (j = 0; j < MAX_NR_PIPELINE; j++) {
			if (!heavy_wts[j])
				continue;

			if (sysctl_single_thread_pipeline) {
				if (heavy_wts_to_drop[i] == heavy_wts[0]) {
					reset = false;
					break;
				}
			} else {
				if (heavy_wts_to_drop[i] == heavy_wts[j]) {
					reset = false;
					break;
				}
			}
		}
		if (reset) {
			heavy_wts_to_drop[i]->low_latency &= ~WALT_LOW_LATENCY_HEAVY_BIT;
			heavy_wts_to_drop[i]->pipeline_cpu = -1;
			heavy_wts_to_drop[i]->pipeline_demotion_hyst = 0;
			if (heavy_wts_to_drop[i]->prev_event_windows < min_activity_cnt)
				heavy_wts_to_drop[i]->pipeline_activity_cnt =
					max(heavy_wts_to_drop[i]->pipeline_activity_cnt -
						DEFAULT_PENALTY, 0);
		}

	}

	/*
	 * Under single-thread pipeline scenario, it is possible that not all
	 * heavy tasks have WALT_LOW_LATENCY_HEAVY_BIT bit.  Ensure that all
	 * the heavy tasks have WALT_LOW_LATENCY_HEAVY_BIT set.
	 */
	least_pipeline_demand = INT_MAX;
	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		if (heavy_wts[i]) {
			pipeline_cnt++;
			heavy_wts[i]->low_latency |= WALT_LOW_LATENCY_HEAVY_BIT;
			/*
			 * least_pipeline_demand: tracks smallest pipeline task, this is used
			 * for calculation of penalty during pipeline task selection.
			 */
			pipeline_demand_heavy = pipeline_demand(heavy_wts[i]);
			/* pipeline selection count is only applied if task is big enough */
			if ((pipeline_demand_heavy > min_demand_for_activity_cnt) &&
					(heavy_wts[i]->prev_event_windows >= min_activity_cnt))
				heavy_wts[i]->pipeline_activity_cnt += DEFAULT_BONUS;
			if (pipeline_demand_heavy <= least_pipeline_demand)
				least_pipeline_demand = pipeline_demand_heavy;

		}
	}

	have_heavy_list = pipeline_cnt;
	/* sort heavy list based on demand */
	sort_start = start;
	if ((have_heavy_list - sort_start) > 1)
		sort(&heavy_wts[sort_start], sort_start ? have_heavy_list - 1 : have_heavy_list,
			sizeof(heavy_wts[0]), load_cmp_func, NULL);

	raw_spin_unlock(&heavy_lock);
	raw_spin_unlock_irqrestore(&grp->lock, flags);
	return FIND_HEAVY_SUCCESS;
}

static inline void swap_pipeline_with_prime_locked(struct walt_task_struct *prime_wts,
						   struct walt_task_struct *other_wts)
{
	if (prime_wts && other_wts) {
		if (pipeline_demand(prime_wts) < pipeline_demand(other_wts)) {
			int cpu;

			cpu = other_wts->pipeline_cpu;
			other_wts->pipeline_cpu = prime_wts->pipeline_cpu;
			prime_wts->pipeline_cpu = cpu;
			trace_sched_pipeline_swapped(other_wts, prime_wts);
		}
	} else if (!prime_wts && other_wts) {
		/* if prime preferred died promote gold to prime, assumes 1 prime */
		if (have_heavy_list) {
			int cpu = cpumask_first(&available_prime_cpus);

			if (cpu < nr_cpu_ids) {
				cpumask_clear_cpu(other_wts->pipeline_cpu,
						  &available_gold_cpus);
				other_wts->pipeline_cpu = cpu;
				cpumask_clear_cpu(cpu, &available_prime_cpus);
			}
		} else {
			other_wts->pipeline_cpu =
				cpumask_last(&sched_cluster[pipeline_higher_cluster_id]->cpus);
		}
		trace_sched_pipeline_swapped(other_wts, prime_wts);
	}
}

static inline bool delay_rearrange(u64 window_start, int pipeline_type, bool force)
{
	static u64 last_rearrange_ns[MAX_PIPELINE_TYPES];
	u64 next_rearrange = (u64)sysctl_pipeline_rearrange_delay_ms[1] * (u64)sched_ravg_window;

	if (!force && last_rearrange_ns[pipeline_type] &&
		(window_start < last_rearrange_ns[pipeline_type] + next_rearrange))
		return true;

	last_rearrange_ns[pipeline_type] = window_start;
	return false;
}

static inline void find_prime_and_max_tasks(struct walt_task_struct **wts_list,
					    struct walt_task_struct **prime_wts,
					    struct walt_task_struct **other_wts)
{
	int i;
	int max_demand = 0, demand;

	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		struct walt_task_struct *wts = wts_list[i];

		if (wts == NULL)
			continue;

		if (wts->pipeline_cpu < 0)
			continue;

		if (is_max_possible_cluster_cpu(wts->pipeline_cpu)) {
			if (prime_wts)
				*prime_wts = wts;
		} else {
			demand = pipeline_demand(wts);
			if (other_wts && demand > max_demand) {
				max_demand = demand;
				*other_wts = wts;
			}
		}
	}
}

/*
 * TODO: only used with manual pipeline NR <=2
 * Use gold cluster ID to check prime worthiness, later will
 * update this to use dynamic logic foe multicluster support.
 */
static inline bool is_prime_worthy(struct walt_task_struct *wts)
{
	struct task_struct *p;

	if (wts == NULL)
		return false;

	if (num_sched_clusters < 2)
		return true;

	p = wts_to_ts(wts);

	/*
	 * Assume the first row of cpu arrays represents the order of clusters
	 * in magnitude of capacities, where the last column represents prime,
	 * and the second to last column represents golds
	 */
	return !task_fits_max(p, cpumask_last(&cpu_array[0][pipeline_lower_cluster_id]));
}

static void assign_single_cluster_pipeline_cpus(void)
{
	int i, cpu;
	cpumask_t available_cpus = CPU_MASK_NONE;

	if (sysctl_single_thread_pipeline)
		return;

	cpumask_and(&available_cpus, &current_pipeline_cpus, cpu_online_mask);
	have_heavy_list = 0;
	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		if (heavy_wts[i]) {
			have_heavy_list++;
			cpu = heavy_wts[i]->pipeline_cpu;
			if (cpu != -1)
				cpumask_clear_cpu(cpu, &available_cpus);
		}
	}
	for (i = 0; i < have_heavy_list; i++) {
		if (heavy_wts[i] && (heavy_wts[i]->pipeline_cpu == -1) &&
						!cpumask_empty(&available_cpus)) {
			heavy_wts[i]->pipeline_cpu = cpumask_first(&available_cpus);
			cpumask_clear_cpu(heavy_wts[i]->pipeline_cpu, &available_cpus);
		}
	}
}

/*
 * Initial allocation of pipeline cluster for task in heavy wts as per their demand.
 * If the task gets same cluster as it's pipeline cpu then it maintains it's
 * pipeline_cpu, otherwise based on it's cluster allocation it is marked as an
 * upgrade or downgrade.
 * Later this temporary allocation is evaluated by comparing task's demand
 * with other tasks in the array and it there is a delta greater than swap threshold
 * then only tasks are swapped.
 */
static void update_initial_pipeline_alloc(int min_cluster)
{
	int i, num_cpus, cluster_id = 0;
	int prev_cluster = -1;
	u32 demand;
	bool top_wts_assigned = false;

	/* TODO: add t0-bias code if required here */

	/* special task */
	if (heavy_wts[0] && pipeline_special_task && special_pipeline_thres_valid()) {
		/*
		 * not checking fitness as this is special and has to be pinned
		 * to max cap pipeline cpu.
		 */
		demand = pipeline_demand(heavy_wts[0]);
		if (heavy_wts[0]->pipeline_cpu >= 0) {
			cluster_id = cpu_cluster(heavy_wts[0]->pipeline_cpu)->id;
			if (cpumask_test_cpu(heavy_wts[0]->pipeline_cpu,
							&available_pipeline_cpus[cluster_id])) {
				status[0].cluster_id = cluster_id;
				status[0].action = CPU_ALLOCATED;
				status[0].gold_demand = demand;
				cpumask_clear_cpu(heavy_wts[0]->pipeline_cpu,
							&available_pipeline_cpus[cluster_id]);
			}

		} else {
			for (i = num_sched_clusters - 1; i >= 0; i--) {
				if (cpumask_empty(&available_pipeline_cpus[i]))
					continue;

				status[0].cluster_id = i;
				status[0].action = CPU_ALLOCATED;
				status[0].gold_demand = demand;
				heavy_wts[0]->pipeline_cpu =
							cpumask_first(&available_pipeline_cpus[i]);
				cpumask_clear_cpu(heavy_wts[0]->pipeline_cpu,
							&available_pipeline_cpus[i]);
				break;
			}
		}
		top_wts_assigned = true;
	}


	cluster_id = 0;
	for (i = MAX_NR_PIPELINE - 1; i >= top_wts_assigned ? 1 : 0; ) {
		if (prev_cluster != cluster_id) {
			num_cpus = cpumask_weight(&available_pipeline_cpus[cluster_id]);
			prev_cluster = cluster_id;
		}

		if (!num_cpus) {
			cluster_id = min(cluster_id + 1, num_sched_clusters);
			if (cluster_id == num_sched_clusters)
				break;

			continue;
		}

		if (heavy_wts[i]) {
			int cpu = heavy_wts[i]->pipeline_cpu;
			int pipeline_cid = -1;

			demand = pipeline_demand(heavy_wts[i]);
			status[i].gold_demand = demand;
			if (cpu >= 0) {
				pipeline_cid = cpu_cluster(cpu)->id;
				if (pipeline_cid == cluster_id) {
					if (cpumask_test_cpu(cpu,
						     &available_pipeline_cpus[cluster_id])) {
						status[i].cluster_id = cluster_id;
						status[i].action = CPU_ALLOCATED;
						cpumask_clear_cpu(cpu,
							  &available_pipeline_cpus[cluster_id]);
						if ((cluster_id > min_cluster) &&
							(heavy_wts[i]->pipeline_demotion_hyst <
								    PIPELINE_DEMOTION_HYST_MAX))
							heavy_wts[i]->pipeline_demotion_hyst++;
					} else {
						// treat task as new as cpu is not available in
						// desired cluster.
						status[i].cluster_id = cluster_id;
						status[i].action = NEW_TASK;
						heavy_wts[i]->pipeline_cpu = -1;
					}
					num_cpus--;
				} else if (pipeline_cid > cluster_id) {
					status[i].cluster_id = cluster_id;
					status[i].action = DOWNGRADE;
					num_cpus--;
				} else {
					status[i].cluster_id = cluster_id;
					status[i].action = UPGRADE;
					num_cpus--;
				}
			} else {
				status[i].cluster_id = cluster_id;
				status[i].action = NEW_TASK;
				num_cpus--;
			}
		}

		i--;
	}
}

static void pipeline_rearrange(struct walt_rq *wrq, int found_topapp)
{
	int i, j, nr, last_cluster = 0;
	int cpu, prev_cluster;
	struct walt_sched_cluster *cluster;
	int min_cluster = -1;

	if ((found_topapp == FIND_HEAVY_FAIL) || (found_topapp == FIND_HEAVY_WAIT))
		return;

	raw_spin_lock(&heavy_lock);

	nr = have_heavy_list >= 4 ? NR_4 : (have_heavy_list < 3) ? NR_2 : NR_3;
	cpumask_copy(&current_pipeline_cpus, &pipeline_config[sysctl_pipeline_force_config][nr]);
	i = 0;
	for_each_sched_cluster(cluster) {
		if (cpumask_and(&available_pipeline_cpus[cluster->id], &cluster->cpus,
								&current_pipeline_cpus)) {
			cpumask_and(&available_pipeline_cpus[cluster->id], cpu_online_mask,
					&available_pipeline_cpus[cluster->id]);
			i++;
			if (min_cluster == -1)
				min_cluster = cluster->id;
		}
	}

	if (i == 1) {
		assign_single_cluster_pipeline_cpus();
		goto out;
	}

	update_initial_pipeline_alloc(min_cluster);

	/* update unassigned tasks */
	for (i = MAX_NR_PIPELINE - 1; i >= 0; i--) {
		if (!heavy_wts[i])
			continue;

		if ((status[i].action == CPU_ALLOCATED) || (status[i].action == NEW_TASK))
			continue;

		cpu = heavy_wts[i]->pipeline_cpu;
		prev_cluster = (cpu >= 0) ? cpu_cluster(cpu)->id : -1;
		if (status[i].action == DOWNGRADE) {
			for (j = i - 1; j >= 0; j--) {
				if (!heavy_wts[j])
					break;
				if ((status[j].action == CPU_ALLOCATED) ||
				    (prev_cluster != status[j].cluster_id))
					continue;

				break;
			}

			/* ignore downgrade if demand delta is not above 150 */
			if ((j >= 0) && heavy_wts[j] &&
			    (status[j].gold_demand <=
			     (status[i].gold_demand + pipeline_swap_util_th))) {
				if (cpumask_test_cpu(cpu,
						     &available_pipeline_cpus[prev_cluster])) {
					status[i].cluster_id = prev_cluster;
					status[i].action = CPU_ALLOCATED;
					cpumask_clear_cpu(cpu,
							  &available_pipeline_cpus[prev_cluster]);
					if (heavy_wts[i]->pipeline_demotion_hyst <
								    PIPELINE_DEMOTION_HYST_MAX)
						heavy_wts[i]->pipeline_demotion_hyst++;
				}
			}

			/* hysteresis: defer demotion while counter > 0 */
			if (status[i].action == DOWNGRADE) {
				if (heavy_wts[i]->pipeline_demotion_hyst > 0) {
					if (cpumask_test_cpu(cpu,
						     &available_pipeline_cpus[prev_cluster])) {
						heavy_wts[i]->pipeline_demotion_hyst--;
						status[i].cluster_id = prev_cluster;
						status[i].action = CPU_ALLOCATED;
						cpumask_clear_cpu(cpu,
							  &available_pipeline_cpus[prev_cluster]);
					}
				}
			}
		}

		if (status[i].action == UPGRADE) {
			for (j = i + 1; j < MAX_NR_PIPELINE; j++) {
				if (!heavy_wts[j])
					break;
				if ((status[j].action == CPU_ALLOCATED) ||
				    (prev_cluster != status[j].cluster_id))
					continue;

				break;
			}

			/* ignore downgrade if demand delta is not above 150 */
			if ((j < MAX_NR_PIPELINE) && heavy_wts[j] &&
			    ((status[j].gold_demand + pipeline_swap_util_th) >=
			     status[i].gold_demand)) {
				if (cpumask_test_cpu(cpu,
						     &available_pipeline_cpus[prev_cluster])) {
					status[i].cluster_id = prev_cluster;
					status[i].action = CPU_ALLOCATED;
					cpumask_clear_cpu(cpu,
							  &available_pipeline_cpus[prev_cluster]);
				}
			}
		}
	}

	/* assign remaining cpus */
	last_cluster = 0;
	for (i = have_heavy_list - 1; i >= 0; i--) {
		if (status[i].action != CPU_ALLOCATED) {
			for (j = last_cluster; j < num_sched_clusters; j++) {
				if (cpumask_empty(&available_pipeline_cpus[j]))
					continue;

				last_cluster = j;
				heavy_wts[i]->pipeline_cpu = cpumask_first(
								   &available_pipeline_cpus[j]);
				cpumask_clear_cpu(heavy_wts[i]->pipeline_cpu,
						  &available_pipeline_cpus[j]);
				break;
			}
		}
	}

out:
	if (trace_sched_pipeline_tasks_enabled()) {
		for (i = 0; i < MAX_NR_PIPELINE; i++) {
			if (heavy_wts[i])
				trace_sched_pipeline_tasks(AUTO_PIPELINE, i, heavy_wts[i],
							have_heavy_list, total_util,
							should_pipeline_pin_special(),
							sysctl_pipeline_force_config);
		}
	}

	pipeline_set_unisolation(true, AUTO_PIPELINE);
	pipeline_update_spread_votes(true);
	raw_spin_unlock(&heavy_lock);
	pipeline_update_load_sync_votes();
}

static void rearrange_pipeline_preferred_cpus(u64 window_start)
{
	unsigned long flags;
	struct walt_task_struct *wts;
	bool set_unisolation = false;
	u32 max_demand = 0;
	struct walt_task_struct *prime_wts = NULL;
	struct walt_task_struct *other_wts = NULL;
	static int assign_cpu = -1;
	static bool last_set_unisolation;
	int i, nr = pipeline_nr >= 4 ? NR_4 : (pipeline_nr < 3) ? NR_2 : NR_3;
	u32 demand;

	if (sysctl_sched_heavy_nr || sysctl_sched_pipeline_util_thres)
		return;

	if (num_sched_clusters < 2)
		return;

	if (!pipeline_nr)
		goto out;

	if (delay_rearrange(window_start, MANUAL_PIPELINE, false))
		goto out;

	raw_spin_lock_irqsave(&pipeline_lock, flags);

	/*
	 * TODO: Manual pipeline only supportg 2 cluster pipeline and pipeline cpu
	 * configurations via sysctl should comply with the 2 cluster configuration.
	 */
	cpumask_copy(&current_pipeline_cpus,
				&pipeline_config[sysctl_pipeline_force_config][nr]);
	cpumask_and(&available_gold_cpus, cpu_online_mask,
		&sched_cluster[cpu_cluster(cpumask_first(&current_pipeline_cpus))->id]->cpus);
	cpumask_and(&available_prime_cpus, cpu_online_mask,
		&sched_cluster[cpu_cluster(cpumask_last(&current_pipeline_cpus))->id]->cpus);
	cpumask_and(&available_gold_cpus,
				&available_gold_cpus, &current_pipeline_cpus);
	cpumask_and(&available_prime_cpus,
				&available_prime_cpus, &current_pipeline_cpus);

	set_unisolation = true;

	for (i = 0; i < WALT_NR_CPUS; i++) {
		wts = pipeline_wts[i];

		if (!wts)
			continue;

		if (!wts->grp)
			wts->pipeline_cpu = -1;

		/*
		 * assumes that if one pipeline doesn't have preferred set,
		 * all pipelines too do not have it set
		 */
		if (wts->pipeline_cpu == -1) {
			assign_cpu = cpumask_next_and(assign_cpu,
						&current_pipeline_cpus, cpu_online_mask);

			if (assign_cpu >= nr_cpu_ids)
				/* reset and rotate the cpus */
				assign_cpu = cpumask_next_and(-1,
						&current_pipeline_cpus, cpu_online_mask);

			if (assign_cpu >= nr_cpu_ids)
				wts->pipeline_cpu = -1;
			else
				wts->pipeline_cpu = assign_cpu;
		}

		if (wts->pipeline_cpu != -1) {
			if (is_max_possible_cluster_cpu(wts->pipeline_cpu)) {
				/* assumes just one prime */
				prime_wts = wts;
			} else {
				demand = pipeline_demand(wts);
				if (demand > max_demand) {
					max_demand = demand;
					other_wts = wts;
				}
			}
		}
	}

	if (pipeline_nr <= 2) {
		set_unisolation = false;
		if (prime_wts && !is_prime_worthy(prime_wts)) {
			/* demote prime_wts, it is not worthy */
			assign_cpu = cpumask_next_and(assign_cpu,
						&current_pipeline_cpus, cpu_online_mask);
			if (assign_cpu >= nr_cpu_ids)
				/* reset and rotate the cpus */
				assign_cpu = cpumask_next_and(-1,
							&current_pipeline_cpus, cpu_online_mask);
			if (assign_cpu >= nr_cpu_ids)
				prime_wts->pipeline_cpu = -1;
			else
				prime_wts->pipeline_cpu = assign_cpu;
			prime_wts = NULL;
		}

		if (!prime_wts && is_prime_worthy(other_wts)) {
			/* promote other_wts to prime, it is worthy */
			swap_pipeline_with_prime_locked(NULL, other_wts);
			set_unisolation = true;
		}

		if (prime_wts)
			set_unisolation = true;

		goto release_lock;
	}

	/* swap prime for nr_piprline >= 3 */
	swap_pipeline_with_prime_locked(prime_wts, other_wts);

	if (trace_sched_pipeline_tasks_enabled()) {
		for (i = 0; i < WALT_NR_CPUS; i++) {
			if (pipeline_wts[i] != NULL)
				trace_sched_pipeline_tasks(MANUAL_PIPELINE, i, pipeline_wts[i],
						pipeline_nr, 0, 0, 0);
		}
	}

release_lock:
	raw_spin_unlock_irqrestore(&pipeline_lock, flags);

out:
	if (set_unisolation ^ last_set_unisolation) {
		pipeline_set_unisolation(set_unisolation, MANUAL_PIPELINE);
		last_set_unisolation = set_unisolation;
	}
}

int pipeline_check(struct walt_rq *wrq)
{
	/* found_topapp should force rearrangement */
	int found_topapp = find_heaviest_topapp(wrq->window_start);

	pipeline_rearrange(wrq, found_topapp);
	rearrange_pipeline_preferred_cpus(wrq->window_start);
	pipeline_reset_unisolation_state();

	return found_topapp;
}

/*
 * pipeline_fits_smaller_cpus evaluates if a pipeline task should be treated as a misfit.
 * There are three possible outcomes:
 *	- ret -1: Continue evaluation with task_fits_max().
 *      - ret  0: Task should be treated as a misfit (does not fit on smaller CPUs).
 *      - ret  1: Task cannot be treated as a misfit (fits on smaller CPUs).
 *
 * If the number of pipeline tasks is 2 or fewer, continue evaluation of task_fits_max().
 * If the number of pipeline tasks is 3 or more:
 *	a) If the task is assigned a pipeline CPU which is a prime CPU, ret should be 0,
 *	indicating the task is a misfit.
 *	b) else, ret should be 1, indicating the task fits on the smaller CPUs and is not a
 *	misfit.
 */
int pipeline_fits_smaller_cpus(struct task_struct *p)
{
	struct walt_task_struct *wts = (struct walt_task_struct *)android_task_vendor_data(p);
	int pipeline_cpu = wts->pipeline_cpu;

	if (!pipeline_in_progress())
		return -1;

	if (pipeline_cpu == -1)
		return -1;

	if (have_heavy_list) {
		if (have_heavy_list < MAX_NR_PIPELINE)
			return -1;
	} else {
		if (pipeline_nr < MAX_NR_PIPELINE)
			return -1;
	}

	if (cpumask_test_cpu(pipeline_cpu, &cpu_array[0][num_sched_clusters - 1]))
		return 0;

	return 1;
}

/*
 * single thread pipeline, is to enable pipeline affinity for only one task
 * while the other two heavy task gets benefit of MVP status and avoid
 * pinning, this allows task to be placed on CPU based on energy evaluations.
 */
void walt_configure_single_thread_pipeline(unsigned int val)
{
	unsigned long flags;
	int i;

	raw_spin_lock_irqsave(&heavy_lock, flags);

	if (val) {
		for (i = 1; i < MAX_NR_PIPELINE; i++) {
			struct walt_task_struct *wts = heavy_wts[i];

			if (wts) {
				if (wts->pipeline_cpu > -1)
					have_heavy_list--;

				wts->pipeline_cpu = -1;
			}
		}
	}

	pipeline_set_unisolation(false, AUTO_PIPELINE);
	sysctl_single_thread_pipeline = val;

	/*
	 * only unisolate if we are enabling ST pipeline otherwise
	 * let AUTOPIPELINE flow to decide the core control.
	 */
	if (val && (heavy_wts[0] && is_max_possible_cluster_cpu(
						cpumask_last(&current_pipeline_cpus))))
		pipeline_set_unisolation(true, AUTO_PIPELINE);
	pipeline_update_spread_votes(val && (heavy_wts[0] &&
			     is_max_possible_cluster_cpu(cpumask_last(&current_pipeline_cpus))));


	raw_spin_unlock_irqrestore(&heavy_lock, flags);
}

void get_running_pipeline_task_cpumask(struct cpumask *mask)
{
	int i;
	struct task_struct *p;

	cpumask_clear(mask);

	/*
	 * Read heavy_wts[] and pipeline_wts[] without holding heavy_lock or
	 * pipeline_lock to avoid lock contention. Pipeline tasks rarely change,
	 * so the risk of a stale read is low. In the rare case where we boost
	 * the wrong CPU, the effect lasts only a few milliseconds. This is an
	 * intentional correctness-vs-efficiency trade-off.
	 */
	for (i = 0; i < MAX_NR_PIPELINE; i++) {
		if (heavy_wts[i]) {
			p = wts_to_ts(heavy_wts[i]);
			if (p && task_on_rq_queued(p))
				cpumask_set_cpu(task_cpu(p), mask);
		}

		if (pipeline_wts[i]) {
			p = wts_to_ts(pipeline_wts[i]);
			if (p && task_on_rq_queued(p))
				cpumask_set_cpu(task_cpu(p), mask);
		}
	}
}
