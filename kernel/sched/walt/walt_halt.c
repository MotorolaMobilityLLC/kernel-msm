// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#include <linux/cpu.h>
#include <linux/cpumask.h>
#include <linux/sched/isolation.h>
#include <trace/hooks/sched.h>

#include <linux/stringify.h>
#include <voter.h>
#include <walt.h>
#include "trace.h"

#define UNHALT_VOTABLE_NAME_LEN  sizeof("unhalt_votable-" __stringify(NR_CPUS))

#ifdef CONFIG_HOTPLUG_CPU

/* if a cpu is halting */
struct cpumask __cpu_halt_mask;
struct cpumask __cpu_partial_halt_mask;

/* WALT voter data */
struct halt_votable_data {
	int cpu;
	int current_result;
};

/* spin lock to allow calling from non-preemptible context */
static DEFINE_RAW_SPINLOCK(walt_drain_pending_lock);

/* the amount of time allowed for enqueue operations that happen
 * just after a halt operation.
 */
#define WALT_HALT_CHECK_THRESHOLD_NS 400000

/*
 * Remove a task from the runqueue and pretend that it's migrating. This
 * should prevent migrations for the detached task and disallow further
 * changes to tsk_cpus_allowed.
 */
static void
detach_one_task_core(struct task_struct *p, struct rq *rq,
		     struct list_head *tasks)
{
	walt_lockdep_assert_rq(rq, p);

	p->on_rq = TASK_ON_RQ_MIGRATING;
	deactivate_task(rq, p, 0);
	list_add(&p->se.group_node, tasks);
}

static void attach_tasks_core(struct list_head *tasks, struct rq *rq)
{
	struct task_struct *p;

	walt_lockdep_assert_rq(rq, NULL);

	while (!list_empty(tasks)) {
		p = list_first_entry(tasks, struct task_struct, se.group_node);
		list_del_init(&p->se.group_node);

		BUG_ON(task_rq(p) != rq);
		activate_task(rq, p, 0);
		p->on_rq = TASK_ON_RQ_QUEUED;
	}
}

/*
 * Migrate all tasks from the rq, sleeping tasks will be migrated by
 * try_to_wake_up()->select_task_rq().
 *
 * Called with rq->__lock held even though we'er in stop_machine() and
 * there's no concurrency possible, we hold the required locks anyway
 * because of lock validation efforts.
 *
 * The function will skip CPU pinned kthreads and proxy-blocked
 * tasks; proxy execution will migrate them to the owner's CPU
 * when the owner is scheduled.
 */
