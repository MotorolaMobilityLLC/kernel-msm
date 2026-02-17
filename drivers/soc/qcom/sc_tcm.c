// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "sc_tcm: " fmt

#include <linux/module.h>
#include <linux/mmzone.h>
#include <linux/mm.h>
#include <linux/mm_inline.h>
#include <linux/memremap.h>
#include <linux/slab.h>
#include <linux/genalloc.h>
#include <linux/of.h>
#include <linux/of_reserved_mem.h>
#include <linux/vmalloc.h>

#include <linux/soc/qcom/llcc-qcom.h>
#include "sc_tcm_internal.h"

struct sc_tcm_device {
	unsigned long base;
	unsigned long size;
	struct gen_pool *pool;
	struct mutex lock;
	struct llcc_tcm_data *tcm_data;
	/**
	 * @pending_deactivate: set when deactivation is requested while
	 * allocations are still outstanding. sc_tcm_mem_free() will complete
	 * the deactivation automatically when the last allocation is freed.
	 */
	bool pending_deactivate;
};

static struct sc_tcm_device *sc_tcm;

static int sc_tcm_add_mem(struct sc_tcm_device *sc_tcm)
{
	struct page **pages;
	u64 nr_pages, phys, base;
	int i, ret;

	base = sc_tcm->base;
	nr_pages = sc_tcm->size >> PAGE_SHIFT;
	pages = kvmalloc_array(nr_pages, sizeof(struct page *), GFP_KERNEL);
	if (!pages)
		return -ENOMEM;

	for (i = 0, phys = base; i < nr_pages; ++i, phys += PAGE_SIZE)
		pages[i] = phys_to_page(phys);

	ret = __vmap_pages_range_noflush((unsigned long)phys_to_virt(base),
			((unsigned long)phys_to_virt(base)) + sc_tcm->size,
			PAGE_KERNEL, pages, PAGE_SHIFT);
	if (ret) {
		pr_err("Failed to linear map the sc tcm memory(%llx, %lx), ret: %d\n",
				base, sc_tcm->size, ret);
		kvfree(pages);
		return ret;
	}
	/**
	 * The pages array is only needed temporarily for the vmap operation.
	 * Once the mapping is established, the array is no longer needed as
	 * the kernel maintains the mapping internally.
	 */
	kvfree(pages);

	return 0;
}

static void sc_tcm_remove_mem(struct sc_tcm_device *dev)
{
	unsigned long start = (unsigned long)phys_to_virt(dev->base);
	unsigned long end   = start + dev->size;

	__vunmap_range_noflush(start, end);
}

int sc_tcm_activate(void)
{
	struct llcc_tcm_data *data;
	int ret;

	if (!sc_tcm)
		return -ENODEV;
	guard(mutex)(&sc_tcm->lock);

	if (sc_tcm->pool) {
		sc_tcm->pending_deactivate = false;
		return 0;
	}

	data = llcc_tcm_activate();
	if (IS_ERR_OR_NULL(data))
		return data ? PTR_ERR(data) : -EINVAL;

	sc_tcm->tcm_data = data;
	sc_tcm->base = data->phys_addr;
	sc_tcm->size = data->mem_size;

	ret = sc_tcm_add_mem(sc_tcm);
	if (ret)
		goto err_deactivate;

	sc_tcm->pool = gen_pool_create(PAGE_SHIFT, -1);
	if (!sc_tcm->pool) {
		ret = -ENOMEM;
		goto err_remove_mem;
	}

	ret = gen_pool_add(sc_tcm->pool, sc_tcm->base, sc_tcm->size, -1);
	if (ret)
		goto err_destroy_pool;

	sc_tcm->pending_deactivate = false;
	return 0;

err_destroy_pool:
	gen_pool_destroy(sc_tcm->pool);
	sc_tcm->pool = NULL;
err_remove_mem:
	sc_tcm_remove_mem(sc_tcm);
err_deactivate:
	llcc_tcm_deactivate(data);
	sc_tcm->tcm_data = NULL;
	sc_tcm->base = 0;
	sc_tcm->size = 0;
	return ret;
}
EXPORT_SYMBOL_GPL(sc_tcm_activate);

