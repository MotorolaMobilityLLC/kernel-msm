/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _MEM_BUF_ALTMAP_H
#define _MEM_BUF_ALTMAP_H


#include <linux/dma-buf.h>
#include <linux/mem-buf.h>
#include <uapi/linux/mem-buf.h>
#include <linux/gunyah/gh_rm_drv.h>

struct dmabuf_membuf_helper {
	void *(*dmabuf_membuf_alloc)(struct mem_buf_allocation_data *alloc_data);
	void (*dmabuf_membuf_free)(void *__membuf);
	struct gh_sgl_desc *(*dmabuf_membuf_get_sgl)(void *__membuf);
	size_t (*dmabuf_membuf_determine_memmap_size)(size_t dmabuf_size);
};

#if IS_ENABLED(CONFIG_QCOM_DMABUF_HEAPS_TVM_CARVEOUT)
void register_helper(struct dmabuf_membuf_helper *helper_obj);
#else
static inline void register_helper(struct dmabuf_membuf_helper *helper_obj)
{
}
#endif /* CONFIG_QCOM_DMABUF_HEAPS_TVM_CARVEOUT */

#endif /* _MEM_BUF_ALTMAP_H */
