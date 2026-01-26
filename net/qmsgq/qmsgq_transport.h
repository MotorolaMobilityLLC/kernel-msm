/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#ifndef __QMSGQ_TRANSPORT_H_
#define __QMSGQ_TRANSPORT_H_

int qmsgq_transport_init(struct qmsgq_gh_device *qdev);
void qmsgq_transport_process_recv(struct qmsgq_gh_device *qdev, void *buf, size_t len);
#endif
