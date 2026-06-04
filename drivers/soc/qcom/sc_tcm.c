// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "sc_tcm: " fmt

#include <linux/kobject.h>
#include <linux/memory.h>
#include <linux/module.h>
#include <linux/mmzone.h>
#include <linux/mm.h>
#include <linux/mm_inline.h>
#include <linux/memremap.h>
#include <linux/slab.h>
#include <linux/genalloc.h>
#include <linux/of.h>
#include <linux/of_reserved_mem.h>
#include <linux/sysfs.h>
#include <linux/vmalloc.h>

#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/soc/qcom/llcc-qcom.h>
#include <linux/soc/qcom/sc_tcm.h>
#include "sc_tcm_internal.h"

#define SC_TCM_SYSFS_KOBJ_NAME	"sc_tcm"

/**
 * enum sc_tcm_state - SC TCM activation state (modeled after mem-offline)
 * @SC_TCM_OFFLINE:         tcm in deactivated state
 * @SC_TCM_ONLINE:          tcm activation successful
 * @SC_TCM_GOING_OFFLINE:   tcm deactivation in progress
 * @SC_TCM_PENDING_OFFLINE: deactivation deferred until pool is free completely
 */
enum sc_tcm_state {
	SC_TCM_OFFLINE,
	SC_TCM_ONLINE,
	SC_TCM_GOING_OFFLINE,
	SC_TCM_PENDING_OFFLINE,
};

static const char * const sc_tcm_state_str[] = {
	[SC_TCM_OFFLINE]         = "offline",
	[SC_TCM_ONLINE]          = "online",
	[SC_TCM_GOING_OFFLINE]   = "going-offline",
	[SC_TCM_PENDING_OFFLINE] = "pending-offline",
};

struct sc_tcm_device {
	unsigned long base;
	unsigned long size;
	struct gen_pool *pool;
	struct mutex lock;
	struct llcc_tcm_data *tcm_data;
	enum sc_tcm_state state;
	struct kobject *kobj;
	struct platform_device *dummy_pdev;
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
	flush_tlb_kernel_range((unsigned long)phys_to_virt(base),
			       (unsigned long)phys_to_virt(base) + sc_tcm->size);


	return 0;
}

static void sc_tcm_remove_mem(struct sc_tcm_device *dev)
{
	unsigned long start = (unsigned long)phys_to_virt(dev->base);
	unsigned long end   = start + dev->size;
	dma_addr_t dma_addr;

	if (dev->dummy_pdev) {
		/* map  → dcache_clean_poc: flush CPU writes */
		dma_addr = dma_map_single(&dev->dummy_pdev->dev, (void *)start,
					  dev->size, DMA_BIDIRECTIONAL);
		if (!dma_mapping_error(&dev->dummy_pdev->dev, dma_addr))
			/* unmap → dcache_inval_poc: drop stale cache lines */
			dma_unmap_single(&dev->dummy_pdev->dev, dma_addr,
					 dev->size, DMA_BIDIRECTIONAL);
	}

	__vunmap_range_noflush(start, end);
	flush_tlb_kernel_range(start, end);
}

int sc_tcm_activate(void)
{
	struct llcc_tcm_data *data;
	int ret;

	if (!sc_tcm)
		return -ENODEV;
	guard(mutex)(&sc_tcm->lock);

	if (sc_tcm->pool) {
		sc_tcm->state = SC_TCM_ONLINE;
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

	sc_tcm->state = SC_TCM_ONLINE;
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
	sc_tcm->state = SC_TCM_OFFLINE;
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
		sc_tcm->state = SC_TCM_PENDING_OFFLINE;
		return -EBUSY;
	}

	sc_tcm->state = SC_TCM_GOING_OFFLINE;

	gen_pool_destroy(sc_tcm->pool);
	sc_tcm->pool = NULL;

	sc_tcm_remove_mem(sc_tcm);

	if (sc_tcm->tcm_data) {
		llcc_tcm_deactivate(sc_tcm->tcm_data);
		sc_tcm->tcm_data = NULL;
	}

	sc_tcm->base = 0;
	sc_tcm->size = 0;
	sc_tcm->state = SC_TCM_OFFLINE;
	return 0;
}
EXPORT_SYMBOL_GPL(sc_tcm_deactivate);

void *sc_tcm_mem_alloc(u64 len)
{
	u64 paddr;

	if (!sc_tcm)
		return ERR_PTR(-EINVAL);

	guard(mutex)(&sc_tcm->lock);

	if (!sc_tcm->pool || sc_tcm->state != SC_TCM_ONLINE) {
		pr_debug("allocation failed - not activated\n");
		return ERR_PTR(-ENOMEM);
	}

	paddr = gen_pool_alloc(sc_tcm->pool, len);

	if (!paddr)
		return ERR_PTR(-ENOMEM);

	void *vaddr = phys_to_virt(paddr);

	memset(vaddr, 0, len);
	return vaddr;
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

		if (sc_tcm->state == SC_TCM_PENDING_OFFLINE) {
			size_t total = gen_pool_size(sc_tcm->pool);
			size_t avail = gen_pool_avail(sc_tcm->pool);

			if (total == avail)
				do_deactivate = true;
		}
	}

	if (do_deactivate) {
		sc_tcm->state = SC_TCM_GOING_OFFLINE;

		gen_pool_destroy(sc_tcm->pool);
		sc_tcm->pool = NULL;

		sc_tcm_remove_mem(sc_tcm);

		if (sc_tcm->tcm_data) {
			llcc_tcm_deactivate(sc_tcm->tcm_data);
			sc_tcm->tcm_data = NULL;
		}

		sc_tcm->base = 0;
		sc_tcm->size = 0;
		sc_tcm->state = SC_TCM_OFFLINE;
		pr_debug("pending deactivation completed\n");
	}
}
EXPORT_SYMBOL_GPL(sc_tcm_mem_free);

