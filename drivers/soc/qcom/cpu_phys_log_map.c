// SPDX-License-Identifier: GPL-2.0-only

/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/cpu_phys_log_map.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/sort.h>

static int cpu_phys_log_map_client_inited = -EPROBE_DEFER;
static int physical_cpus[NR_CPUS];
static int logical_cpus[NR_CPUS];

u64 cpu_logical_mpidr_map[NR_CPUS] = { [0 ... NR_CPUS-1] = INVALID_HWID };

/*
 * Retrieve logical cpu index corresponding to a given MPIDR.Aff*
 *  - mpidr: MPIDR.Aff* bits to be used for the look-up
 *
 * Returns the cpu logical index or -EINVAL on look-up error
 */
int get_cpu_logical_index(u64 mpidr)
{
	int cpu;

	if (unlikely(cpu_phys_log_map_client_inited < 0))
		return -EINVAL;

	for (cpu = 0; cpu < nr_cpu_ids; cpu++) {
		if (cpu_logical_mpidr_map[cpu] == mpidr)
			return cpu;
	}

	return -EINVAL;
}
EXPORT_SYMBOL_GPL(get_cpu_logical_index);

/*
 * calling site needs to handle error condition
 * return >=0 for valid cpu, -1 for error
 */
int cpu_logical_to_phys(int cpu)
{
	if (cpu < 0 || cpu >= NR_CPUS)
		return -EINVAL;

	if (likely(cpu_phys_log_map_client_inited > 0 && physical_cpus[cpu] >= 0))
		return physical_cpus[cpu];

	pr_warn("cpu_phys_log_map invalid inited=%d map=%d\n", cpu_phys_log_map_client_inited,
			physical_cpus[cpu]);
	return -EINVAL;
}
EXPORT_SYMBOL_GPL(cpu_logical_to_phys);

/*
 * calling site needs to handle error condition
 * return >=0 for valid cpu, -1 for error
 */
int cpu_phys_to_logical(int cpu)
{
	if (cpu < 0 || cpu >= NR_CPUS)
		return -EINVAL;

	if (likely(cpu_phys_log_map_client_inited > 0 && logical_cpus[cpu] >= 0))
		return logical_cpus[cpu];

	pr_warn("cpu_phys_log_map invalid inited=%d map=%d\n", cpu_phys_log_map_client_inited,
			logical_cpus[cpu]);
	return -EINVAL;
}
EXPORT_SYMBOL_GPL(cpu_phys_to_logical);

static int u64_cmp(const void *a, const void *b)
{
	u64 va = *(const u64 *)a;
	u64 vb = *(const u64 *)b;

	return (va > vb) - (va < vb);
}

/*
 * collect_dt_mpidrs() - Read ALL CPU MPIDRs from DT /cpus node
 * Returns number of entries written, or negative on error.
 */
static int collect_dt_mpidrs(u64 *out_mpidrs)
{
	struct device_node *cpus_node, *cpu_node;
	int n = 0;

	cpus_node = of_find_node_by_path("/cpus");
	if (!cpus_node) {
		pr_err("cpu_phys_log_map: /cpus node not found in DT\n");
		return -ENODEV;
	}

	for_each_child_of_node(cpus_node, cpu_node) {
		u32 reg[2] = {0, 0};
		u64 mpidr;

		if (!of_node_is_type(cpu_node, "cpu"))
			continue;

		if (n >= NR_CPUS) {
			pr_warn("cpu_phys_log_map: more CPUs in DT than NR_CPUS=%d\n",
				NR_CPUS);
			of_node_put(cpu_node);
			break;
		}

		/*
		 * ARM64 CPU nodes: #address-cells=<2>, reg=<Aff3_Aff2 Aff1_Aff0>
		 * MPIDR = ((u64)reg[0] << 32) | reg[1], masked to Aff bits.
		 */
		if (of_property_read_u32_array(cpu_node, "reg", reg, 2)) {
			pr_warn("cpu_phys_log_map: CPU node %pOF missing reg\n",
				cpu_node);
			continue;
		}

		mpidr = (((u64)reg[0] << 32) | reg[1]) & MPIDR_HWID_BITMASK;
		out_mpidrs[n++] = mpidr;

		pr_debug("cpu_phys_log_map: DT CPU %d: MPIDR=0x%llx\n",
			 n - 1, mpidr);
	}

	of_node_put(cpus_node);
	return n;
}

