/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM qpace

#if !defined(_TRACE_QPACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_QPACE_H
#include <linux/tracepoint.h>

/*
 * start_qpace_urgent_decompress - called when qpace_urgent_decompress trigger
 * @src: Input address of the compressed page
 * @dst: Address to output the decompressed page to
 * @size: size of the compressed input-page
 *
 */
TRACE_EVENT(start_qpace_urgent_decompress,

	 TP_PROTO(void *src, void *dst, unsigned int size),
	 TP_ARGS(src, dst, size),

	 TP_STRUCT__entry(
		 __field(void *, src)
		 __field(void *, dst)
		 __field(unsigned int, size)
	 ),

	 TP_fast_assign(
		 __entry->src = src;
		 __entry->dst = dst;
		 __entry->size = size;
	 ),

	 TP_printk("src=0x%p dst=0x%p size=%d",
		__entry->src, __entry->dst, __entry->size)
);

/*
 * end_qpace_urgent_decompress - called when qpace_urgent_decompress trigger is done
 * @src: Input address of the compressed page
 * @dst: Address to output the decompressed page to
 * @size: size of the compressed input-page
 * @ret: return value
 * @duration_ns: duration of decompression in nanoseconds
 *
 */
TRACE_EVENT(end_qpace_urgent_decompress,

	 TP_PROTO(void *src, void *dst, unsigned int size, int ret, u64 duration_ns),
	 TP_ARGS(src, dst, size, ret, duration_ns),

	 TP_STRUCT__entry(
		 __field(void *,  src)
		 __field(void *, dst)
		 __field(unsigned int, size)
		 __field(int,  ret)
		 __field(u64, duration_ns)
	 ),

	 TP_fast_assign(
		 __entry->src = src;
		 __entry->dst = dst;
		 __entry->size = size;
		 __entry->ret = ret;
		 __entry->duration_ns = duration_ns;
	 ),

	 TP_printk("src=0x%p dst=0x%p size=%d ret=%d duration_ns=%llu",
		 __entry->src, __entry->dst, __entry->size, __entry->ret, __entry->duration_ns)
);

/*
 * start_qpace_compress - called when qpace compression begins
 * @batch_id: id of the batch being compressed
 *
 */
TRACE_EVENT(start_qpace_compress,

	 TP_PROTO(int batch_idx),
	 TP_ARGS(batch_idx),

	 TP_STRUCT__entry(
		 __field(u64, batch_idx)
	 ),

	 TP_fast_assign(
		 __entry->batch_idx = batch_idx;
	 ),

	 TP_printk("batch_idx=%llu",
		 __entry->batch_idx)
);

/*
 * end_qpace_compress - called when qpace compress is done
 * @batch_id: id of the batch being compressed
 * @nr_items: number of items in the compressed batch
 * @duration_ns: duration of compression in nanoseconds
 *
 */
TRACE_EVENT(end_qpace_compress,

	 TP_PROTO(int batch_idx, int nr_items, u64 duration_ns),
	 TP_ARGS(batch_idx, nr_items, duration_ns),

	 TP_STRUCT__entry(
		 __field(u64, batch_idx)
		 __field(u64, nr_items)
		 __field(u64, duration_ns)
	 ),

	 TP_fast_assign(
		 __entry->batch_idx = batch_idx;
		 __entry->nr_items = nr_items;
		 __entry->duration_ns = duration_ns;
	 ),

	 TP_printk("batch_idx=%llu nr_items=%llu duration_ns=%llu",
		 __entry->batch_idx, __entry->nr_items, __entry->duration_ns)
);

#endif /* _TRACE_QPACE_H */

/* This part must be outside protection */
#include <trace/define_trace.h>
