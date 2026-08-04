/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM si_core

#if !defined(_TRACE_SI_CORE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_SI_CORE_H

#include <linux/tracepoint.h>

TRACE_EVENT(si_object_do_invoke_wait,
	TP_PROTO(const char *ob_name, uint32_t ob_type, uint32_t op),
	TP_ARGS(ob_name, ob_type, op),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(uint32_t, ob_type)
		__field(uint32_t, op)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->ob_type = ob_type;
		__entry->op = op;
	),
	TP_printk("ob_name=%s ob_type=0x%04x op=0x%08x",
		__get_str(str), __entry->ob_type, __entry->op)
);

TRACE_EVENT(si_object_do_invoke_ret,
	TP_PROTO(const char *ob_name, uint32_t ob_type, uint32_t op, int ret),
	TP_ARGS(ob_name, ob_type, op, ret),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(uint32_t, ob_type)
		__field(uint32_t, op)
		__field(int, ret)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->ob_type = ob_type;
		__entry->op = op;
		__entry->ret = ret;
	),
	TP_printk("ob_name=%s ob_type=0x%04x op=0x%08x ret=%d",
		__get_str(str), __entry->ob_type, __entry->op, __entry->ret)
);

TRACE_EVENT(si_object_do_ctx_invoke_ret,
	TP_PROTO(unsigned int oic_context_id, unsigned int oic_flags, int i, uint64_t response_type,
		int ret),
	TP_ARGS(oic_context_id, oic_flags, i, response_type, ret),
	TP_STRUCT__entry(
		__field(unsigned int, oic_context_id)
		__field(unsigned int, oic_flags)
		__field(int, i)
		__field(uint64_t, response_type)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->oic_context_id = oic_context_id;
		__entry->oic_flags = oic_flags;
		__entry->i = i;
		__entry->response_type = response_type;
		__entry->ret = ret;
	),
	TP_printk("oic_context_id=0x%08x oic_flags=0x%02x i=%d response_type=0x%08llx ret=%d",
		__entry->oic_context_id, __entry->oic_flags, __entry->i, __entry->response_type,
		__entry->ret)
);

TRACE_EVENT(si_object_invoke_ret,
	TP_PROTO(const char *ob_name, uint32_t ob_type, unsigned int ob_id, unsigned long op,
		int errno),
	TP_ARGS(ob_name, ob_type, ob_id, op, errno),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(uint32_t, ob_type)
		__field(unsigned int, ob_id)
		__field(unsigned long, op)
		__field(int, errno)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->ob_type = ob_type;
		__entry->ob_id = ob_id;
		__entry->op = op;
		__entry->errno = errno;
	),
	TP_printk("ob_name=%s ob_type=0x%04x ob_id=0x%08x op=0x%08lx errno=%d",
		__get_str(str), __entry->ob_type, __entry->ob_id, __entry->op, __entry->errno)
);

TRACE_EVENT(qseecom_process_listener_from_smcinvoke_ret,
	TP_PROTO(uint64_t response_type, int result, int ret),
	TP_ARGS(response_type, result, ret),
	TP_STRUCT__entry(
		__field(uint64_t, response_type)
		__field(int, result)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->response_type = response_type;
		__entry->result = result;
		__entry->ret = ret;
	),
	TP_printk("process_listener_from_smcinvoke_ret response_type=0x%08llx result=%d ret=%d",
		__entry->response_type, __entry->result, __entry->ret)
);

TRACE_EVENT(si_core_doorbell_irq_recv,
	TP_PROTO(int irq, bool worker_available, bool pending_set),
	TP_ARGS(irq, worker_available, pending_set),
	TP_STRUCT__entry(
		__field(int, irq)
		__field(bool, worker_available)
		__field(bool, pending_set)
	),
	TP_fast_assign(
		__entry->irq = irq;
		__entry->worker_available = worker_available;
		__entry->pending_set = pending_set;
	),
	TP_printk("irq=%d worker_available=%d pending_set=%d",
		__entry->irq, __entry->worker_available, __entry->pending_set)
);

TRACE_EVENT(si_core_doorbell_ack_ret,
	TP_PROTO(int ret),
	TP_ARGS(ret),
	TP_STRUCT__entry(
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->ret = ret;
	),
	TP_printk("ret=%d", __entry->ret)
);

