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
 * sahara_get_image_table - Get the image table for a given device name
 * @dev_name: The name of the device for which the image table is requested.
 *
 * This function iterates through the list of registered image table providers
 * and returns the image table for the provider matching the given device name.
 *
 * Return: A pointer to the image table if found, or NULL if no matching
 *         provider is found.
 */
const char * const *sahara_get_image_table(const char *dev_name);

/**
 * sahara_get_image_table_size - Get the size of the image table for a given
 *                               device name.
 * @dev_name: The name of the device for which the image table size is requested
 *
 * This function iterates through the list of registered image table providers
 * and returns the size of the image table for the provider matching the given
 * device name.
 *
 * Return: The size of the image table if found, or 0 if no matching provider
 *         is found or if the device name is invalid.
 */
size_t sahara_get_image_table_size(const char *dev_name);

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
 * sahara_get_fw_folder_name - Retrieve the firmware folder name for a given
 *                             device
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
char *sahara_get_fw_folder_name(const char *dev_name);

#endif // __SAHARA_IMAGE_TABLE_OPS_H__
