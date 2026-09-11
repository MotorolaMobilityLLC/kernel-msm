// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/cpumask.h>
#include <linux/cpufreq.h>
#include <linux/cpu_phys_log_map.h>
#include <linux/mailbox_client.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/sched/walt.h>
#include <linux/io.h>

#include <linux/scmi_protocol.h>
#include <linux/qcom_scmi_vendor.h>
#include <linux/cpucp_fast.h>
#include <linux/debugfs.h>
#define FAST_ALGO_STR	(0x46415354) /*FAST*/

/* SCMI MESSAGE IDS */
enum fast_set_param_ids {
	PARAM_SET_CONFIG = 1,
	/* 2: reserved */
	PARAM_SET_TRH_THRESHOLD = 3,
	PARAM_SET_HBPM_THRESHOLD = 4,
	PARAM_SET_HBPM_HYSTERESIS = 5,
	PARAM_SET_HBPM_OFFSET = 6,
};

enum fast_get_param_ids {
	PARAM_GET_VERSION = 1,
	PARAM_GET_CONFIG = 2,
	PARAM_GET_POLICIES = 3,
	PARAM_GET_TRH_CURRENT_PROFILE = 4,
	PARAM_GET_TRH_THRESHOLD = 5,
	/* 6: reserved */
	PARAM_GET_HBPM_ENABLED = 7,
	PARAM_GET_HBPM_THRESHOLD = 8,
	PARAM_GET_HBPM_HYSTERESIS = 9,
	PARAM_GET_HBPM_OFFSET = 10,
	PARAM_GET_HBPM_VOTE_TRACE = 11,
	PARAM_GET_HBPM_CLKDOM_MASK = 12,
};

#define PARAM_TRH_START_STOP	1
#define PARAM_HBPM_START_STOP	2

/* HBPM vote trace response */
struct fast_hbpm_vote_trace {
	uint32_t num_clkdoms;
	uint64_t notify_addr[];
} __packed;

/* SCMI Handlers */
struct fast_config {
	uint32_t cpumask;
	uint32_t time_interval_ms;
} __packed;

/* Per-clkdom HBPM tunable SET/GET wire format (mirrors firmware's
 * fast_scmi_hbpm_set_cmd / fast_scmi_hbpm_get_cmd).
 */
struct fast_hbpm_set_cmd {
	u32 clkdom;
	u32 value;
} __packed;

struct fast_hbpm_get_cmd {
	u32 clkdom;
} __packed;

/* Response to PARAM_GET_HBPM_CLKDOM_MASK: bit N of enabled_mask set means
 * clkdom N has HBPM enabled on the firmware side.
 */
struct fast_hbpm_clkdom_mask {
	u8 max_clkdoms;
	u32 enabled_mask;
} __packed;

static struct scmi_protocol_handle *ph;
static const struct qcom_scmi_vendor_ops *scmi_ops;
static struct scmi_device *sdev;

/* DEBUGFS Handlers
 * Store the SCMI GET param ID directly as the debugfs data pointer so
 * get_hbpm_param() needs no translation table.  The SET param ID is
 * derived by the same offset from the GET base. clkdom addresses the
 * specific core group this instance controls (unused by hbpm_param_start,
 * which stays global). legacy selects the pre-per-clkdom bare-value wire
 * format (no clkdom field) for firmware that doesn't support the
 * PARAM_GET_HBPM_CLKDOM_MASK query -- firmware broadcasts a legacy SET to
 * every CG-enabled clkdom and answers a legacy GET from the first one.
 */
struct hbpm_param {
	u32 get_id;
	u32 set_id;
	u32 clkdom;
	bool legacy;
};

static struct hbpm_param hbpm_param_start = {
	PARAM_GET_HBPM_ENABLED, 0, 0, false
};

/* Flat global tunables used when firmware has no per-clkdom HBPM support. */
static struct hbpm_param hbpm_param_global[3];