TRACE_EVENT(si_core_doorbell_cb_dispatch_ret,
	TP_PROTO(int init_ret, u32 cxt, u32 op, int errno, bool pending_drain),
	TP_ARGS(init_ret, cxt, op, errno, pending_drain),
	TP_STRUCT__entry(
		__field(int, init_ret)
		__field(u32, cxt)
		__field(u32, op)
		__field(int, errno)
		__field(bool, pending_drain)
	),
	TP_fast_assign(
		__entry->init_ret = init_ret;
		__entry->cxt = cxt;
		__entry->op = op;
		__entry->errno = errno;
		__entry->pending_drain = pending_drain;
	),
	TP_printk("init_ret=%d cxt=0x%08x op=0x%08x errno=%d pending_drain=%d",
		__entry->init_ret, __entry->cxt, __entry->op, __entry->errno,
		__entry->pending_drain)
);

TRACE_EVENT(si_core_async_append,
	TP_PROTO(unsigned int context_id, size_t release_size),
	TP_ARGS(context_id, release_size),
	TP_STRUCT__entry(
		__field(unsigned int, context_id)
		__field(size_t, release_size)
	),
	TP_fast_assign(
		__entry->context_id = context_id;
		__entry->release_size = release_size;
	),
	TP_printk("context_id=%u release_size=%zu",
		__entry->context_id, __entry->release_size)
);

TRACE_EVENT(si_core_async_revive,
	TP_PROTO(unsigned int context_id),
	TP_ARGS(context_id),
	TP_STRUCT__entry(
		__field(unsigned int, context_id)
	),
	TP_fast_assign(
		__entry->context_id = context_id;
	),
	TP_printk("context_id=%u", __entry->context_id)
);

TRACE_EVENT(si_core_async_release,
	TP_PROTO(unsigned int context_id),
	TP_ARGS(context_id),
	TP_STRUCT__entry(
		__field(unsigned int, context_id)
	),
	TP_fast_assign(
		__entry->context_id = context_id;
	),
	TP_printk("context_id=%u", __entry->context_id)
);

TRACE_EVENT(si_core_async_fetch_drop,
	TP_PROTO(unsigned int context_id, size_t buffer_size, size_t used),
	TP_ARGS(context_id, buffer_size, used),
	TP_STRUCT__entry(
		__field(unsigned int, context_id)
		__field(size_t, buffer_size)
		__field(size_t, used)
	),
	TP_fast_assign(
		__entry->context_id = context_id;
		__entry->buffer_size = buffer_size;
		__entry->used = used;
	),
	TP_printk("context_id=%u buffer_size=%zu used=%zu",
		__entry->context_id, __entry->buffer_size, __entry->used)
);

TRACE_EVENT(si_core_wq_release_queued,
	TP_PROTO(const char *ob_name, int pending_count),
	TP_ARGS(ob_name, pending_count),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(int, pending_count)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->pending_count = pending_count;
	),
	TP_printk("ob_name=%s pending_count=%d",
		__get_str(str), __entry->pending_count)
);

TRACE_EVENT(si_core_wq_release_ret,
	TP_PROTO(const char *ob_name, int ret, int result, bool rescheduled,
		int release_failed),
	TP_ARGS(ob_name, ret, result, rescheduled, release_failed),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(int, ret)
		__field(int, result)
		__field(bool, rescheduled)
		__field(int, release_failed)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->ret = ret;
		__entry->result = result;
		__entry->rescheduled = rescheduled;
		__entry->release_failed = release_failed;
	),
	TP_printk("ob_name=%s ret=%d result=%d rescheduled=%d release_failed=%d",
		__get_str(str), __entry->ret, __entry->result, __entry->rescheduled,
		__entry->release_failed)
);

TRACE_EVENT(si_core_adci_start_ret,
	TP_PROTO(int ret),
	TP_ARGS(ret),
	TP_STRUCT__entry(
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->ret = ret;
	),
	TP_printk("ret=%d", __entry->ret)
);

TRACE_EVENT(si_core_adci_invoke_ret,
	TP_PROTO(bool is_shutdown, int ret, int result),
	TP_ARGS(is_shutdown, ret, result),
	TP_STRUCT__entry(
		__field(bool, is_shutdown)
		__field(int, ret)
		__field(int, result)
	),
	TP_fast_assign(
		__entry->is_shutdown = is_shutdown;
		__entry->ret = ret;
		__entry->result = result;
	),
	TP_printk("is_shutdown=%d ret=%d result=%d",
		__entry->is_shutdown, __entry->ret, __entry->result)
);