static void migrate_tasks(struct rq *dead_rq, struct rq_flags *rf)
{
	struct rq *rq = dead_rq;
	struct task_struct *next, *stop = rq->stop;
	LIST_HEAD(percpu_kthreads);
	unsigned int num_pinned_kthreads = 1;
	struct rq_flags orf = *rf;
	int dest_cpu;

	/*
	 * Fudge the rq selection such that the below task selection loop
	 * doesn't get stuck on the currently eligible stop task.
	 *
	 * We're currently inside stop_machine() and the rq is either stuck
	 * in the stop_machine_cpu_stop() loop, or we're executing this code,
	 * either way we should never end up calling schedule() until we're
	 * done here.
	 */
	rq->stop = NULL;

	/*
	 * put_prev_task() and pick_next_task() sched
	 * class method both need to have an up-to-date
	 * value of rq->clock[_task]
	 */
	update_rq_clock(rq);

	/* note the clock update in orf */
	orf.clock_update_flags |= RQCF_UPDATED;

	for (;;) {
		/*
		 * There's this thread running, bail when that's the only
		 * remaining thread:
		 */
		if (rq->nr_running == 1)
			break;

		next = pick_task(rq, rf);

		if (unlikely(next == RETRY_TASK))
			continue;

		if (walt_is_idle_task(next))
			break;

		/*
		 * Argh ... no iterator for tasks, we need to remove the
		 * kthread from the run-queue to continue.
		 */

		if (is_per_cpu_kthread(next)) {
			detach_one_task_core(next, rq, &percpu_kthreads);
			num_pinned_kthreads += 1;
			continue;
		}

		/*
		 * Skip tasks that are blocked on a mutex/rwsem.
		 * Proxy execution will migrate them to the owner's
		 * CPU when the owner is scheduled. Forcibly migrating
		 * them here would break the blocked_on chain.
		 */
		if (task_is_blocked(next)) {
			detach_one_task_core(next, rq, &percpu_kthreads);
			num_pinned_kthreads += 1;
			continue;
		}

		/*
		 * Rules for changing task_struct::cpus_mask are holding
		 * both pi_lock and rq->__lock, such that holding either
		 * stabilizes the mask.
		 *
		 * Drop rq->__lock is not quite as disastrous as it usually is
		 * because !cpu_active at this point, which means load-balance
		 * will not interfere. Also, stop-machine.
		 */
		rq_unlock(rq, rf);
		raw_spin_lock(&next->pi_lock);
		raw_spin_rq_lock(rq);
		rq_repin_lock(rq, rf);

		/*
		 * Since we're inside stop-machine, _nothing_ should have
		 * changed the task, WARN if weird stuff happened, because in
		 * that case the above rq->__lock drop is a fail too.
		 */
		if (task_rq(next) != rq || !task_on_rq_queued(next)) {
			raw_spin_unlock(&next->pi_lock);
			continue;
		}

		/* Find suitable destination for @next */
		dest_cpu = select_fallback_rq(dead_rq->cpu, next);

		if (cpu_of(rq) != dest_cpu && !is_migration_disabled(next)) {
			/* only perform a required migration */
			rq = __migrate_task(rq, rf, next, dest_cpu);

			if (rq != dead_rq) {
				rq_unlock(rq, rf);
				rq = dead_rq;
				*rf = orf;
				raw_spin_rq_lock(rq);
				rq_repin_lock(rq, rf);
			}
		} else {
			detach_one_task_core(next, rq, &percpu_kthreads);
			num_pinned_kthreads += 1;
		}

		raw_spin_unlock(&next->pi_lock);
	}

	if (num_pinned_kthreads > 1)
		attach_tasks_core(&percpu_kthreads, rq);

	rq->stop = stop;
}

void __balance_callbacks(struct rq *rq);

static int drain_rq_cpu_stop(void *data)
{
	struct rq *rq = this_rq();
	struct rq_flags rf;

	rq_lock_irqsave(rq, &rf);
	/* rq lock is pinned */

	/* bail out if this cpu is no longer in the halt mask */
	if (!cpumask_test_cpu(cpu_of(rq), cpu_halt_mask)) {
		rq_unlock_irqrestore(rq, &rf);
		return 0;
	}

	/* migrate tasks assumes that the lock is pinned, and will unlock/repin */
	migrate_tasks(rq, &rf);

	/* __balance_callbacks can unlock and relock the rq lock. unpin */
	rq_unpin_lock(rq, &rf);

	/*
	 * service any callbacks that were accumulated, prior to unlocking. such that
	 * any subsequent calls to rq_lock... will see an rq->balance_callback set to
	 * the default (0 or balance_push_callback);
	 */
	__balance_callbacks(rq);

	/* lock is no longer pinned, raw unlock using same flags as locking */
	raw_spin_rq_unlock_irqrestore(rq, rf.flags);

	return 0;
}

static int cpu_drain_rq(unsigned int cpu)
{
	if (!cpu_online(cpu))
		return 0;

	if (available_idle_cpu(cpu))
		return 0;

	/* this will schedule, must not be in atomic context */
	return stop_one_cpu(cpu, drain_rq_cpu_stop, NULL);
}

struct drain_thread_data {
	cpumask_t cpus_to_drain;
};

static struct drain_thread_data drain_data = {
	.cpus_to_drain = { CPU_BITS_NONE }
};

static int __ref try_drain_rqs(void *data)
{
	cpumask_t *cpus_ptr = &((struct drain_thread_data *)data)->cpus_to_drain;
	int cpu;
	unsigned long flags;

	while (!kthread_should_stop()) {
		raw_spin_lock_irqsave(&walt_drain_pending_lock, flags);
		if (cpumask_weight(cpus_ptr)) {
			cpumask_t local_cpus;

			cpumask_copy(&local_cpus, cpus_ptr);
			raw_spin_unlock_irqrestore(&walt_drain_pending_lock, flags);

			for_each_cpu(cpu, &local_cpus)
				cpu_drain_rq(cpu);

			raw_spin_lock_irqsave(&walt_drain_pending_lock, flags);
			cpumask_andnot(cpus_ptr, cpus_ptr, &local_cpus);

		}
		raw_spin_unlock_irqrestore(&walt_drain_pending_lock, flags);
		set_current_state(TASK_INTERRUPTIBLE);
		schedule();
		set_current_state(TASK_RUNNING);
	}

	return 0;
}