static ssize_t online_store(struct kobject *kobj,
			    struct kobj_attribute *attr,
			    const char *buf, size_t count)
{
	bool val;
	int ret;

	ret = kstrtobool(buf, &val);
	if (ret)
		return ret;
	if (!sc_tcm)
		return -ENODEV;

	if (val) {
		ret = sc_tcm_activate();
		if (ret) {
			pr_err("activation failed: %d\n", ret);
			return ret;
		}
		return count;
	}
	ret = sc_tcm_deactivate();
	if (ret == -EBUSY)
		return count;

	return ret ? ret : count;
}

static ssize_t status_show(struct kobject *kobj,
			   struct kobj_attribute *attr,
			   char *buf)
{
	const char *s;

	if (!sc_tcm)
		return scnprintf(buf, PAGE_SIZE, "uninitialized\n");
	guard(mutex)(&sc_tcm->lock);
	s = sc_tcm_state_str[sc_tcm->state];
	return scnprintf(buf, PAGE_SIZE, "%s\n", s);
}

static ssize_t allocated_bytes_show(struct kobject *kobj,
				    struct kobj_attribute *attr,
				    char *buf)
{
	size_t allocated = 0;

	if (sc_tcm) {
		guard(mutex)(&sc_tcm->lock);
		if (sc_tcm->pool) {
			size_t total = gen_pool_size(sc_tcm->pool);
			size_t avail = gen_pool_avail(sc_tcm->pool);

			allocated = total - avail;
		}
	}
	return scnprintf(buf, PAGE_SIZE, "%zu\n", allocated);
}

static ssize_t total_bytes_show(struct kobject *kobj,
				struct kobj_attribute *attr,
				char *buf)
{
	size_t total = 0;

	if (sc_tcm) {
		guard(mutex)(&sc_tcm->lock);
		total = sc_tcm->size;
	}
	return scnprintf(buf, PAGE_SIZE, "%zu\n", total);
}

static struct kobj_attribute online_attr          = __ATTR_WO(online);
static struct kobj_attribute status_attr          = __ATTR_RO(status);
static struct kobj_attribute allocated_bytes_attr = __ATTR_RO(allocated_bytes);
static struct kobj_attribute total_bytes_attr     = __ATTR_RO(total_bytes);

static struct attribute *sc_tcm_attrs[] = {
	&online_attr.attr,
	&status_attr.attr,
	&allocated_bytes_attr.attr,
	&total_bytes_attr.attr,
	NULL,
};

static const struct attribute_group sc_tcm_attr_group = {
	.attrs = sc_tcm_attrs,
};

static int __init sc_tcm_module_init(void)
{
	int ret;

	sc_tcm = kzalloc(sizeof(*sc_tcm), GFP_KERNEL);
	if (!sc_tcm)
		return -ENOMEM;

	mutex_init(&sc_tcm->lock);

	if (!kernel_kobj) {
		pr_err("kernel_kobj not available\n");
		ret = -ENODEV;
		goto err_free;
	}

	sc_tcm->kobj = kobject_create_and_add(SC_TCM_SYSFS_KOBJ_NAME,
					      kernel_kobj);
	if (!sc_tcm->kobj) {
		pr_err("Failed to create sysfs kobject\n");
		ret = -ENOMEM;
		goto err_free;
	}

	ret = sysfs_create_group(sc_tcm->kobj, &sc_tcm_attr_group);
	if (ret) {
		pr_err("Failed to create sysfs group: %d\n", ret);
		goto err_kobj_put;
	}

	sc_tcm->dummy_pdev = platform_device_alloc("sc_tcm_dma", -1);
	if (sc_tcm->dummy_pdev) {
		ret = platform_device_add(sc_tcm->dummy_pdev);
		if (ret) {
			pr_warn("Failed to add dummy DMA device (%d)\n", ret);
			platform_device_put(sc_tcm->dummy_pdev);
			sc_tcm->dummy_pdev = NULL;
		}
	} else {
		pr_warn("Failed to alloc dummy DMA device\n");
	}

	return 0;

err_kobj_put:
	kobject_put(sc_tcm->kobj);
	sc_tcm->kobj = NULL;
err_free:
	kfree(sc_tcm);
	sc_tcm = NULL;
	return ret;
}
subsys_initcall(sc_tcm_module_init);

static void __exit sc_tcm_module_exit(void)
{
	if (!sc_tcm)
		return;

	if (sc_tcm->kobj) {
		sysfs_remove_group(sc_tcm->kobj, &sc_tcm_attr_group);
		kobject_put(sc_tcm->kobj);
		sc_tcm->kobj = NULL;
	}

	if (sc_tcm->dummy_pdev) {
		platform_device_unregister(sc_tcm->dummy_pdev);
		sc_tcm->dummy_pdev = NULL;
	}

	sc_tcm_deactivate();
	kfree(sc_tcm);
	sc_tcm = NULL;
}
module_exit(sc_tcm_module_exit);

MODULE_DESCRIPTION("Qualcomm Technologies, Inc. SC TCM Driver");
MODULE_LICENSE("GPL");
