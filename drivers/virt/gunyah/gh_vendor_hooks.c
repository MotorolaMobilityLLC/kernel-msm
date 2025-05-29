// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2025 Qualcomm Innovation Center, Inc. All rights reserved.
 */

#ifdef CONFIG_ANDROID_VENDOR_HOOKS
#define CREATE_TRACE_POINTS
#include <trace/hooks/gunyah.h>

EXPORT_TRACEPOINT_SYMBOL_GPL(android_rvh_gh_vcpu_release);
EXPORT_TRACEPOINT_SYMBOL_GPL(android_rvh_gh_before_vcpu_run);
EXPORT_TRACEPOINT_SYMBOL_GPL(android_rvh_gh_after_vcpu_run);
EXPORT_TRACEPOINT_SYMBOL_GPL(android_rvh_gh_vm_release);
#endif