/*
 * parthalt_freq_lock: multiple CPUs in the same cluster can be partially
 * halted/unhalted concurrently (each under their own per-CPU vote_lock).
 * This lock protects the shared freq_cap[] cluster entry from concurrent
 * writes by CPUs belonging to the same cluster.
 */
static DEFINE_RAW_SPINLOCK(parthalt_freq_lock);

static void restrict_cpus_and_freq(int cpu)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&parthalt_freq_lock, flags);
	if (cpumask_test_cpu(cpu, cpu_partial_halt_mask) && is_state1())
		freq_cap[PARTIAL_HALT_CAP][cpu_cluster(cpu)->id] =
							sysctl_max_freq_partial_halt;
	else
		freq_cap[PARTIAL_HALT_CAP][cpu_cluster(cpu)->id] =
							FREQ_QOS_MAX_DEFAULT_VALUE;
	raw_spin_unlock_irqrestore(&parthalt_freq_lock, flags);

	update_smart_freq_capacities();
}

struct task_struct *walt_drain_thread;

static int halt_vote_unlocked_cb(struct votable *votable, void *data, int eff_result,
		int eff_client)
{
	struct halt_votable_data *vote_data = (struct halt_votable_data *)data;
	int cpu = vote_data->cpu;

	if ((eff_result == UNHALT) || (eff_result == PARTIAL))
		walt_smp_call_newidle_balance(cpu);

	if (eff_result == HALT) {
		/* migrate tasks off the cpu */
		/* signal and wakeup the drain kthread */

		wake_up_process(walt_drain_thread);
	}

	return 0;
}

static int halt_vote_locked_cb(struct votable *votable, void *data, int eff_result, int eff_client)
{
	struct halt_votable_data *vote_data = (struct halt_votable_data *)data;
	int cpu = vote_data->cpu;
	unsigned long flags;

	if (eff_result == HALT) {
		cpumask_clear_cpu(cpu, cpu_partial_halt_mask);
		cpumask_set_cpu(cpu, cpu_halt_mask);
		if (vote_data->current_result == PARTIAL)
			/* exiting partial, relax the cpufreq restriction */
			restrict_cpus_and_freq(cpu);
		raw_spin_lock_irqsave(&walt_drain_pending_lock, flags);
		cpumask_set_cpu(cpu, &drain_data.cpus_to_drain);
		raw_spin_unlock_irqrestore(&walt_drain_pending_lock, flags);
	} else if (eff_result == PARTIAL) {
		cpumask_set_cpu(cpu, cpu_partial_halt_mask);
		cpumask_clear_cpu(cpu, cpu_halt_mask);
		/* entering partial, restrict cpufreq */
		restrict_cpus_and_freq(cpu);
	} else /* assume UNHALT for all other values, including -EINVAL */ {
		cpumask_clear_cpu(cpu, cpu_partial_halt_mask);
		cpumask_clear_cpu(cpu, cpu_halt_mask);
		if (vote_data->current_result == PARTIAL)
			/* exiting partial, relax the cpufreq restriction */
			restrict_cpus_and_freq(cpu);
	}

	vote_data->current_result = eff_result;
	return 0;
}

int walt_pause_cpus(struct cpumask *cpus, enum pause_client client)
{
	int cpu;

	if (unlikely(walt_disabled))
		return -EAGAIN;

	if (unlikely((client < PAUSE_INDIRECT) || (client >= MAX_PAUSE_CLIENT)))
		return -EINVAL;

	for_each_cpu(cpu, cpus)
		vote(halt_votable[cpu], client, 1, HALT);

	return 0;
}
EXPORT_SYMBOL_GPL(walt_pause_cpus);

int walt_partial_pause_cpus(struct cpumask *cpus, enum pause_client client)
{
	int cpu;

	if (unlikely(walt_disabled))
		return -EAGAIN;

	if (unlikely((client < PAUSE_INDIRECT) || (client >= MAX_PAUSE_CLIENT)))
		return -EINVAL;

	for_each_cpu(cpu, cpus)
		vote(halt_votable[cpu], client, 1, PARTIAL);

	return 0;
}
EXPORT_SYMBOL_GPL(walt_partial_pause_cpus);

