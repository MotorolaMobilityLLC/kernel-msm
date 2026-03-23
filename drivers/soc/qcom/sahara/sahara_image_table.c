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
 * sahara_get_image_table - Get the image table for a given device name
 * @dev_name: The name of the device for which the image table is requested.
 *
 * This function iterates through the list of registered image table providers
 * and returns the image table for the provider matching the given device name.
 *
 * Return: A pointer to the image table if found, or NULL if no matching
 *		provider is found.
 */
const char * const *sahara_get_image_table(const char *dev_name)
{
	struct sahara_image_table_provider *provider;
	const char * const *result = NULL;

	/* Validate the device name */
	if (!dev_name) {
		pr_debug("sahara: Invalid argument - dev_name must not be NULL\n");
		return NULL;
	}

	/* Iterate through the list to find the matching provider */
	mutex_lock(&sahara_img_ctx.provider_mutex);
	list_for_each_entry(provider, &sahara_img_ctx.provider_list, list) {
		if (strcmp(provider->dev_name, dev_name) == 0) {
			result = provider->image_table;
			break;
		}
	}
	mutex_unlock(&sahara_img_ctx.provider_mutex);

	return result;
}
EXPORT_SYMBOL_GPL(sahara_get_image_table);

/**
 * sahara_get_image_table_size - Get the size of the image table for a given
 *				device name.
 * @dev_name: The name of the device for which the image table size is requested
 *
 * This function iterates through the list of registered image table providers
 * and returns the size of the image table for the provider matching the given
 * device name.
 *
 * Return: The size of the image table if found, or 0 if no matching provider
 *         is found or if the device name is invalid.
 */
size_t sahara_get_image_table_size(const char *dev_name)
{
	struct sahara_image_table_provider *provider;
	size_t size = 0;


	/* Validate the dev name */
	if (!dev_name) {
		pr_debug("sahara: Invalid argument - dev_name must not be NULL\n");
		return size;
	}

	/* Iterate through the list to find the matching provider */
	mutex_lock(&sahara_img_ctx.provider_mutex);
	list_for_each_entry(provider, &sahara_img_ctx.provider_list, list) {
		if (strcmp(provider->dev_name, dev_name) == 0) {
			size = provider->image_table_size;
			break;
		}
	}
	mutex_unlock(&sahara_img_ctx.provider_mutex);

	return size;
}
EXPORT_SYMBOL_GPL(sahara_get_image_table_size);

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

/**
 * sahara_get_fw_folder_name - Retrieve the firmware folder name for a given
 *				device
 * @dev_name: Name of the device for which the firmware folder name is requested
 *
 * This function searches through the list of Sahara image table providers to
 * find the provider matching the given device name. If a matching provider is
 * found, the firmware folder name associated with that provider is returned.
 * If the device name is invalid or no matching provider is found, the function
 * returns NULL.
 *
 * Return: Firmware folder name if found, otherwise NULL.
 */
char *sahara_get_fw_folder_name(const char *dev_name)
{
	struct sahara_image_table_provider *provider;
	char *folder_name = NULL;


	/* Validate the device name */
	if (!dev_name) {
		pr_debug("sahara: Invalid argument - dev_name must not be NULL\n");
		return folder_name;
	}

	/* Iterate through the list to find the matching provider */
	mutex_lock(&sahara_img_ctx.provider_mutex);
	list_for_each_entry(provider, &sahara_img_ctx.provider_list, list) {
		if (strcmp(provider->dev_name, dev_name) == 0) {
			folder_name = provider->fw_folder_name;
			break;
		}
	}
	mutex_unlock(&sahara_img_ctx.provider_mutex);

	return folder_name;
}
EXPORT_SYMBOL_GPL(sahara_get_fw_folder_name);
