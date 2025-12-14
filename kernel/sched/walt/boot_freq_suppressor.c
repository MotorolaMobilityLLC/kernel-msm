
// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2025, Qualcomm Innovation Center, Inc. All rights reserved.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/cpufreq.h>
#include <linux/pm_qos.h>
#include <linux/cpumask.h>
#include <trace/hooks/sched.h>

#define NO_TIMEOUT -1U

static int boot_freq = 1700000;
static int qos_timeout_ms = NO_TIMEOUT;
module_param(boot_freq, int, 0400);
module_param(qos_timeout_ms, int, 0400);

struct qos_freq_req {
	struct freq_qos_request qos_min_req;
	struct freq_qos_request qos_max_req;
};

static DEFINE_PER_CPU(struct qos_freq_req *, qos_freq_req) = NULL;
static DEFINE_RAW_SPINLOCK(qos_freq_lock);
static struct delayed_work qos_remove_work;

static int qcom_cpufreq_policy_notifier_callback(struct notifier_block *nb,
						 unsigned long val,
						 void *data);

static struct notifier_block qcom_cpufreq_policy_notifier = {
	.notifier_call = qcom_cpufreq_policy_notifier_callback,
};

static void boot_freq_suppressor_qos_remove(void)
{
	int cpu;

	cpufreq_unregister_notifier(&qcom_cpufreq_policy_notifier,
		CPUFREQ_POLICY_NOTIFIER);

	for_each_possible_cpu(cpu) {
		struct cpufreq_policy *policy = NULL;
		struct qos_freq_req *req = NULL;
		int related_cpu;

		raw_spin_lock(&qos_freq_lock);
		req = per_cpu(qos_freq_req, cpu);
		if (NULL == req) {
			raw_spin_unlock(&qos_freq_lock);
			continue;
		}

		policy = cpufreq_cpu_get(cpu);
		if (!policy) {
			pr_err("%s: cpufreq policy not found for cpu%d\n", __func__, cpu);
			raw_spin_unlock(&qos_freq_lock);
			break;
		}

		for_each_cpu(related_cpu, policy->related_cpus) {
			per_cpu(qos_freq_req, related_cpu) = NULL;
		}
		raw_spin_unlock(&qos_freq_lock);

		freq_qos_remove_request(&req->qos_max_req);
		freq_qos_remove_request(&req->qos_min_req);
		kfree(req);
		cpufreq_cpu_put(policy);
	}

	pr_info("%s: Removed boot_freq_suppressor min qos.\n", __func__);
	return;
}

static void boot_freq_suppressor_qos_remove_work(struct work_struct *work)
{
	boot_freq_suppressor_qos_remove();
}

static int boot_freq_suppressor(void)
{
	int ret = 0, cpu;

	for_each_possible_cpu(cpu) {
		struct cpufreq_policy *policy = NULL;
		struct qos_freq_req *req = NULL;
		int related_cpu;

		raw_spin_lock(&qos_freq_lock);
		req = per_cpu(qos_freq_req, cpu);
		if (req) {
			raw_spin_unlock(&qos_freq_lock);
			continue;
		}

		policy = cpufreq_cpu_get(cpu);
		if (!policy) {
			raw_spin_unlock(&qos_freq_lock);
			pr_err("%s: cpufreq policy not found for cpu%d\n", __func__, cpu);
			return 0;
		}

		req = kzalloc(sizeof(struct qos_freq_req), GFP_ATOMIC);
		BUG_ON(!req);

		for_each_cpu(related_cpu, policy->related_cpus) {
			per_cpu(qos_freq_req, related_cpu) = req;
		}
		raw_spin_unlock(&qos_freq_lock);

		ret = freq_qos_add_request(&policy->constraints, &req->qos_max_req,
					   FREQ_QOS_MAX, boot_freq);
		if (ret < 0) {
			cpufreq_cpu_put(policy);
			goto out;
		}

		ret = freq_qos_add_request(&policy->constraints, &req->qos_min_req,
					   FREQ_QOS_MIN, boot_freq);
		cpufreq_cpu_put(policy);
		if (ret < 0)
			goto out;
	}

	pr_info("%s: boot freq suppressor working\r\n", __func__);

	return 0;
out:
	cancel_delayed_work_sync(&qos_remove_work);
	boot_freq_suppressor_qos_remove();
	if (ret < 0) {
		pr_err("%s: Failed to add freq constraint (%d) on cpu=%d\n",
						__func__, ret, cpu);
	}
	return ret;
}

static int
qcom_cpufreq_policy_notifier_callback(struct notifier_block *nb,
				      unsigned long val,
				      void *data)
{
	struct cpufreq_policy *policy = data;
	struct qos_freq_req *req;
	int ret, cpu;

	if (val != CPUFREQ_CREATE_POLICY)
		return 0;

	cpu = cpumask_first(policy->related_cpus);
	if (cpu >= nr_cpu_ids)
		return 0;

	raw_spin_lock(&qos_freq_lock);
	req = per_cpu(qos_freq_req, cpu);
	if (req) {
		raw_spin_unlock(&qos_freq_lock);
		return 0;
	}

	req = kzalloc(sizeof(struct qos_freq_req), GFP_ATOMIC);
	BUG_ON(!req);

	for_each_cpu(cpu, policy->related_cpus) {
		per_cpu(qos_freq_req, cpu) = req;
	}
	raw_spin_unlock(&qos_freq_lock);

	ret = freq_qos_add_request(&policy->constraints, &req->qos_max_req,
					FREQ_QOS_MAX, boot_freq);
	if (ret < 0) {
		goto out;
	}

	ret = freq_qos_add_request(&policy->constraints, &req->qos_min_req,
					FREQ_QOS_MIN, boot_freq);
	if (ret < 0)
		goto out;

	return 0;
out:
	cancel_delayed_work_sync(&qos_remove_work);
	boot_freq_suppressor_qos_remove();
	if (ret < 0) {
		pr_err("%s: Failed to add freq constraint (%d)\n",
						__func__, ret);
	}
	return ret;
}

static int __init boot_freq_suppressor_init(void)
{
	int ret;

	if (NO_TIMEOUT == qos_timeout_ms)
		return 0;

	INIT_DELAYED_WORK(&qos_remove_work, boot_freq_suppressor_qos_remove_work);
	schedule_delayed_work(&qos_remove_work, msecs_to_jiffies(qos_timeout_ms));

	ret = cpufreq_register_notifier(&qcom_cpufreq_policy_notifier,
						CPUFREQ_POLICY_NOTIFIER);
	if (ret) {
		pr_err("%s: cpufreq register notifier failed\r\n", __func__);
		return ret;
	}

	boot_freq_suppressor();

	pr_info("%s: Added qos with freq=%d qos_timeout_ms=%d.\n",
		__func__, boot_freq, qos_timeout_ms);

	return 0;
}

module_init(boot_freq_suppressor_init);

MODULE_DESCRIPTION("QTI WALT Boot Frequency Suppressor Module");
MODULE_LICENSE("GPL v2");