/* FAST internals */
struct qcom_cpucp_fast {
	uint32_t version;
	uint32_t period_msec;
	cpumask_t fast_cpus;
	uint8_t active;
	uint8_t num_policies;
	uint8_t last_cpu;
	struct mbox_client cl;
	struct mbox_chan *ch;
	void __iomem **hbpm_reg;
	uint8_t num_hbpm_cg; /* HBPM vote-trace core groups (qcom_fast_setup_hbpm_channels) */
	uint8_t num_hbpm_dbgfs_cg; /* enabled clkdoms with debugfs tunables created */
	struct hbpm_param *hbpm_params; /* num_hbpm_dbgfs_cg * 3: threshold, hysteresis, offset */
	u32 hbpm_clkdom_mask; /* bit N set => clkdomN debugfs entries created */
};

#define FAST_VERSION_MIN 0x10000
#define FAST_VERSION_V2 0x20000
#define FAST_MAX_POLICIES 3
#define FAST_MBOX_CPUMASK 0xFF

static struct qcom_cpucp_fast fast_data;

static inline
struct qcom_cpucp_fast *to_qcom_cpucp_fast_info(struct mbox_client *cl)
{
	return container_of(cl, struct qcom_cpucp_fast, cl);
}

static void qcom_cpucp_fast_rx(struct mbox_client *cl, void *msg)
{
	struct qcom_cpucp_fast *data = &fast_data;
	uint64_t mbox_rx_data = *((uint64_t *)msg);
	int logical_cpu = -1;

	if (!cpumask_weight(&data->fast_cpus)) {
		dev_dbg(cl->dev, "No CPUS are enabled for FAST\n");
		return;
	}

	if (data->version == FAST_VERSION_V2) {
		u64 mpidr = mbox_rx_data & MPIDR_HWID_BITMASK; /* mpidr masked with MPIDR.Aff* */
		u8 cpu_id = mpidr & FAST_MBOX_CPUMASK;

		if (cpu_id == FAST_MBOX_CPUMASK) {
			logical_cpu = FAST_MBOX_CPUMASK;
		} else {
			int phys_cpu = get_cpu_logical_index(mpidr);

			if (phys_cpu < 0) {
				dev_err(cl->dev, "Invalid MPIDR=0x%llx\n", mpidr);
				return;
			}
			logical_cpu = cpu_phys_to_logical(phys_cpu);
		}

	} else if (data->version == FAST_VERSION_MIN) {
		int cpu = mbox_rx_data & FAST_MBOX_CPUMASK;

		logical_cpu = (cpu != FAST_MBOX_CPUMASK) ? cpu_phys_to_logical(cpu) : cpu;
	}

	if (logical_cpu < 0) {
		dev_err(cl->dev, "Invalid cpu=%d rx_data=0x%llx\n", logical_cpu, mbox_rx_data);
		return;
	}

	if (cpumask_test_cpu(logical_cpu, &data->fast_cpus) ||
		((logical_cpu == FAST_MBOX_CPUMASK) && (data->last_cpu < nr_cpu_ids))) {
		data->last_cpu = logical_cpu;
		sched_walt_oscillate(logical_cpu);
	}
}

static int set_hbpm_start(void *data, u64 val)
{
	int ret = -EAGAIN;

	if (val) {
		ret = scmi_ops->start_activity(ph, &val, FAST_ALGO_STR,
				PARAM_HBPM_START_STOP, sizeof(uint64_t));
		if (ret < 0)
			pr_err("Failed to start the FAST HBPM ret=%d\n", ret);
	} else {
		ret = scmi_ops->stop_activity(ph, &val, FAST_ALGO_STR,
				PARAM_HBPM_START_STOP, sizeof(uint64_t));
		if (ret < 0)
			pr_err("Failed to stop the FAST HBPM ret=%d\n", ret);
	}

	return ret;
}

