// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */


#include "backend_qpace.h"
#include "../../soc/qcom/qpace/qpace.h"

static int qpace_setup_lz4_params(struct zcomp_params *params)
{
	params->drv_data = (void *)&algorithms[LZ4_ALGORITHM];
	params->level = LZ4_ALGORITHM;
	return 0;
}

static int qpace_setup_lzq_params(struct zcomp_params *params)
{
	params->drv_data = (void *)&algorithms[LZQ_ALGORITHM];
	params->level = LZQ_ALGORITHM;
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

const struct zcomp_ops backend_qpace_lz4 = {
	.name = "qpace-lz4",
	.setup_params = qpace_setup_lz4_params,
	.release_params = qpace_release_params,
	.create_ctx = qpace_create_ctx,
	.destroy_ctx = qpace_destroy_ctx,
};

const struct zcomp_ops backend_qpace_lzq = {
	.name = "qpace-lzq",
	.setup_params = qpace_setup_lzq_params,
	.release_params = qpace_release_params,
	.create_ctx = qpace_create_ctx,
	.destroy_ctx = qpace_destroy_ctx,
};
