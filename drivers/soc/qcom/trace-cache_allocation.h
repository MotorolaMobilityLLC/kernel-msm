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

TRACE_EVENT(cache_alloc_fe_be_update,

	TP_PROTO(char *name, u64 bw_wgt, u64 cur_wgt, u64 cal_size_kb, int wt_prop, int gear_lvl),

	TP_ARGS(name, bw_wgt, cur_wgt, cal_size_kb, wt_prop, gear_lvl),

	TP_STRUCT__entry(
		__string(name, name)
		__field(u64, bw_wgt)
		__field(u64, cur_wgt)
		__field(u64, cal_size_kb)
		__field(int, wt_prop)
		__field(int, gear_lvl)
	),

	TP_fast_assign(
		__assign_str(name);
		__entry->bw_wgt = bw_wgt;
		__entry->cur_wgt = cur_wgt;
		__entry->cal_size_kb = cal_size_kb;
		__entry->wt_prop = wt_prop;
		__entry->gear_lvl = gear_lvl;
	),

	TP_printk("client=%s, bw_wgt=%llu, cur_wgt=%llu, cal_size_kb=%llu, wt_prop=%d, gear_lvl=%d",
		__get_str(name),
		__entry->bw_wgt,
		__entry->cur_wgt,
		__entry->cal_size_kb,
		__entry->wt_prop,
		__entry->gear_lvl)
);

TRACE_EVENT(cache_alloc_cpu_mpam_mon_ref,

	TP_PROTO(int cluster, int monitor_id,
		u32 csu_mon_cnt, u64 mbw_mon_bw, int bw_portion, int tp),

	TP_ARGS(cluster, monitor_id, csu_mon_cnt, mbw_mon_bw, bw_portion, tp),

	TP_STRUCT__entry(
		__field(int, cluster)
		__field(int, monitor_id)
		__field(u32, csu_mon_cnt)
		__field(u64, mbw_mon_bw)
		__field(int, bw_portion)
		__field(int, tp)
	),

	TP_fast_assign(
		__entry->cluster = cluster;
		__entry->monitor_id = monitor_id;
		__entry->csu_mon_cnt = csu_mon_cnt;
		__entry->mbw_mon_bw = mbw_mon_bw;
		__entry->bw_portion = bw_portion;
		__entry->tp = tp;
	),

	TP_printk("cluster%d, monitor_id=%d, csu_mon_cnt=%u, mbw_mon_bw=%llu, bw_portion=%d, l2_tp=%d",
		__entry->cluster,
		__entry->monitor_id,
		__entry->csu_mon_cnt,
		__entry->mbw_mon_bw,
		__entry->bw_portion,
		__entry->tp)
);

TRACE_EVENT(cache_alloc_monitor_id_update,

	TP_PROTO(int monitor_id, int tp, int mbwu, int tp_thresh, int mbwu_thresh),

	TP_ARGS(monitor_id, tp, mbwu, tp_thresh, mbwu_thresh),

	TP_STRUCT__entry(
		__field(int, monitor_id)
		__field(int, tp)
		__field(int, mbwu)
		__field(int, tp_thresh)
		__field(int, mbwu_thresh)
	),

	TP_fast_assign(
		__entry->monitor_id = monitor_id;
		__entry->tp = tp;
		__entry->mbwu = mbwu;
		__entry->tp_thresh = tp_thresh;
		__entry->mbwu_thresh = mbwu_thresh;
	),

	TP_printk("monitor_id=%d, tp=%d, mbwu=%d, tp_thresh=%d, mbwu_thresh=%d",
		__entry->monitor_id,
		__entry->tp,
		__entry->mbwu,
		__entry->tp_thresh,
		__entry->mbwu_thresh)
);

TRACE_EVENT(cache_alloc_cpu_mpam_value,

	TP_PROTO(int part_id, int monitor_id, int monitor_en,
		int apps_gear, int gpu_gear, u32 slc_partition_id),

	TP_ARGS(part_id, monitor_id, monitor_en, apps_gear, gpu_gear, slc_partition_id),

	TP_STRUCT__entry(
		__field(int, part_id)
		__field(int, monitor_id)
		__field(int, monitor_en)
		__field(int, apps_gear)
		__field(int, gpu_gear)
		__field(u32, slc_partition_id)
	),

	TP_fast_assign(
		__entry->part_id = part_id;
		__entry->monitor_id = monitor_id;
		__entry->monitor_en = monitor_en;
		__entry->apps_gear = apps_gear;
		__entry->gpu_gear = gpu_gear;
		__entry->slc_partition_id = slc_partition_id;
	),

	TP_printk("part_id=%d, monitor_id=%d, monitor_en=%d, apps_gear=%d, gpu_gear=%d, slc_partition_id=%u",
		__entry->part_id,
		__entry->monitor_id,
		__entry->monitor_en,
		__entry->apps_gear,
		__entry->gpu_gear,
		__entry->slc_partition_id)
);

TRACE_EVENT(cache_alloc_cpu_mpam_monitor,

	TP_PROTO(bool status, int idx),

	TP_ARGS(status, idx),

	TP_STRUCT__entry(
		__field(bool, status)
		__field(int, idx)
	),

	TP_fast_assign(
		__entry->status = status;
		__entry->idx = idx;
	),

	TP_printk("thread mpam triggered=%d, tt idx=%d",
		__entry->status,
		__entry->idx)
);

#endif /* _TRACE_CACHE_ALLOC_H */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .

#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE trace-cache_allocation

#include <trace/define_trace.h>
