/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#if !defined(_TRACE_CACHE_ALLOC_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_CACHE_ALLOC_H

#undef TRACE_SYSTEM
#define TRACE_SYSTEM cache_alloc

#include <linux/tracepoint.h>

TRACE_EVENT(cache_alloc_cpu_update,

	TP_PROTO(int cluster_num, s32 freq_prev, s32 freq_curr),

	TP_ARGS(cluster_num, freq_prev, freq_curr),

	TP_STRUCT__entry(
		__field(int, cluster_num)
		__field(s32, freq_prev)
		__field(s32, freq_curr)
	),

	TP_fast_assign(
		__entry->cluster_num = cluster_num;
		__entry->freq_prev = freq_prev;
		__entry->freq_curr = freq_curr;
	),

	TP_printk("cluster%d; cpu_freq(prev, curr)=%d, %d",
		__entry->cluster_num,
		__entry->freq_prev,
		__entry->freq_curr)
);

TRACE_EVENT(cache_alloc_gpu_update,

	TP_PROTO(unsigned long gpu_freq_prev, unsigned long gpu_freq_curr),

	TP_ARGS(gpu_freq_prev, gpu_freq_curr),

	TP_STRUCT__entry(
		__field(unsigned long, gpu_freq_prev)
		__field(unsigned long, gpu_freq_curr)
	),

	TP_fast_assign(
		__entry->gpu_freq_prev = gpu_freq_prev;
		__entry->gpu_freq_curr = gpu_freq_curr;
	),

	TP_printk("gpu_freq(prev, curr)=%lu, %lu",
		__entry->gpu_freq_prev,
		__entry->gpu_freq_curr)
);

TRACE_EVENT(cache_alloc_config_update,

	TP_PROTO(int idx, int config),

	TP_ARGS(idx, config),

	TP_STRUCT__entry(
		__field(int, idx)
		__field(int, config)
	),

	TP_fast_assign(
		__entry->idx = idx;
		__entry->config = config;
	),

	TP_printk("set config, client=%d, config=%d",
		__entry->idx,
		__entry->config)
);

TRACE_EVENT(cache_alloc_config_check,

	TP_PROTO(int governor, int *client_inputs, unsigned int count),

	TP_ARGS(governor, client_inputs, count),

	TP_STRUCT__entry(
		__field(int, governor)
		__dynamic_array(int, clients, count)
	),

	TP_fast_assign(
		__entry->governor = governor;
		memcpy(__get_dynamic_array(clients), client_inputs, sizeof(int) * count);
	),

	TP_printk("check config, gov=%d, clients=%s",
		__entry->governor,
		__print_array(__get_dynamic_array(clients),
			__get_dynamic_array_len(clients) / sizeof(int), sizeof(int))
	)
);

TRACE_EVENT(cache_alloc_timestamp,

	TP_PROTO(u64 timestamp, int idx),

	TP_ARGS(timestamp, idx),

	TP_STRUCT__entry(
		__field(u64, timestamp)
		__field(int, idx)
	),

	TP_fast_assign(
		__entry->timestamp = timestamp;
		__entry->idx = idx;
	),

	TP_printk("timestamp=%llu idx=%d",
		__entry->timestamp,
		__entry->idx)
);

TRACE_EVENT(cache_alloc_byte_cnt,

	TP_PROTO(u64 byte_cnt, int idx),

	TP_ARGS(byte_cnt, idx),

	TP_STRUCT__entry(
		__field(u64, byte_cnt)
		__field(int, idx)
	),

	TP_fast_assign(
		__entry->byte_cnt = byte_cnt;
		__entry->idx = idx;
	),

	TP_printk("byte_cnt=%llu idx=%d",
		__entry->byte_cnt,
		__entry->idx)
);

TRACE_EVENT(cache_alloc_bw_ratio,

	TP_PROTO(u64 m_bw, u64 l_bw, u64 cpu_bw, u64 gpu_bw, u64 bw_ratio),

	TP_ARGS(m_bw, l_bw, cpu_bw, gpu_bw, bw_ratio),

	TP_STRUCT__entry(
		__field(u64, m_bw)
		__field(u64, l_bw)
		__field(u64, cpu_bw)
		__field(u64, gpu_bw)
		__field(u64, bw_ratio)
	),

	TP_fast_assign(
		__entry->m_bw = m_bw;
		__entry->l_bw = l_bw;
		__entry->cpu_bw = cpu_bw;
		__entry->gpu_bw = gpu_bw;
		__entry->bw_ratio = bw_ratio;
	),

	TP_printk("cpu_m_bw=%llu, cpu_l_bw=%llu, cpu_bw=%llu, gpu_bw=%llu, bw_ratio=%llu",
		__entry->m_bw,
		__entry->l_bw,
		__entry->cpu_bw,
		__entry->gpu_bw,
		__entry->bw_ratio)
);

TRACE_EVENT(cache_alloc_cap_fe_be,

	TP_PROTO(char *name, u32 cap, u64 fe, u64 be),

	TP_ARGS(name, cap, fe, be),

	TP_STRUCT__entry(
		__string(name, name)
		__field(u32, cap)
		__field(u64, fe)
		__field(u64, be)
	),

	TP_fast_assign(
		__assign_str(name);
		__entry->cap = cap;
		__entry->fe = fe;
		__entry->be = be;
	),

	TP_printk("client=%s, cap_kb=%u, fe_mbps=%llu, be_mbps=%llu",
		__get_str(name),
		__entry->cap,
		__entry->fe,
		__entry->be)
);

#endif /* _TRACE_CACHE_ALLOC_H */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .

#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE trace-cache_allocation

#include <trace/define_trace.h>