static int set_hbpm_param(void *data, u64 val)
{
	struct hbpm_param *p = data;
	struct fast_hbpm_set_cmd cmd = {
		.clkdom = p->clkdom,
		.value = (u32)val,
	};
	uint32_t legacy_val = (u32)val;
	int ret;

	if (p->legacy)
		ret = scmi_ops->set_param(ph, &legacy_val, FAST_ALGO_STR, p->set_id,
					   sizeof(legacy_val));
	else
		ret = scmi_ops->set_param(ph, &cmd, FAST_ALGO_STR, p->set_id, sizeof(cmd));
	if (ret < 0)
		pr_err("FAST: failed to set HBPM param %u clkdom %u, ret=%d\n",
			p->set_id, p->clkdom, ret);
	return ret;
}

static int get_hbpm_param(void *data, u64 *val)
{
	struct hbpm_param *p = data;
	struct fast_hbpm_get_cmd req = {
		.clkdom = p->clkdom,
	};
	uint32_t result;
	int ret;

	/* get_param() reuses the same buffer for the tx request (clkdom) and
	 * the rx response (value), so it must be sized for the larger of
	 * the two.
	 */
	BUILD_BUG_ON(sizeof(req) < sizeof(result));

	if (p->legacy)
		ret = scmi_ops->get_param(ph, &req, FAST_ALGO_STR, p->get_id, 0, sizeof(result));
	else
		ret = scmi_ops->get_param(ph, &req, FAST_ALGO_STR, p->get_id,
					   sizeof(req), sizeof(result));
	if (ret < 0) {
		pr_err("FAST: failed to get HBPM param %u clkdom %u, ret=%d\n",
			p->get_id, p->clkdom, ret);
		return ret;
	}

	memcpy(&result, &req, sizeof(result));
	*val = result;
	return ret;
}

DEFINE_DEBUGFS_ATTRIBUTE(fast_hbpm_start_ops, get_hbpm_param, set_hbpm_start, "%llu\n");
DEFINE_DEBUGFS_ATTRIBUTE(fast_hbpm_ops, get_hbpm_param, set_hbpm_param, "%llu\n");

static int qcom_fast_query_hbpm_clkdoms(struct device *dev, u32 *enabled_mask)
{
	struct fast_hbpm_clkdom_mask resp;
	cpumask_t seen;
	int cpu, num_domains = 0;
	int ret;

	cpumask_clear(&seen);
	for_each_possible_cpu(cpu) {
		struct cpufreq_policy *p = cpufreq_cpu_get(cpu);

		if (!p)
			continue;
		if (!cpumask_test_cpu(cpu, &seen)) {
			cpumask_or(&seen, &seen, p->related_cpus);
			num_domains++;
		}
		cpufreq_cpu_put(p);
	}

	if (!num_domains) {
		dev_err(dev, "FAST: no cpufreq domains found for HBPM\n");
		return 0;
	}

	ret = scmi_ops->get_param(ph, &resp, FAST_ALGO_STR, PARAM_GET_HBPM_CLKDOM_MASK,
			0, sizeof(resp));
	if (ret < 0) {
		dev_err(dev, "FAST: failed to get HBPM clkdom mask, ret=%d\n", ret);
		return 0;
	}

	/* Clamp to what this kernel can actually see cpufreq domains for. */
	if (!resp.max_clkdoms) {
		*enabled_mask = 0;
		return 0;
	}

	*enabled_mask = resp.enabled_mask &
			GENMASK(min_t(u8, resp.max_clkdoms, num_domains) - 1, 0);

	return hweight32(*enabled_mask);
}