TRACE_EVENT(si_core_ffa_mem_xfer_ret,
	TP_PROTO(bool is_lend, u64 tag, u8 attrs, u64 ffa_handle, bool cache_hit,
		int ret),
	TP_ARGS(is_lend, tag, attrs, ffa_handle, cache_hit, ret),
	TP_STRUCT__entry(
		__field(bool, is_lend)
		__field(u64, tag)
		__field(u8, attrs)
		__field(u64, ffa_handle)
		__field(bool, cache_hit)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->is_lend = is_lend;
		__entry->tag = tag;
		__entry->attrs = attrs;
		__entry->ffa_handle = ffa_handle;
		__entry->cache_hit = cache_hit;
		__entry->ret = ret;
	),
	TP_printk("is_lend=%d tag=0x%llx attrs=0x%02x ffa_handle=0x%llx cache_hit=%d ret=%d",
		__entry->is_lend, __entry->tag, __entry->attrs, __entry->ffa_handle,
		__entry->cache_hit, __entry->ret)
);

TRACE_EVENT(si_core_ffa_mem_reclaim_ret,
	TP_PROTO(u64 ffa_handle, int ret),
	TP_ARGS(ffa_handle, ret),
	TP_STRUCT__entry(
		__field(u64, ffa_handle)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->ffa_handle = ffa_handle;
		__entry->ret = ret;
	),
	TP_printk("ffa_handle=0x%llx ret=%d", __entry->ffa_handle, __entry->ret)
);

TRACE_EVENT(si_core_ffa_shm_alloc_ret,
	TP_PROTO(size_t in_size, size_t out_size, size_t offset, int ret),
	TP_ARGS(in_size, out_size, offset, ret),
	TP_STRUCT__entry(
		__field(size_t, in_size)
		__field(size_t, out_size)
		__field(size_t, offset)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->in_size = in_size;
		__entry->out_size = out_size;
		__entry->offset = offset;
		__entry->ret = ret;
	),
	TP_printk("in_size=%zu out_size=%zu offset=%zu ret=%d",
		__entry->in_size, __entry->out_size, __entry->offset, __entry->ret)
);

TRACE_EVENT(mem_object_create_ret,
	TP_PROTO(const char *ob_name, u64 tag, u64 flags, size_t size, int ret),
	TP_ARGS(ob_name, tag, flags, size, ret),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(u64, tag)
		__field(u64, flags)
		__field(size_t, size)
		__field(int, ret)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->tag = tag;
		__entry->flags = flags;
		__entry->size = size;
		__entry->ret = ret;
	),
	TP_printk("ob_name=%s tag=0x%llx flags=0x%llx size=%zu ret=%d",
		__get_str(str), __entry->tag, __entry->flags, __entry->size,
		__entry->ret)
);

TRACE_EVENT(mem_object_map_ret,
	TP_PROTO(const char *ob_name, bool has_dma_buf, u64 handle, int ret),
	TP_ARGS(ob_name, has_dma_buf, handle, ret),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(bool, has_dma_buf)
		__field(u64, handle)
		__field(int, ret)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->has_dma_buf = has_dma_buf;
		__entry->handle = handle;
		__entry->ret = ret;
	),
	TP_printk("ob_name=%s has_dma_buf=%d handle=0x%llx ret=%d",
		__get_str(str), __entry->has_dma_buf, __entry->handle, __entry->ret)
);

TRACE_EVENT(mem_object_reclaim_ret,
	TP_PROTO(const char *ob_name, u64 handle, int ret),
	TP_ARGS(ob_name, handle, ret),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(u64, handle)
		__field(int, ret)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->handle = handle;
		__entry->ret = ret;
	),
	TP_printk("ob_name=%s handle=0x%llx ret=%d",
		__get_str(str), __entry->handle, __entry->ret)
);

TRACE_EVENT(mem_object_accept_ret,
	TP_PROTO(const char *ob_name, u64 handle, size_t len, int ret),
	TP_ARGS(ob_name, handle, len, ret),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(u64, handle)
		__field(size_t, len)
		__field(int, ret)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->handle = handle;
		__entry->len = len;
		__entry->ret = ret;
	),
	TP_printk("ob_name=%s handle=0x%llx len=%zu ret=%d",
		__get_str(str), __entry->handle, __entry->len, __entry->ret)
);

TRACE_EVENT(mem_object_destroy,
	TP_PROTO(const char *ob_name, bool had_dma_buf),
	TP_ARGS(ob_name, had_dma_buf),
	TP_STRUCT__entry(
		__string(str, ob_name)
		__field(bool, had_dma_buf)
	),
	TP_fast_assign(
		__assign_str(str);
		__entry->had_dma_buf = had_dma_buf;
	),
	TP_printk("ob_name=%s had_dma_buf=%d", __get_str(str), __entry->had_dma_buf)
);

#endif /* _TRACE_SI_CORE_H */
/*
 * Path must be relative to location of 'define_trace.h' header in kernel
 * Define path if not defined in bazel file
 */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE trace_si_core

/* This part must be outside protection */
#include <trace/define_trace.h>
