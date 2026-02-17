/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _SOC_QCOM_SC_TCM_H_
#define _SOC_QCOM_SC_TCM_H_

#ifdef CONFIG_QCOM_SC_TCM_MEM_MODULE
/**
 * sc_tcm_activate - Activate the SC TCM region.
 *
 * Calls llcc_tcm_activate() to obtain the physical address and size of the
 * TCM slice, establishes the linear kernel mapping, and creates the gen_pool
 * so that sc_tcm_mem_alloc() can serve allocations.
 *
 * Returns 0 on success, negative error code on failure.
 * Returns 0 immediately (no-op) if already active.
 */
extern int sc_tcm_activate(void);

/**
 * sc_tcm_deactivate - Deactivate the SC TCM region.
 *
 * Destroys the gen_pool, removes the linear mapping, and releases the TCM
 * slice back to the LLCC.
 *
 * Returns 0 on success.
 * Returns -EBUSY if allocations are still outstanding.
 */
extern int sc_tcm_deactivate(void);

/**
 * sc_tcm_mem_alloc - Allocate memory from the SC TCM gen_pool.
 * @len: number of bytes to allocate
 *
 * Returns a kernel virtual address on success.
 * Returns ERR_PTR(-ENOMEM) if the TCM is not activated or the pool is full.
 * Caller must check the return value with IS_ERR() before using.
 */
extern void *sc_tcm_mem_alloc(u64 len);

/**
 * sc_tcm_mem_free - Return memory to the SC TCM gen_pool.
 * @ptr: virtual address returned by sc_tcm_mem_alloc()
 * @len: size of the allocation
 *
 * If a deactivation was requested while allocations were outstanding
 * (pending_deactivate), this function will automatically complete the
 * deactivation once the last allocation is freed.
 */
extern void sc_tcm_mem_free(void *ptr, u64 len);

#else /* !CONFIG_QCOM_SC_TCM_MEM_MODULE */
static inline int sc_tcm_activate(void) { return -ENODEV; }
static inline int sc_tcm_deactivate(void) { return -ENODEV; }
static inline void *sc_tcm_mem_alloc(u64 len) { return NULL; }
static inline void sc_tcm_mem_free(void *ptr, u64 len) {}
#endif

#endif
