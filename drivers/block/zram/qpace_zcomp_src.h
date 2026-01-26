/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include "backend_qpace.h"

static const struct zcomp_ops *qpace_backends[] = {
#if IS_ENABLED(CONFIG_QTI_PAGE_COMPRESSION_ENGINE)
	&backend_qpace_lzq,
#endif
	NULL
};

/* show available compressors */
static void qpace_available_show(const char *comp, char *buf, ssize_t *at)
{
	int i = 0;

	while (qpace_backends[i]) {

		if (!strcmp(comp, qpace_backends[i]->name)) {
			*at += sysfs_emit_at(buf, *at, "[%s] ",
					    qpace_backends[i]->name);
		} else {
			*at += sysfs_emit_at(buf, *at, "%s ", qpace_backends[i]->name);
		}

		i++;
	}
}

/* Lookup Qpace backends. */
static const struct zcomp_ops *lookup_qpace_backend_ops(const char *comp)
{
	int i = 0;

	while (qpace_backends[i]) {
		if (sysfs_streq(comp, qpace_backends[i]->name))
			break;
		i++;
	}
	return qpace_backends[i];
}