int sc_tcm_deactivate(void)
{
	size_t total, avail;

	if (!sc_tcm)
		return -ENODEV;
	guard(mutex)(&sc_tcm->lock);

	if (!sc_tcm->pool)
		return 0;

	total = gen_pool_size(sc_tcm->pool);
	avail = gen_pool_avail(sc_tcm->pool);

	if (total != avail) {
		sc_tcm->pending_deactivate = true;
		return -EBUSY;
	}

	gen_pool_destroy(sc_tcm->pool);
	sc_tcm->pool = NULL;

	sc_tcm_remove_mem(sc_tcm);

	if (sc_tcm->tcm_data) {
		llcc_tcm_deactivate(sc_tcm->tcm_data);
		sc_tcm->tcm_data = NULL;
	}

	sc_tcm->base = 0;
	sc_tcm->size = 0;
	sc_tcm->pending_deactivate = false;
	return 0;
}
EXPORT_SYMBOL_GPL(sc_tcm_deactivate);

void *sc_tcm_mem_alloc(u64 len)
{
	u64 paddr;

	if (!sc_tcm)
		return ERR_PTR(-EINVAL);

	guard(mutex)(&sc_tcm->lock);

	if (!sc_tcm->pool || sc_tcm->pending_deactivate) {
		pr_debug("SC TCM allocation failed - not activated\n");
		return ERR_PTR(-ENOMEM);
	}

	paddr = gen_pool_alloc(sc_tcm->pool, len);

	if (!paddr)
		return ERR_PTR(-ENOMEM);

	return phys_to_virt(paddr);
}
EXPORT_SYMBOL_GPL(sc_tcm_mem_alloc);

void sc_tcm_mem_free(void *ptr, u64 len)
{
	phys_addr_t paddr;
	bool do_deactivate = false;

	if (!ptr)
		return;
	if (!sc_tcm)
		return;

	paddr = virt_to_phys(ptr);

	guard(mutex)(&sc_tcm->lock);

	if (sc_tcm->pool) {
		gen_pool_free(sc_tcm->pool, paddr, len);

		if (sc_tcm->pending_deactivate) {
			size_t total = gen_pool_size(sc_tcm->pool);
			size_t avail = gen_pool_avail(sc_tcm->pool);

			if (total == avail)
				do_deactivate = true;
		}
	}

	if (do_deactivate) {
		gen_pool_destroy(sc_tcm->pool);
		sc_tcm->pool = NULL;

		sc_tcm_remove_mem(sc_tcm);

		if (sc_tcm->tcm_data) {
			llcc_tcm_deactivate(sc_tcm->tcm_data);
			sc_tcm->tcm_data = NULL;
		}

		sc_tcm->base = 0;
		sc_tcm->size = 0;
		sc_tcm->pending_deactivate = false;
		pr_info("SC TCM: pending deactivation completed\n");
	}
}
EXPORT_SYMBOL_GPL(sc_tcm_mem_free);

static int __init sc_tcm_module_init(void)
{
	sc_tcm = kzalloc(sizeof(*sc_tcm), GFP_KERNEL);
	if (!sc_tcm)
		return -ENOMEM;

	mutex_init(&sc_tcm->lock);

	pr_info("SC TCM driver initialized (inactive)\n");
	return 0;
}
subsys_initcall(sc_tcm_module_init);

static void __exit sc_tcm_module_exit(void)
{
	if (!sc_tcm)
		return;

	sc_tcm_deactivate();
	kfree(sc_tcm);
	sc_tcm = NULL;
}
module_exit(sc_tcm_module_exit);

MODULE_DESCRIPTION("Qualcomm Technologies, Inc. SC TCM Driver");
MODULE_LICENSE("GPL");
