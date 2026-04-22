/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#ifndef _SOC_QCOM_SC_TCM_INTERNAL_H_
#define _SOC_QCOM_SC_TCM_INTERNAL_H_

extern int __vmap_pages_range_noflush(unsigned long addr, unsigned long end,
		pgprot_t prot, struct page **pages, unsigned int page_shift);

extern void __vunmap_range_noflush(unsigned long start, unsigned long end);
#endif
