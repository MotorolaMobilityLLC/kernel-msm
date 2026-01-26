// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */


#include "backend_qpace.h"

static int qpace_setup_params(struct zcomp_params *params)
{
	return 0;
}

static void qpace_release_params(struct zcomp_params *params)
{
}

static int qpace_create_ctx(struct zcomp_params *params, struct zcomp_ctx *ctx)
{
	return 0;
}

static void qpace_destroy_ctx(struct zcomp_ctx *ctx)
{
}

const struct zcomp_ops backend_qpace_lzq = {
	.name = "qpace-lzq",
	.setup_params = qpace_setup_params,
	.release_params = qpace_release_params,
	.create_ctx = qpace_create_ctx,
	.destroy_ctx = qpace_destroy_ctx,
};
