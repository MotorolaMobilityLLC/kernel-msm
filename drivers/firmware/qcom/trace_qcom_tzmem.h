/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM qcom_tzmem

#if !defined(_TRACE_QCOM_TZMEM_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_QCOM_TZMEM_H

#include <linux/tracepoint.h>

TRACE_EVENT(qcom_tzmem_alloc_ret,
	TP_PROTO(void *pool, size_t size, int ret),
	TP_ARGS(pool, size, ret),
	TP_STRUCT__entry(
		__field(void *, pool)
		__field(size_t, size)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->pool = pool;
		__entry->size = size;
		__entry->ret = ret;
	),
	TP_printk("pool=%p size=%zu ret=%d",
		__entry->pool, __entry->size, __entry->ret)
);

TRACE_EVENT(qcom_tzmem_pool_wait_ret,
	TP_PROTO(void *pool, size_t size, size_t avail, int ret),
	TP_ARGS(pool, size, avail, ret),
	TP_STRUCT__entry(
		__field(void *, pool)
		__field(size_t, size)
		__field(size_t, avail)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->pool = pool;
		__entry->size = size;
		__entry->avail = avail;
		__entry->ret = ret;
	),
	TP_printk("pool=%p size=%zu avail=%zu ret=%d",
		__entry->pool, __entry->size, __entry->avail, __entry->ret)
);

TRACE_EVENT(qcom_tzmem_free_ret,
	TP_PROTO(void *pool, size_t size, bool is_area),
	TP_ARGS(pool, size, is_area),
	TP_STRUCT__entry(
		__field(void *, pool)
		__field(size_t, size)
		__field(bool, is_area)
	),
	TP_fast_assign(
		__entry->pool = pool;
		__entry->size = size;
		__entry->is_area = is_area;
	),
	TP_printk("pool=%p size=%zu is_area=%d",
		__entry->pool, __entry->size, __entry->is_area)
);

TRACE_EVENT(qcom_tzmem_shmbridge_create_ret,
	TP_PROTO(u64 paddr, size_t size, u32 ns_vmid_num, u64 handle, int ret),
	TP_ARGS(paddr, size, ns_vmid_num, handle, ret),
	TP_STRUCT__entry(
		__field(u64, paddr)
		__field(size_t, size)
		__field(u32, ns_vmid_num)
		__field(u64, handle)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->paddr = paddr;
		__entry->size = size;
		__entry->ns_vmid_num = ns_vmid_num;
		__entry->handle = handle;
		__entry->ret = ret;
	),
	TP_printk("paddr=0x%llx size=%zu ns_vmid_num=%u handle=0x%llx ret=%d",
		__entry->paddr, __entry->size, __entry->ns_vmid_num, __entry->handle,
		__entry->ret)
);

TRACE_EVENT(qcom_tzmem_shmbridge_delete_ret,
	TP_PROTO(u64 handle, int ret),
	TP_ARGS(handle, ret),
	TP_STRUCT__entry(
		__field(u64, handle)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->handle = handle;
		__entry->ret = ret;
	),
	TP_printk("handle=0x%llx ret=%d", __entry->handle, __entry->ret)
);

TRACE_EVENT(qtee_shmbridge_alloc_shm_ret,
	TP_PROTO(size_t size, u64 paddr, int ret),
	TP_ARGS(size, paddr, ret),
	TP_STRUCT__entry(
		__field(size_t, size)
		__field(u64, paddr)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->size = size;
		__entry->paddr = paddr;
		__entry->ret = ret;
	),
	TP_printk("size=%zu paddr=0x%llx ret=%d",
		__entry->size, __entry->paddr, __entry->ret)
);

TRACE_EVENT(qtee_shmbridge_free_shm_ret,
	TP_PROTO(u64 paddr, size_t size),
	TP_ARGS(paddr, size),
	TP_STRUCT__entry(
		__field(u64, paddr)
		__field(size_t, size)
	),
	TP_fast_assign(
		__entry->paddr = paddr;
		__entry->size = size;
	),
	TP_printk("paddr=0x%llx size=%zu", __entry->paddr, __entry->size)
);


#endif /* _TRACE_QCOM_TZMEM_H */
/*
 * Path must be relative to location of 'define_trace.h' header in kernel
 * Define path if not defined in bazel file
 */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE trace_qcom_tzmem

/* This part must be outside protection */
#include <trace/define_trace.h>