static int qcom_fast_create_debug_entries(struct device *dev)
{
	static const struct {
		const char *name;
		u32 get_id;
		u32 set_id;
	} cg_entries[] = {
		{ "hbpm_threshold",  PARAM_GET_HBPM_THRESHOLD,  PARAM_SET_HBPM_THRESHOLD  },
		{ "hbpm_hysteresis", PARAM_GET_HBPM_HYSTERESIS, PARAM_SET_HBPM_HYSTERESIS },
		{ "hbpm_offset",     PARAM_GET_HBPM_OFFSET,     PARAM_SET_HBPM_OFFSET    },
	};
	struct qcom_cpucp_fast *data = &fast_data;
	struct dentry *dir, *cg_dir, *f;
	unsigned long clkdom_mask = data->hbpm_clkdom_mask;
	char cg_name[16];
	int cg, i, idx = 0;

	dir = debugfs_create_dir("cpucp_fast", 0);
	if (IS_ERR(dir)) {
		dev_err(dev, "Debugfs cpucp dir creation failed\n");
		return -ENOENT;
	}

	f = debugfs_create_file("hbpm_start", 0644, dir, &hbpm_param_start,
				&fast_hbpm_start_ops);
	if (IS_ERR(f)) {
		dev_err(dev, "Failed to create debugfs entry: hbpm_start\n");
		debugfs_remove_recursive(dir);
		return -ENOENT;
	}

	if (!data->num_hbpm_dbgfs_cg) {
		/*
		 * Firmware doesn't support PARAM_GET_HBPM_CLKDOM_MASK (or
		 * reported no enabled clkdoms). Fall back to flat global
		 * tunables using the legacy bare-value wire format, which
		 * firmware broadcasts to every CG-enabled clkdom internally.
		 */
		for (i = 0; i < ARRAY_SIZE(cg_entries); i++) {
			struct hbpm_param *p = &hbpm_param_global[i];

			p->get_id = cg_entries[i].get_id;
			p->set_id = cg_entries[i].set_id;
			p->legacy = true;

			f = debugfs_create_file(cg_entries[i].name, 0644, dir, p,
						&fast_hbpm_ops);
			if (IS_ERR(f)) {
				dev_err(dev, "Failed to create debugfs entry: %s\n",
					cg_entries[i].name);
				debugfs_remove_recursive(dir);
				return -ENOENT;
			}
		}
		return 0;
	}

	data->hbpm_params = devm_kcalloc(dev, data->num_hbpm_dbgfs_cg * ARRAY_SIZE(cg_entries),
					sizeof(*data->hbpm_params), GFP_KERNEL);
	if (!data->hbpm_params) {
		debugfs_remove_recursive(dir);
		return -ENOMEM;
	}

	for_each_set_bit(cg, &clkdom_mask, BITS_PER_TYPE(u32)) {
		snprintf(cg_name, sizeof(cg_name), "clkdom%d", cg);
		cg_dir = debugfs_create_dir(cg_name, dir);
		if (IS_ERR(cg_dir)) {
			dev_err(dev, "Failed to create debugfs dir: %s\n", cg_name);
			debugfs_remove_recursive(dir);
			return -ENOENT;
		}

		for (i = 0; i < ARRAY_SIZE(cg_entries); i++) {
			struct hbpm_param *p =
				&data->hbpm_params[idx * ARRAY_SIZE(cg_entries) + i];

			p->get_id = cg_entries[i].get_id;
			p->set_id = cg_entries[i].set_id;
			p->clkdom = cg;

			f = debugfs_create_file(cg_entries[i].name, 0644, cg_dir, p,
						&fast_hbpm_ops);
			if (IS_ERR(f)) {
				dev_err(dev, "Failed to create debugfs entry: %s/%s\n",
					cg_name, cg_entries[i].name);
				debugfs_remove_recursive(dir);
				return -ENOENT;
			}
		}
		idx++;
	}

	return 0;
}