int walt_resume_cpus(struct cpumask *cpus, enum pause_client client)
{
	int cpu;

	if (walt_disabled)
		return -EAGAIN;

	if (unlikely((client < PAUSE_INDIRECT) || (client >= MAX_PAUSE_CLIENT)))
		return -EINVAL;

	for_each_cpu(cpu, cpus)
		vote(halt_votable[cpu], client, 1, UNHALT);

	return 0;
}
EXPORT_SYMBOL_GPL(walt_resume_cpus);

int walt_partial_resume_cpus(struct cpumask *cpus, enum pause_client client)
{
	int cpu;

	if (walt_disabled)
		return -EAGAIN;

	if (unlikely((client < PAUSE_INDIRECT) || (client >= MAX_PAUSE_CLIENT)))
		return -EINVAL;

	for_each_cpu(cpu, cpus)
		vote(halt_votable[cpu], client, 1, UNHALT);

	return 0;
}
EXPORT_SYMBOL_GPL(walt_partial_resume_cpus);

/* return true if the requested client has fully halted one of the cpus */
bool cpus_halted_by_client(struct cpumask *cpus, enum pause_client client)
{
	int cpu;

	for_each_cpu(cpu, cpus) {
		/* use the lockless variant to reduce overheads */
		if (get_client_vote_locked(halt_votable[cpu], client) == HALT)
			return true;
	}

	return false;
}

struct halt_votable_data halt_vote_data[WALT_NR_CPUS];
struct votable *halt_votable[WALT_NR_CPUS];
/*
 * Halt votable: Max votable
 * aggregates all client votes and applies maximum voted
 * value.
 *                   HALT Votable
 *               +------------------+
 *               |                  |core control
 *               |                  <------------
 *               |                  |
 *               |                  |
 *               |                  |
 *               |                  |Thermal
 *               |                  <------------
 *  Max. of All  |                  |
 *     <---------|   Max. Votable   |
 *               |                  |
 *               |                  |Hypervisor
 *               |                  <------------
 *               |                  |
 *               |                  |
 *               |                  |
 *               |                  |SBT
 *               |                  <------------
 *               |                  |
 *               +------------------+
 *
 */
static void walt_init_halt_voter(void)
{
	int i, cpu;

	/*
	 * votables:
	 * each CPU has one halt votable that can unhalt/halt/part_halt it.
	 */
	for_each_possible_cpu(cpu) {
		char str[24] = "";

		scnprintf(str, 24, "halt_votable-%d", cpu);
		halt_vote_data[cpu].cpu = cpu;
		halt_votable[cpu] = create_votable(str, VOTE_MAX,
						halt_vote_locked_cb, halt_vote_unlocked_cb,
						&halt_vote_data[cpu]);
		/* initialize votable clients in disabled vote state */
		for (i = PAUSE_INDIRECT; i < MAX_PAUSE_CLIENT; i++)
			vote(halt_votable[cpu], i, 1, UNHALT);
	}
}

static struct halt_votable_data unhalt_vote_data[WALT_NR_CPUS];
struct votable *unhalt_votable[WALT_NR_CPUS];
static int unhalt_vote_unlocked_cb(struct votable *votable, void *data, int eff_result,
		int eff_client)
{
	struct halt_votable_data *vote_data = (struct halt_votable_data *)data;
	int cpu = vote_data->cpu;
	int halt_type;

	if (eff_result == HALT)
		halt_type = HALT;
	else if (eff_result == PARTIAL)
		halt_type = PARTIAL;
	else /* assume UNHALT for all other values, including -EINVAL */
		halt_type = UNHALT;

	vote(halt_votable[cpu], PAUSE_INDIRECT, 1, halt_type);

	vote_data->current_result = halt_type;
	return 0;
}

/*******************************************************************
 * Indirect votable:
 *                                       +-----------------+ Core ctl
 *                                       |                 <----------
 *                                       |                 |
 *                                       | Indirect Votable|
 *                                    Min| (Min. Votable)  | Boost
 *                                    +--+                 <----------
 *                                    |  |                 |
 *                                    |  |                 |
 *                                    |  |                 | Pipeline
 *                                    |  |                 <----------
 *         +--------------------+     |  |                 |
 *         |                    |     |  +-----------------+
 *         |                    |     |
 *         |                    <-----+
 *         |                    |
 *         |                    |
 *         |                    | Thermal
 *         |   Halt Votable     <---------
 *         |   (Max. Votable)   |
 *         |                    |
 * <-------+                    | Hypervysor
 *         |                    <---------
 *         |                    |
 *         |                    |
 *         |                    | SBT
 *         |                    <---------
 *         |                    |
 *         |                    |
 *         +--------------------+
 ******************************************************************/
