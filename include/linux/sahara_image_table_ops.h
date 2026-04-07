/* SPDX-License-Identifier: GPL-2.0-only */

/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#ifndef __SAHARA_IMAGE_TABLE_OPS_H__
#define __SAHARA_IMAGE_TABLE_OPS_H__

#include <linux/list.h>

/**
 * struct sahara_image_table_provider - Structure representing an image table
 *					provider.
 * @image_table: Pointer to the image table
 * @image_table_size: Size of the image table
 * @dev_name: Device name to identify the provider
 * @fw_folder_name: Name of the folder where the image binaries exist.
 * @list: List head for linking providers in a list
 *
 * This structure is used to represent an image table provider in the Sahara
 * driver. It contains a pointer to the image table, the size of the image
 * table, the device name for identifying the provider, and a list head for
 * linking providers in a linked list.
 */
struct sahara_image_table_provider {
	const char * const *image_table;
	size_t image_table_size;
	const char *dev_name;
	char *fw_folder_name;
	struct list_head list;
	bool non_streaming;
};

/**
 * sahara_register_image_table_provider - Register an image table provider.
 * @provider: Pointer to the sahara_image_table_provider structure to be
 *            registered.
 *
 * This function validates the provided sahara_image_table_provider structure
 * and adds it to the global list of image table providers. The list is
 * protected by a mutex to ensure thread-safe operations.
 *
 * Return: 0 on success, -EINVAL if the provider or its required fields are
 *         invalid.
 */
int sahara_register_image_table_provider(struct sahara_image_table_provider
					  *provider);

/**
 * sahara_unregister_image_table_provider - Unregister an image table provider.
 * @provider: Pointer to the sahara_image_table_provider structure to be
 *            unregistered
 *
 * This function validates the provided sahara_image_table_provider structure
 * and removes it from the global list of image table providers. The list is
 * protected by a mutex to ensure thread-safe operations.
 *
 * Return: 0 on success, -EINVAL if the provider is invalid.
 */
int sahara_unregister_image_table_provider(struct sahara_image_table_provider
						*provider);


/**
 * sahara_get_image_table_provider - Get the image table provider for
 *					a given device name
 * @dev_name: The name of the device for which the image table is requested.
 *
 * This function iterates through the list of registered image table providers
 * and returns the image table provider for the device dev_name
 *
 * Return: A pointer to the image table provider if found, or NULL if no matching
 *		provider is found.
 */
const struct sahara_image_table_provider *sahara_get_image_table_provider(const char *dev_name);

#endif // __SAHARA_IMAGE_TABLE_OPS_H__
