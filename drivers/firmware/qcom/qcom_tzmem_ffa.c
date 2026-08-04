// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "qcom_tzmem_ffa: [%s]: " fmt, __func__

#include <linux/arm_ffa.h>
#include <linux/scatterlist.h>
#include <linux/dma-mapping.h>
#include "qcom_tzmem.h"
#include "trace_qcom_tzmem.h"

static struct ffa_device *qcom_tzmem_ffa_dev;
static struct device *qcom_tzmem_dev;

/* We can have only one QTEE Secure Partition with the given UUID */
/* 6906b275-0690-52b5-8e88-1068bcbd6a48 */
#define QCOM_TZMEM_FFA_UUID  \
	UUID_INIT(0x6906b275, 0x0690, 0x52b5, 0x8e, 0x88, 0x10, 0x68, 0xbc, 0xbd, 0x6a, 0x48)

static int qcom_tzmem_ffa_mem_share_internal(struct sg_table *sgt, uint64_t *ffa_handle)
{
	int rc = 0;

	struct ffa_mem_region_attributes mem_attr = {
		.receiver = qcom_tzmem_ffa_dev->vm_id,
		.attrs = FFA_MEM_RW,
		.flag = 0,
	};

	struct ffa_mem_ops_args mem_args = {
		.attrs = &mem_attr,
		.use_txbuf = true,
		.nattrs = 1,
		.flags = 0,
		.sg = sgt->sgl,
	};

	rc = qcom_tzmem_ffa_dev->ops->mem_ops->memory_share(&mem_args);
	if (rc) {
		pr_err("Failed to share memory, ret: %d\n", rc);
		return rc;
	}

	pr_debug("Memory shared successfully, ffa_handle: 0x%llx\n", mem_args.g_handle);
	*ffa_handle = mem_args.g_handle;

	return 0;
}

int qcom_tzmem_ffa_mem_share(const void *vaddr, const dma_addr_t dma_addr,
			     size_t size, bool is_cached, uint64_t *ffa_handle)
{
	struct sg_table sgt;
	int rc;

	if (!qcom_tzmem_ffa_dev || !qcom_tzmem_dev)
		return -ENODEV;

	pr_debug("vaddr: 0x%p, , paddr: 0x%llx, size: 0x%zx\n", vaddr, dma_addr, size);

	if (!is_cached) {
		/* Try dma_get_sgtable() if dma_addr is valid */
		rc = dma_get_sgtable(qcom_tzmem_dev, &sgt, (void *)vaddr, dma_addr, size);
		if (rc) {
			pr_err("dma_get_sgtable failed, rc: %d\n", rc);
			return rc;
		}
	} else {
		size_t nr_pages = PAGE_ALIGN(size) / PAGE_SIZE;
		struct page **pages __free(kfree) = kcalloc(nr_pages, sizeof(*pages), GFP_KERNEL);
		if (!pages)
			return -ENOMEM;

		for (int i = 0; i < nr_pages; i++)
			pages[i] = virt_to_page((uint8_t *)vaddr + i * PAGE_SIZE);

		rc = sg_alloc_table_from_pages(&sgt, pages, nr_pages, 0,
						nr_pages * PAGE_SIZE, GFP_KERNEL);
		if (rc) {
			pr_err("Failed to allocate sg list, rc: %d\n", rc);
			return rc;
		}
	}

	/* Share memory via FFA */
	rc = qcom_tzmem_ffa_mem_share_internal(&sgt, ffa_handle);
	if (rc)
		pr_err("Failed to share memory, rc: %d\n", rc);

	sg_free_table(&sgt);
	trace_qcom_tzmem_shmbridge_create_ret(dma_addr, size, 0, rc ? 0 : *ffa_handle, rc);
	return rc;
}

int qcom_tzmem_ffa_mem_reclaim(uint64_t ffa_handle)
{
	int rc = 0;

	if (!qcom_tzmem_ffa_dev)
		return -ENODEV;

	pr_debug("reclaim enter: ffa_handle: 0x%llx\n", ffa_handle);

	rc = qcom_tzmem_ffa_dev->ops->mem_ops->memory_reclaim(ffa_handle, 0);
	if (rc)
		pr_err("mem_reclaim failed: handle: 0x%llx, rc: %d\n", ffa_handle, rc);

	trace_qcom_tzmem_shmbridge_delete_ret(ffa_handle, rc);
	return rc;
}

static int qcom_tzmem_ffa_probe(struct ffa_device *ffa_dev)
{
	qcom_tzmem_ffa_dev = ffa_dev;
	return 0;
}

static void qcom_tzmem_ffa_remove(struct ffa_device *ffa_dev)
{
	qcom_tzmem_dev = NULL;
	qcom_tzmem_ffa_dev = NULL;
}

static const struct ffa_device_id qcom_tzmem_ffa_device_id[] = {
	{ QCOM_TZMEM_FFA_UUID },
	{}
};

static struct ffa_driver qcom_tzmem_ffa_driver = {
	.name = "qcom_tzmem_ffa",
	.probe = qcom_tzmem_ffa_probe,
	.remove = qcom_tzmem_ffa_remove,
	.id_table = qcom_tzmem_ffa_device_id,
};

int qcom_tzmem_ffa_register(struct device *dev)
{
	if (qcom_tzmem_dev)
		return -EBUSY;

	qcom_tzmem_dev = dev;

	return ffa_register(&qcom_tzmem_ffa_driver);
}