int walt_init_unhalt_voter(void)
{
	int cpu;

	/*
	 * votables:
	 * each CPU has one halt votable that can unpaus/pause/part_pause it.
	 */
	for_each_possible_cpu(cpu) {
		char str[UNHALT_VOTABLE_NAME_LEN] = "";

		scnprintf(str, sizeof(str), "unhalt_votable-%d", cpu);
		unhalt_vote_data[cpu].cpu = cpu;
		unhalt_vote_data[cpu].current_result = UNHALT;
		unhalt_votable[cpu] = create_votable(str, VOTE_MIN,
					NULL, unhalt_vote_unlocked_cb, &unhalt_vote_data[cpu]);
		if (IS_ERR(unhalt_votable[cpu])) {
			pr_crit("Unable to get votable for %d %ld\n", cpu,
						PTR_ERR(unhalt_votable[cpu]));
			return PTR_ERR(unhalt_votable[cpu]);
		}

		/* put a default vote for all clients */
		vote(unhalt_votable[cpu], UNHALT_CORECTL, 1, UNHALT);
		vote(unhalt_votable[cpu], UNHALT_BOOST_FT, 1, HALT);
		vote(unhalt_votable[cpu], UNHALT_BOOST_STORAGE, 1, HALT);
		vote(unhalt_votable[cpu], UNHALT_BOOST_BALANCE, 1, HALT);
		vote(unhalt_votable[cpu], UNHALT_PIPELINE, 1, HALT);
		vote(unhalt_votable[cpu], UNHALT_OBET, 1, HALT);
	}

	return 0;
}

static void android_rvh_get_nohz_timer_target(void *unused, int *cpu, bool *done)
{
	int i, default_cpu = -1;
	struct sched_domain *sd;
	cpumask_t restricted_cpus;
	cpumask_t active_unhalted;

	*done = true;

	cpumask_or(&restricted_cpus, cpu_halt_mask, cpu_partial_halt_mask);
	if (housekeeping_cpu(*cpu, HK_TYPE_TIMER) &&
				!cpumask_test_cpu(*cpu, &restricted_cpus)) {
		if (!available_idle_cpu(*cpu))
			return;
		default_cpu = *cpu;
	}

	/*
	 * If all active CPUs are restricted (partial/full halt), fall back to the
	 * first active CPU regardless of halt state.
	 */
	cpumask_andnot(&active_unhalted, cpu_active_mask, &restricted_cpus);
	if (cpumask_empty(&active_unhalted)) {
		*cpu = cpumask_first(cpu_active_mask);
		return;
	}

	rcu_read_lock();
	for_each_domain(*cpu, sd) {
		for_each_cpu_and(i, sched_domain_span(sd),
			housekeeping_cpumask(HK_TYPE_TIMER)) {
			if (*cpu == i)
				continue;

			if (!available_idle_cpu(i) &&
					!cpumask_test_cpu(i, &restricted_cpus)) {
				*cpu = i;
				goto unlock;
			}
		}
	}

	if (default_cpu == -1) {
		for_each_cpu_and(i, &active_unhalted,
				 housekeeping_cpumask(HK_TYPE_TIMER)) {
			if (*cpu == i)
				continue;

			if (!available_idle_cpu(i)) {
				*cpu = i;
				goto unlock;
			}
		}

		/* choose any active unhalted cpu */
		default_cpu = cpumask_any(&active_unhalted);
		if (unlikely(default_cpu >= nr_cpu_ids))
			goto unlock;
	}

	*cpu = default_cpu;
unlock:
	rcu_read_unlock();
}

/**
 * android_rvh_set_cpus_allowed_by_task: disallow cpus that are halted
 *
 * NOTES: may be called if migration is disabled for the task
 *        if per-cpu-kthread, must not deliberately return an invalid cpu
 *        if !per-cpu-kthread, may return an invalid cpu (reject dest_cpu)
 *        must not change cpu in in_exec 32bit task case
 */