/*
 * build_phys_log_map() - Build physical<->logical CPU maps
 *
 *   1. Collect all MPIDRs from DT (full set, including fused-out CPUs).
 *   2. Sort them ascending → defines physical CPU numbering.
 *      Physical CPU N = CPU whose MPIDR is the N-th smallest.
 *   3. For each present logical CPU, binary-search its MPIDR in the
 *      sorted full list → that position is its physical CPU number.
 *   4. Fused-out physical CPUs have no logical mapping (logical_cpus=-1).
 *
 */
static int build_phys_log_map(void)
{
	u64 all_dt_mpidrs[NR_CPUS];
	int n_dt, cpu, phys_cpu;

	for (cpu = 0; cpu < NR_CPUS; cpu++) {
		physical_cpus[cpu] = -1;
		logical_cpus[cpu]  = -1;
	}

	n_dt = collect_dt_mpidrs(all_dt_mpidrs);
	if (n_dt <= 0)
		return n_dt ? n_dt : -ENODEV;

	sort(all_dt_mpidrs, n_dt, sizeof(u64), u64_cmp, NULL);

	/*
	 * For each present logical CPU, find its MPIDR's rank in
	 * the sorted full DT list. That rank is the physical CPU number.
	 */
	for_each_possible_cpu(cpu) {
		u64 mpidr = cpu_logical_mpidr_map[cpu];
		int lo, hi, mid;

		if (mpidr == INVALID_HWID) {
			pr_warn("cpu_phys_log_map: logical CPU%d has no MPIDR\n",
				cpu);
			continue;
		}

		/* To check the index and physical cpu corresponding to that mpidr */
		phys_cpu = -1;
		lo = 0;
		hi = n_dt - 1;
		while (lo <= hi) {
			mid = (lo + hi) / 2;
			if (all_dt_mpidrs[mid] == mpidr) {
				phys_cpu = mid;
				break;
			} else if (all_dt_mpidrs[mid] < mpidr) {
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}

		if (phys_cpu < 0) {
			pr_err("cpu_phys_log_map: logical CPU%d MPIDR=0x%llx not found in DT — DT/hardware mismatch!\n",
				 cpu, mpidr);
			continue;
		}

		physical_cpus[cpu]     = phys_cpu;
		logical_cpus[phys_cpu] = cpu;

		pr_debug("cpu_phys_log_map: logical %d <-> physical %d (MPIDR=0x%llx)\n",
			 cpu, phys_cpu, mpidr);
	}

	return 0;
}

static void get_cpu_mpidr(void *info)
{
	cpu_logical_mpidr_map[smp_processor_id()] = (read_cpuid_mpidr() & MPIDR_HWID_BITMASK);
}

static int qcom_cpu_logical_map(void)
{
	int ret;

	on_each_cpu(get_cpu_mpidr, NULL, 1);

	ret = build_phys_log_map();
	if (ret) {
		cpu_phys_log_map_client_inited = ret;
		pr_err("cpu_phys_log_map: init failed (%d)\n", ret);
		return ret;
	}

	cpu_phys_log_map_client_inited = 1;
	pr_info("cpu_phys_log_map: initialized (%d logical CPUs)\n",
		nr_cpu_ids);

	return 0;
}

module_init(qcom_cpu_logical_map);
MODULE_DESCRIPTION("Qualcomm Technologies, Inc. CPU Logical Map Module");
MODULE_LICENSE("GPL");
