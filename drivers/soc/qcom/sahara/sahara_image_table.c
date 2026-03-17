// SPDX-License-Identifier: GPL-2.0-only

/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#include <linux/device.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/sahara_image_table_ops.h>

struct sahara_image_table_context {
	struct list_head provider_list;
	/* Protects access to provider_list and related operations */
	struct mutex provider_mutex;
};

static struct sahara_image_table_context sahara_img_ctx = {
	.provider_list = LIST_HEAD_INIT(sahara_img_ctx.provider_list),
	.provider_mutex = __MUTEX_INITIALIZER(sahara_img_ctx.provider_mutex),
};

/**
 * sahara_register_image_table_provider - Register an image table provider.
 * @provider: Pointer to the sahara_image_table_provider structure to be
 *		registered.
 *
 * This function validates the provided sahara_image_table_provider structure
 * and adds it to the global list of image table providers. The list is
 * protected by a mutex to ensure thread-safe operations.
 *
 * Return: 0 on success, -EINVAL if the provider or its required fields are
 *		invalid.
 */
int sahara_register_image_table_provider(struct sahara_image_table_provider
					  *provider)
{
	/* Validate the provider and its required fields */
	if (!provider || !provider->image_table || !provider->dev_name)
		return -EINVAL;

	/* Acquire the mutex before modifying the list */
	mutex_lock(&sahara_img_ctx.provider_mutex);

	/* Add the provider to the list */
	list_add(&provider->list, &sahara_img_ctx.provider_list);

	/* Release the mutex after modification */
	mutex_unlock(&sahara_img_ctx.provider_mutex);

	return 0;
}
EXPORT_SYMBOL_GPL(sahara_register_image_table_provider);

/**
 * sahara_get_image_table_provider - Get the image table provider for
 *				a given device name
 * @dev_name: The name of the device for which the image table is requested.
 *
 * This function iterates through the list of registered image table providers
 * and returns the image table provider for the device dev_name
 *
 * Return: A pointer to the image table provider if found, or NULL if no matching
 *		provider is found.
 */
const struct sahara_image_table_provider *sahara_get_image_table_provider(const char *dev_name)
{
	const struct sahara_image_table_provider *provider = NULL;
	const struct sahara_image_table_provider *retval = NULL;

	/* Validate the device name */
	if (!dev_name) {
		pr_debug("sahara: Invalid argument - dev_name must not be NULL\n");
		return NULL;
	}

	/* Iterate through the list to find the matching provider */
	mutex_lock(&sahara_img_ctx.provider_mutex);
	list_for_each_entry(provider, &sahara_img_ctx.provider_list, list) {
		if (strcmp(provider->dev_name, dev_name) == 0) {
			retval = provider;
			break;
		}
	}
	mutex_unlock(&sahara_img_ctx.provider_mutex);

	return retval;
}
EXPORT_SYMBOL_GPL(sahara_get_image_table_provider);

/**
 * sahara_unregister_image_table_provider - Unregister an image table provider.
 * @provider: Pointer to the sahara_image_table_provider structure to be
 *		unregistered
 *
 * This function validates the provided sahara_image_table_provider structure
 * and removes it from the global list of image table providers. The list is
 * protected by a mutex to ensure thread-safe operations.
 *
 * Return: 0 on success, -EINVAL if the provider is invalid.
 */
int sahara_unregister_image_table_provider(struct sahara_image_table_provider
						*provider)
{
	/* Validate the provider */
	if (!provider)
		return -EINVAL;

	/* Acquire the mutex before modifying the list */
	mutex_lock(&sahara_img_ctx.provider_mutex);

	/* Remove the provider from the list */
	if (!list_empty(&provider->list))
		list_del_init(&provider->list);

	/* Release the mutex after modification */
	mutex_unlock(&sahara_img_ctx.provider_mutex);

	return 0;
}
EXPORT_SYMBOL_GPL(sahara_unregister_image_table_provider);