static int qcom_fast_setup_hbpm_channels(struct platform_device *pdev)
{
	struct qcom_cpucp_fast *data = &fast_data;
	struct device *dev = &pdev->dev;
	struct fast_hbpm_vote_trace *trace;
	cpumask_t seen;
	size_t trace_size;
	int ret, i, cpu, num_domains = 0;
	uint8_t num_cg;

	cpumask_clear(&seen);
	for_each_possible_cpu(cpu) {
		struct cpufreq_policy *p = cpufreq_cpu_get(cpu);

		if (!p)
			continue;
		if (!cpumask_test_cpu(cpu, &seen)) {
			cpumask_or(&seen, &seen, p->related_cpus);
			num_domains++;
		}
		cpufreq_cpu_put(p);
	}

	if (!num_domains) {
		dev_err(dev, "FAST: no cpufreq domains found\n");
		return -ENODEV;
	}

	trace_size = sizeof(*trace) + num_domains * sizeof(u64);
	trace = devm_kzalloc(dev, trace_size, GFP_KERNEL);
	if (!trace)
		return -ENOMEM;

	ret = scmi_ops->get_param(ph, trace, FAST_ALGO_STR, PARAM_GET_HBPM_VOTE_TRACE,
			     0, trace_size);
	if (ret) {
		dev_err(dev, "FAST: failed to get HBPM vote trace, ret=%d\n", ret);
		return ret;
	}

	num_cg = min_t(uint8_t, trace->num_clkdoms, num_domains);

	data->hbpm_reg = devm_kcalloc(dev, num_cg,
				      sizeof(*data->hbpm_reg), GFP_KERNEL);
	if (!data->hbpm_reg)
		return -ENOMEM;

	data->num_hbpm_cg = num_cg;

	for (i = 0; i < data->num_hbpm_cg; i++) {
		data->hbpm_reg[i] = devm_ioremap(dev, trace->notify_addr[i],
					  sizeof(u64));
		if (!data->hbpm_reg[i]) {
			dev_err(dev, "FAST: failed to ioremap HBPM reg cg%d\n", i);
			continue;
		}
		dev_dbg(dev, "FAST: HBPM cg%d mapped addr=0x%llx\n",
			i, trace->notify_addr[i]);
	}

	dev_info(dev, "FAST: HBPM vote trace mapped for %d core groups\n",
		 data->num_hbpm_cg);
	return 0;
}

static int qcom_fast_scmi_discovery(struct platform_device *pdev)
{
	int ret = 0;
	struct qcom_cpucp_fast *data = &fast_data;

	sdev = get_qcom_scmi_device();
	if (IS_ERR(sdev)) {
		ret = PTR_ERR(sdev);
		if (ret != -EPROBE_DEFER)
			dev_info(&pdev->dev, "Error getting scmi_dev ret=%d\n", ret);
		return ret;
	}

	scmi_ops = sdev->handle->devm_protocol_get(sdev, QCOM_SCMI_VENDOR_PROTOCOL, &ph);
	if (IS_ERR(scmi_ops)) {
		ret = PTR_ERR(scmi_ops);
		scmi_ops = NULL;
		dev_info(&pdev->dev, "Error getting vendor protocol ops: %d\n", ret);
		return ret;
	}

	ret = scmi_ops->get_param(ph, &data->version, FAST_ALGO_STR, PARAM_GET_VERSION,
			0, sizeof(uint32_t));
	if (ret)
		return ret;

	if (data->version < FAST_VERSION_MIN)
		return -EOPNOTSUPP;

	ret = scmi_ops->get_param(ph, &data->num_policies, FAST_ALGO_STR,
				PARAM_GET_POLICIES,	0, sizeof(uint32_t));
	if (ret || (data->num_policies > FAST_MAX_POLICIES)) {
		pr_err("FAST: Invalid policy information\n");
		return ret ? ret : -EINVAL;
	}

	pr_info("FAST version=%d no.of policies:%d\n", data->version, data->num_policies);

	return 0;
}

/**
 * cpucp_fast_get_hbpm_mitigation() - Read the current HBPM mitigation
 *                                    throttle value for a clock domain.
 * @clkdom: Clock domain (core group) index, 0-based.
 *
 * Reads the throttle value written by the firmware into the per-clkdom
 * mailbox command register that was ioremap'd during probe.
 *
 * Return: throttle value on success, -ENODEV if the driver is not probed
 *         or the clock domain index is out of range. Returns 0 on any
 *         error so callers can use the value directly without error checks.
 */
int cpucp_fast_get_hbpm_mitigation(int clkdom)
{
	struct qcom_cpucp_fast *data = &fast_data;

	if (!data->num_hbpm_cg)
		return 0;

	if (clkdom < 0 || clkdom >= data->num_hbpm_cg)
		return 0;

	if (!data->hbpm_reg[clkdom])
		return 0;

	return (int)readq(data->hbpm_reg[clkdom]);
}
EXPORT_SYMBOL_GPL(cpucp_fast_get_hbpm_mitigation);

