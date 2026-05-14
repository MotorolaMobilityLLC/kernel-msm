// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#define pr_fmt(fmt) "mpam_notifier: " fmt

#include <linux/module.h>
#include <linux/mutex.h>
#include <soc/qcom/mpam_notifier.h>
#include <soc/qcom/mpam_msc.h>
#include <soc/qcom/mpam_slc.h>

#define MPAM_CLIENT_MAX 8

static struct blocking_notifier_head mpam_notify_heads[MPAM_CLIENT_MAX];
static struct mutex mpam_notify_locks[MPAM_CLIENT_MAX];

static int qcom_mpam_notifier_client_query(void *mpam_msc,
					   const char *client_name)
{
	struct qcom_mpam_msc *qcom_msc = (struct qcom_mpam_msc *)mpam_msc;
	struct qcom_slc_capability *slc_capability;
	struct slc_client_capability *slc_client_cap;
	int client_id;

	if (!qcom_msc || qcom_msc->qcom_msc_id.qcom_msc_type != SLC)
		return -EINVAL;

	slc_capability = (struct qcom_slc_capability *)qcom_msc->msc_capability;
	for (client_id = 0; client_id < slc_capability->num_clients;
	     client_id++) {
		slc_client_cap = &(slc_capability->slc_client_cap[client_id]);

		if (!slc_client_cap->client_name) {
			pr_err("Client name is NULL for client id %d.\n",
			       client_id);
			continue;
		}

		if (strcmp(client_name, slc_client_cap->client_name) == 0)
			return client_id;
	}

	return -EINVAL;
}

int qcom_mpam_register_notifier(void *mpam_msc, const char *client_name,
				struct notifier_block *nb)
{
	int client_id = -EINVAL;

	if (!client_name || !nb)
		return -EINVAL;

	client_id = qcom_mpam_notifier_client_query(mpam_msc, client_name);
	if (client_id < 0) {
		pr_err("Query client id failed by %s.\n", client_name);
		return client_id;
	}

	if (client_id >= MPAM_CLIENT_MAX) {
		pr_err("Client_id: %d is out of range.\n", client_id);
		return -EINVAL;
	}

	return blocking_notifier_chain_register(&mpam_notify_heads[client_id],
						nb);
}
EXPORT_SYMBOL_GPL(qcom_mpam_register_notifier);

int qcom_mpam_unregister_notifier(void *mpam_msc, const char *client_name,
				  struct notifier_block *nb)
{
	int client_id = -EINVAL;

	if (!client_name || !nb)
		return -EINVAL;

	client_id = qcom_mpam_notifier_client_query(mpam_msc, client_name);
	if (client_id < 0) {
		pr_err("Query client id failed by %s.\n", client_name);
		return client_id;
	}

	if (client_id >= MPAM_CLIENT_MAX) {
		pr_err("Client_id: %d is out of range.\n", client_id);
		return -EINVAL;
	}

	return blocking_notifier_chain_unregister(&mpam_notify_heads[client_id],
						  nb);
}
EXPORT_SYMBOL_GPL(qcom_mpam_unregister_notifier);

int qcom_mpam_notifier_call_chain(unsigned int client_id, unsigned long event,
				  void *data)
{
	int ret;

	if (client_id >= MPAM_CLIENT_MAX) {
		pr_err("Client id [%d] is out of range, the MAX client id = %d.\n",
		       client_id, MPAM_CLIENT_MAX);
		return -EINVAL;
	}

	if (event == MPAM_PRE_NOTIFIER)
		mutex_lock(&mpam_notify_locks[client_id]);

	ret = blocking_notifier_call_chain(&mpam_notify_heads[client_id], event,
					   data);

	if (event == MPAM_POST_NOTIFIER)
		mutex_unlock(&mpam_notify_locks[client_id]);

	return ret;
}
EXPORT_SYMBOL_GPL(qcom_mpam_notifier_call_chain);

void __init qcom_mpam_notifier_init(void)
{
	int i;

	for (i = 0; i < MPAM_CLIENT_MAX; i++) {
		BLOCKING_INIT_NOTIFIER_HEAD(&mpam_notify_heads[i]);
		mutex_init(&mpam_notify_locks[i]);
	}
}
