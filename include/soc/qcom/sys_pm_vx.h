/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef __SYS_PM_VX__
#define __SYS_PM_VX__

#if IS_ENABLED(CONFIG_QTI_SYS_PM_VX)

void trigger_dump_enable(void);
void trigger_dump_disable(void);

#else

void trigger_dump_enable(void)
{ return; }
void trigger_dump_disable(void)
{ return; }

#endif

#endif