static int qcom_cpucp_fast_probe(struct platform_device *pdev)
{
	struct qcom_cpucp_fast *data = &fast_data;
	struct device *dev = &pdev->dev;
	struct cpufreq_policy *policy = NULL;
	int ret, cpu;

	data->cl.dev = dev;
	data->cl.rx_callback = qcom_cpucp_fast_rx;

	data->ch = mbox_request_channel(&data->cl, 0);
	if (IS_ERR(data->ch)) {
		ret = PTR_ERR(data->ch);
		if (ret != -EPROBE_DEFER)
			dev_err(dev, "Error getting mailbox %d\n", ret);
		goto err_ch;
	}

	ret = of_property_read_u32(dev->of_node, "qcom,policy-cpus", &cpu);
	if (ret) {
		dev_err(dev, "Error getting policy%d CPU: %d\n", cpu, ret);
		goto err;
	}

	cpu = cpu_phys_to_logical(cpu);
	if (cpu >= nr_cpu_ids || !cpu_present(cpu)) {
		dev_err(dev, "Invalid CPU%d\n", cpu);
		goto err;
	}

	policy = cpufreq_cpu_get(cpu);
	if (!policy) {
		dev_err(dev, "No policy for CPU:%d. Defer.\n", cpu);
		ret = -EPROBE_DEFER;
		goto err;
	}

	if (cpumask_weight(policy->related_cpus) <= 1) {
		cpufreq_cpu_put(policy);
		goto err;
	}

	cpumask_copy(&data->fast_cpus, policy->related_cpus);
	cpufreq_cpu_put(policy);

	/* SCMI support */
	ret = qcom_fast_scmi_discovery(pdev);
	if (!ret) {
		data->num_hbpm_dbgfs_cg = qcom_fast_query_hbpm_clkdoms(dev, &data->hbpm_clkdom_mask);

		ret = qcom_fast_create_debug_entries(dev);
		if (ret)
			dev_err(dev, "Not able to create debugfs entries(%d)\n", ret);

		/* Start FAST with default parameters */
		data->active = 1;
		scmi_ops->start_activity(ph, &data->active, FAST_ALGO_STR,
				PARAM_TRH_START_STOP, sizeof(uint64_t));

		/* Enable HBPM support */
		if (data->version >= FAST_VERSION_MIN &&
		    !qcom_fast_setup_hbpm_channels(pdev))
			walt_register_hbpm_mitigation_cb(cpucp_fast_get_hbpm_mitigation);

	}

	dev_info(dev, "Probe successful, FAST cpus=0x%lx\n", cpumask_bits(&data->fast_cpus)[0]);

	return 0;
err:
	mbox_free_channel(data->ch);
err_ch:
	return ret;
}

static void qcom_cpucp_fast_remove(struct platform_device *pdev)
{
	struct qcom_cpucp_fast *data = &fast_data;
	mbox_free_channel(data->ch);
};

static const struct of_device_id qcom_cpucp_fast_match[] = {
	{ .compatible = "qcom,cpucp_fast" },
	{}
};
MODULE_DEVICE_TABLE(of, qcom_cpucp_fast_match);

static struct platform_driver qcom_cpucp_fast_driver = {
	.probe = qcom_cpucp_fast_probe,
	.remove = qcom_cpucp_fast_remove,
	.driver = {
		.name = "qcom-cpucp-fast",
		.of_match_table = qcom_cpucp_fast_match,
	},
};
module_platform_driver(qcom_cpucp_fast_driver);

#if IS_ENABLED(CONFIG_QTI_SCMI_VENDOR_PROTOCOL)
MODULE_SOFTDEP("pre: qcom_scmi_client");
#endif
MODULE_DESCRIPTION("QCOM CPUCP FAST Driver");
MODULE_LICENSE("GPL");