static void android_rvh_set_cpus_allowed_by_task(void *unused,
						 const struct cpumask *cpu_valid_mask,
						 const struct cpumask *new_mask,
						 struct task_struct *p,
						 unsigned int *dest_cpu)
{
	if (unlikely(walt_disabled))
		return;

	/* allow kthreads to change affinity regardless of halt status of dest_cpu */
	if (p->flags & PF_KTHREAD)
		return;

	if (cpu_halted(*dest_cpu) && !p->migration_disabled) {
		cpumask_t allowed_cpus;

		if (unlikely(is_compat_thread(task_thread_info(p)) && p->in_execve))
			return;

		/* remove halted cpus from the valid mask, and store locally */
		cpumask_andnot(&allowed_cpus, cpu_valid_mask, cpu_halt_mask);
		cpumask_and(&allowed_cpus, &allowed_cpus, new_mask);

		/* do not modify dest_cpu if there are no cpus to choose from */
		if (!cpumask_empty(&allowed_cpus))
			*dest_cpu = cpumask_any_and_distribute(&allowed_cpus, new_mask);
	}
}

/**
 * android_rvh_rto_next-cpu: disallow halted cpus for irq workfunctions
 */
static void android_rvh_rto_next_cpu(void *unused, int rto_cpu, struct cpumask *rto_mask, int *cpu)
{
	cpumask_t allowed_cpus;

	if (unlikely(walt_disabled))
		return;

	if (cpu_halted(*cpu)) {
		/* remove halted cpus from the valid mask, and store locally */
		cpumask_andnot(&allowed_cpus, rto_mask, cpu_halt_mask);
		*cpu = cpumask_next(rto_cpu, &allowed_cpus);
	}
}

/**
 * android_rvh_is_cpu_allowed: disallow cpus that are halted
 *
 * NOTE: this function will not be called if migration is disabled for the task.
 */
static void android_rvh_is_cpu_allowed(void *unused, struct task_struct *p, int cpu, bool *allowed)
{
	if (unlikely(walt_disabled))
		return;

	if (cpumask_test_cpu(cpu, cpu_halt_mask)) {
		cpumask_t cpus_allowed;

		/* default reject for any halted cpu */
		*allowed = false;

		if (unlikely(is_compat_thread(task_thread_info(p)) && p->in_execve)) {
			/* 32bit task in execve. allow this cpu. */
			*allowed = true;
			return;
		}

		/*
		 * for cfs threads, active cpus in the affinity are allowed
		 * but halted cpus are not allowed
		 */
		cpumask_and(&cpus_allowed, cpu_active_mask, p->cpus_ptr);
		cpumask_andnot(&cpus_allowed, &cpus_allowed, cpu_halt_mask);

		if (!(p->flags & PF_KTHREAD)) {
			if (cpumask_empty(&cpus_allowed)) {
				/*
				 * All affined cpus are inactive or halted.
				 * Allow this cpu for user threads
				 */
				*allowed = true;
			}
			return;
		}

		/* for kthreads, dying cpus are not allowed */
		cpumask_andnot(&cpus_allowed, &cpus_allowed, cpu_dying_mask);
		if (cpumask_empty(&cpus_allowed)) {
			/*
			 * All affined cpus inactive or halted or dying.
			 * Allow this cpu for kthreads
			 */
			*allowed = true;
		}
	}
}

void walt_halt_init(void)
{
	struct sched_param param = { .sched_priority = MAX_RT_PRIO-1 };

	walt_drain_thread = kthread_run(try_drain_rqs, &drain_data, "halt_drain_rqs");
	if (IS_ERR(walt_drain_thread)) {
		pr_err("Error creating walt drain thread\n");
		return;
	}

	sched_setscheduler_nocheck(walt_drain_thread, SCHED_FIFO, &param);

	register_trace_android_rvh_get_nohz_timer_target(android_rvh_get_nohz_timer_target, NULL);
	register_trace_android_rvh_set_cpus_allowed_by_task(
						android_rvh_set_cpus_allowed_by_task, NULL);
	register_trace_android_rvh_rto_next_cpu(android_rvh_rto_next_cpu, NULL);
	register_trace_android_rvh_is_cpu_allowed(android_rvh_is_cpu_allowed, NULL);

	walt_init_halt_voter();
}
#endif /* CONFIG_HOTPLUG_CPU */
