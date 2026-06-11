// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#define pr_fmt(fmt) "slc_mpam_monitor: " fmt

#include <linux/string.h>
#include <linux/platform_device.h>
#include <linux/cdev.h>
#include <linux/mm.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <soc/qcom/mpam.h>
#include <soc/qcom/mpam_msc.h>
#include <soc/qcom/mpam_slc.h>
#include <soc/qcom/slc_mpam_monitor.h>
#include <uapi/linux/mpam/slc_monitor.h>

#define OFFSET_IN_PAGE(start) ((uint64_t)(start) & (~PAGE_MASK))

static struct qcom_mpam_msc *slc_msc;

struct slc_mpam_drvdata {
	dev_t dev_no;
	struct cdev cdev;
	struct class *class;
	struct device *device;
};

static int find_slc_monitor_idx(void *mon_info)
{
	struct slc_monitor_info *slc_monitor = NULL;
	union qcom_slc_monitor_memory *mon_mem = NULL;
	struct qcom_slc_capability *slc_capability = NULL;
	struct slc_client_capability *slc_client_cap = NULL;
	union slc_partid_capability_def *slc_partid_cap = NULL;
	struct slc_partid_info *part_info = NULL;
	struct qcom_slc_mon_data *data = NULL;
	struct qcom_slc_mon_data_v1 *data_v1 = NULL;
	struct qcom_slc_mon_data_v2 *data_v2 = NULL;
	int client_idx = 0, part_idx = 0;
	int mon_idx = 0;

	if (!mon_info) {
		pr_err("mon_info is NULL.\n");
		return -EINVAL;
	}

	if (!slc_msc) {
		pr_err("slc_msc is NULL.\n");
		return -EINVAL;
	}

	slc_monitor = (struct slc_monitor_info *)mon_info;
	mon_mem = (union qcom_slc_monitor_memory *)slc_msc->mon_base;
	slc_capability = (struct qcom_slc_capability *)slc_msc->msc_capability;
	slc_client_cap = slc_capability->slc_client_cap;

	if (slc_monitor->type == SLC_TOTAL_FE ||
	    slc_monitor->type == SLC_TOTAL_BE)
		return 0;

	if (slc_capability->firmware_ver.firmware_version == SLC_MPAM_VERSION_0)
		data = &(mon_mem->mem_v0.data[0]);
	else if (slc_capability->firmware_ver.firmware_version ==
		 SLC_MPAM_VERSION_0_3)
		data_v1 = &(mon_mem->mem_v1.data[0]);
	else
		data_v2 = &(mon_mem->mem_v2.data[0]);

	for (client_idx = 0; client_idx < slc_capability->num_clients;
	     client_idx++) {
		slc_partid_cap = slc_client_cap->slc_partid_cap;
		for (part_idx = 0;
		     part_idx < slc_client_cap->client_info.num_part_id;
		     part_idx++) {
			if (slc_capability->firmware_ver.firmware_version ==
			    SLC_MPAM_VERSION_0) {
				part_info = &(data->part_info);
				data++;
			} else {
				if (slc_partid_cap->v1_cap.mon_support == 0) {
					slc_partid_cap++;
					continue;
				}

				if (slc_capability->firmware_ver
					    .firmware_version ==
				    SLC_MPAM_VERSION_0_3) {
					part_info = &(data_v1->part_info);
					data_v1++;
				} else if (slc_capability->firmware_ver
						   .firmware_version ==
					   SLC_MPAM_VERSION_1_0) {
					part_info = &(data_v2->part_info);
					data_v2++;
				}
			}

			if (part_info &&
			    (slc_monitor->client_id == part_info->client_id) &&
			    (slc_monitor->part_id == part_info->part_id))
				return mon_idx;

			mon_idx++;
			slc_partid_cap++;
		}

		slc_client_cap++;
	}

	return -EINVAL;
}

static int get_slc_monitor_info_v0(void *mon_info, int mon_idx)
{
	unsigned int offset = 0;
	unsigned int data_size = 0;
	struct slc_monitor_info *slc_monitor = NULL;
	struct qcom_slc_mon_data *data = NULL;
	union qcom_slc_monitor_memory *mon_mem = NULL;
	void *mon_base = NULL;
	uint32_t *match_seq_ptr = NULL;
	uint64_t *last_capture_time = NULL;

	if (!mon_info) {
		pr_err("Mon info is NULL.\n");
		return -EINVAL;
	}

	if (mon_idx < 0) {
		pr_err("Mon idx %d is invalid.\n", mon_idx);
		return -EINVAL;
	}

	if (!slc_msc) {
		pr_err("SLC msc is NULL.\n");
		return -EINVAL;
	}

	if (!get_msc_slc_res()) {
		pr_err("Device resource is NULL.\n");
		return -ENODEV;
	}

	slc_monitor = (struct slc_monitor_info *)mon_info;
	mon_mem = (union qcom_slc_monitor_memory *)slc_msc->mon_base;
	mon_base = &(mon_mem->mem_v0);
	match_seq_ptr = &(mon_mem->mem_v0.match_seq);
	last_capture_time = &(mon_mem->mem_v0.last_capture_time);

	switch (slc_monitor->type) {
	case MATCH_SEQ_STATUS:
		offset = (uint64_t)(match_seq_ptr) - (uint64_t)(mon_base);
		data_size = sizeof(*match_seq_ptr);
		break;
	case LAST_CAPTURE_TIME:
		offset = (uint64_t)(last_capture_time) - (uint64_t)(mon_base);
		data_size = sizeof(*last_capture_time);
		break;

	case NUM_CACHE_LINES:
		data = &(mon_mem->mem_v0.data[mon_idx]);
		if (data->cap_stats.cap_enabled) {
			offset =
				(uint64_t)(&(data->cap_stats.num_cache_lines)) -
				(uint64_t)(mon_base);
			data_size = sizeof(data->cap_stats.num_cache_lines);
		} else
			return -EINVAL;
		break;

	case NUM_RD_MISSES:
		data = &(mon_mem->mem_v0.data[mon_idx]);
		if (data->rd_miss_stats.miss_enabled) {
			offset = (uint64_t)(&(data->rd_miss_stats.rd_misses)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data->rd_miss_stats.rd_misses);
		} else
			return -EINVAL;
		break;

	case SLC_FE_BYTES:
	case SLC_FE_BYTES_R:
	case SLC_FE_BYTES_W:
	case SLC_BE_BYTES:
	case SLC_BE_BYTES_R:
	case SLC_BE_BYTES_W:
	case SLC_TOTAL_FE:
	case SLC_TOTAL_BE:
	default:
		pr_err("Invalid monitor type\n");
		return -ENOTTY;
	}

	offset += OFFSET_IN_PAGE(get_msc_slc_res()->start);
	slc_monitor->offset = offset;
	slc_monitor->data_size = data_size;
	pr_info("Version v0: offset = %d, data_size = %d.\n", offset,
		data_size);

	return 0;
}

static int get_slc_monitor_info_v1(void *mon_info, int mon_idx)
{
	unsigned int offset = 0;
	unsigned int data_size = 0;
	struct slc_monitor_info *slc_monitor = NULL;
	struct qcom_slc_mon_data_v1 *data_v1;
	union qcom_slc_monitor_memory *mon_mem;
	void *mon_base;
	uint32_t *match_seq_ptr;
	uint64_t *last_capture_time;

	if (!mon_info) {
		pr_err("Mon info is NULL.\n");
		return -EINVAL;
	}

	if (mon_idx < 0) {
		pr_err("Mon idx %d is invalid.\n", mon_idx);
		return -EINVAL;
	}

	if (!slc_msc) {
		pr_err("SLC msc is NULL.\n");
		return -EINVAL;
	}

	if (!get_msc_slc_res()) {
		pr_err("Device resource is NULL.\n");
		return -ENODEV;
	}

	slc_monitor = (struct slc_monitor_info *)mon_info;
	mon_mem = (union qcom_slc_monitor_memory *)slc_msc->mon_base;
	mon_base = &(mon_mem->mem_v1);
	match_seq_ptr = &(mon_mem->mem_v1.match_seq);
	last_capture_time = &(mon_mem->mem_v1.last_capture_time);

	switch (slc_monitor->type) {
	case MATCH_SEQ_STATUS:
		offset = (uint64_t)(match_seq_ptr) - (uint64_t)(mon_base);
		data_size = sizeof(*match_seq_ptr);
		break;

	case LAST_CAPTURE_TIME:
		offset = (uint64_t)(last_capture_time) - (uint64_t)(mon_base);
		data_size = sizeof(*last_capture_time);
		break;

	case NUM_CACHE_LINES:
		data_v1 = &(mon_mem->mem_v1.data[mon_idx]);
		if (data_v1->mon_enabled & (1 << cap_mon_support)) {
			offset = (uint64_t)(&(data_v1->num_cache_lines)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v1->num_cache_lines);
		} else
			return -EINVAL;
		break;

	case NUM_RD_MISSES:
		data_v1 = &(mon_mem->mem_v1.data[mon_idx]);
		if (data_v1->mon_enabled & (1 << read_miss_mon_support)) {
			offset = (uint64_t)(&(data_v1->rd_misses)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v1->rd_misses);
		} else
			return -EINVAL;
		break;

	case SLC_FE_BYTES_R:
		data_v1 = &(mon_mem->mem_v1.data[mon_idx]);
		if (data_v1->mon_enabled & (1 << fe_mon_support)) {
			offset = (uint64_t)(&(data_v1->fe_rd_bytes)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v1->fe_rd_bytes);
		} else
			return -EINVAL;
		break;

	case SLC_FE_BYTES_W:
		data_v1 = &(mon_mem->mem_v1.data[mon_idx]);
		if (data_v1->mon_enabled & (1 << fe_mon_support)) {
			offset = (uint64_t)(&(data_v1->fe_wr_bytes)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v1->fe_wr_bytes);
		} else
			return -EINVAL;
		break;

	case SLC_BE_BYTES_R:
		data_v1 = &(mon_mem->mem_v1.data[mon_idx]);
		if (data_v1->mon_enabled & (1 << be_mon_support)) {
			offset = (uint64_t)(&(data_v1->be_rd_bytes)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v1->be_rd_bytes);
		} else
			return -EINVAL;
		break;

	case SLC_BE_BYTES_W:
		data_v1 = &(mon_mem->mem_v1.data[mon_idx]);
		if (data_v1->mon_enabled & (1 << be_mon_support)) {
			offset = (uint64_t)(&(data_v1->be_wr_bytes)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v1->be_wr_bytes);
		} else
			return -EINVAL;
		break;

	case SLC_FE_BYTES:
	case SLC_BE_BYTES:
	case SLC_TOTAL_FE:
	case SLC_TOTAL_BE:
	default:
		pr_err("Invalid monitor type\n");
		return -ENOTTY;
	}

	offset += OFFSET_IN_PAGE(get_msc_slc_res()->start);
	slc_monitor->offset = offset;
	slc_monitor->data_size = data_size;
	pr_info("Version v1: offset = %d, data_size = %d.\n", offset,
		data_size);

	return 0;
}

static int get_slc_monitor_info_v2(void *mon_info, int mon_idx)
{
	unsigned int offset = 0;
	unsigned int data_size = 0;
	struct slc_monitor_info *slc_monitor = NULL;
	struct qcom_slc_mon_data_v2 *data_v2;
	union qcom_slc_monitor_memory *mon_mem;
	void *mon_base;
	uint32_t *match_seq_ptr;
	uint64_t *last_capture_time;

	if (!mon_info) {
		pr_err("Mon info is NULL.\n");
		return -EINVAL;
	}

	if (mon_idx < 0) {
		pr_err("Mon idx %d is invalid.\n", mon_idx);
		return -EINVAL;
	}

	if (!slc_msc) {
		pr_err("SLC msc is NULL.\n");
		return -EINVAL;
	}

	if (!get_msc_slc_res()) {
		pr_err("Device resource is NULL.\n");
		return -ENODEV;
	}

	slc_monitor = (struct slc_monitor_info *)mon_info;
	mon_mem = (union qcom_slc_monitor_memory *)slc_msc->mon_base;
	mon_base = &(mon_mem->mem_v2);
	match_seq_ptr = &(mon_mem->mem_v2.match_seq);
	last_capture_time = &(mon_mem->mem_v2.last_capture_time);

	switch (slc_monitor->type) {
	case MATCH_SEQ_STATUS:
		offset = (uint64_t)(match_seq_ptr) - (uint64_t)(mon_base);
		data_size = sizeof(*match_seq_ptr);
		break;
	case LAST_CAPTURE_TIME:
		offset = (uint64_t)(last_capture_time) - (uint64_t)(mon_base);
		data_size = sizeof(*last_capture_time);
		break;

	case NUM_CACHE_LINES:
		data_v2 = &(mon_mem->mem_v2.data[mon_idx]);
		if (data_v2->mon_enabled & (1 << cap_mon_support)) {
			offset = (uint64_t)(&(data_v2->num_cache_lines)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v2->num_cache_lines);
		} else
			return -EINVAL;
		break;

	case NUM_RD_MISSES:
		data_v2 = &(mon_mem->mem_v2.data[mon_idx]);
		if (data_v2->mon_enabled & (1 << read_miss_mon_support)) {
			offset = (uint64_t)(&(data_v2->rd_misses)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v2->rd_misses);
		} else
			return -EINVAL;
		break;

	case SLC_FE_BYTES:
	case SLC_TOTAL_FE:
		data_v2 = &(mon_mem->mem_v2.data[mon_idx]);
		if (data_v2->mon_enabled & (1 << fe_mon_support)) {
			offset = (uint64_t)(&(data_v2->fe_bytes)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v2->fe_bytes);
		} else
			return -EINVAL;
		break;

	case SLC_BE_BYTES:
	case SLC_TOTAL_BE:
		data_v2 = &(mon_mem->mem_v2.data[mon_idx]);
		if (data_v2->mon_enabled & (1 << be_mon_support)) {
			offset = (uint64_t)(&(data_v2->be_bytes)) -
				 (uint64_t)(mon_base);
			data_size = sizeof(data_v2->be_bytes);
		} else
			return -EINVAL;
		break;

	case SLC_FE_BYTES_R:
	case SLC_FE_BYTES_W:
	case SLC_BE_BYTES_R:
	case SLC_BE_BYTES_W:
	default:
		pr_err("Invalid monitor type\n");
		return -ENOTTY;
	}

	offset += OFFSET_IN_PAGE(get_msc_slc_res()->start);
	slc_monitor->offset = offset;
	slc_monitor->data_size = data_size;
	pr_info("Version v2: offset = %d, data_size = %d.\n", offset,
		data_size);

	return 0;
}

int get_slc_monitor_info(void *mon_info, int mon_idx)
{
	int ret = 0;
	struct slc_monitor_info *slc_monitor = NULL;
	struct qcom_slc_capability *slc_capability = NULL;

	if (!mon_info) {
		pr_err("Mon info is NULL.\n");
		return -EINVAL;
	}

	if (mon_idx < 0) {
		pr_err("Mon idx %d is invalid.\n", mon_idx);
		return -EINVAL;
	}

	if (!slc_msc) {
		pr_err("SLC msc is NULL.\n");
		return -EINVAL;
	}

	slc_monitor = (struct slc_monitor_info *)mon_info;
	slc_capability = (struct qcom_slc_capability *)slc_msc->msc_capability;

	switch (slc_capability->firmware_ver.firmware_version) {
	case SLC_MPAM_VERSION_0:
		ret = get_slc_monitor_info_v0(slc_monitor, mon_idx);
		if (ret != 0)
			return ret;
		break;

	case SLC_MPAM_VERSION_0_3:
		ret = get_slc_monitor_info_v1(slc_monitor, mon_idx);
		if (ret != 0)
			return ret;
		break;

	case SLC_MPAM_VERSION_1_0:
		if ((slc_monitor->type == SLC_TOTAL_FE) ||
		    (slc_monitor->type == SLC_TOTAL_BE)) {
			mon_idx = slc_capability->num_partids;
		}

		ret = get_slc_monitor_info_v2(slc_monitor, mon_idx);
		if (ret != 0)
			return ret;
		break;

	default:
		pr_err("Invalid SLC monitor version.\n");
		return -ENOTTY;
	}

	return 0;
}

static int slc_mpam_open(struct inode *inode, struct file *file)
{
	struct qcom_mpam_msc *qcom_msc = qcom_msc_lookup(SLC);

	if (!get_msc_slc_res()) {
		pr_err("Device resource is NULL, open failed.\n");
		return -ENODEV;
	}

	if ((qcom_msc == NULL) || (qcom_msc->msc_capability == NULL) ||
	    (qcom_msc->mpam_available & MPAM_AVAILABLE) != MPAM_AVAILABLE)
		return -EINVAL;

	slc_msc = qcom_msc;

	return 0;
}

static int slc_mpam_mmap(struct file *filp, struct vm_area_struct *vma)
{
	unsigned long vma_size = (unsigned long)(vma->vm_end - vma->vm_start);

	if (vma_size > PAGE_ALIGN(resource_size(get_msc_slc_res())))
		return -EINVAL;

	/* Write operation not permitted */
	if (vma->vm_flags & (VM_WRITE | VM_MAYWRITE))
		return -EPERM;

	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	vm_flags_set(vma, VM_IO | VM_DONTEXPAND | VM_DONTDUMP);

	return vm_iomap_memory(vma, get_msc_slc_res()->start, vma_size);
}

static long slc_mpam_ioctl(struct file *file, unsigned int cmd,
			   unsigned long arg)
{
	int ret = 0;
	void __user *argp = (void __user *)arg;

	if (!argp)
		return -EFAULT;

	switch (cmd) {
	case GET_SLC_MPAM_MSC_OFFSET: {
		struct slc_monitor_info slc_monitor;
		int mon_idx = 0;

		if (copy_from_user(&slc_monitor, argp,
				   sizeof(struct slc_monitor_info)))
			return -EFAULT;

		pr_info("slc_monitor type = %d, client id = %d, partid = %d.\n",
			slc_monitor.type, slc_monitor.client_id,
			slc_monitor.part_id);

		mon_idx = find_slc_monitor_idx(&slc_monitor);
		if (mon_idx < 0) {
			pr_err("Invalid monitor index.\n");
			return mon_idx;
		}

		ret = get_slc_monitor_info(&slc_monitor, mon_idx);
		if (ret < 0)
			return ret;

		if (copy_to_user(argp, &slc_monitor,
				 sizeof(struct slc_monitor_info)))
			return -EFAULT;

		break;
	}

	default:
		return -ENOTTY;
	}

	return 0;
}

static const struct file_operations slc_mpam_fops = {
	.owner = THIS_MODULE,
	.open = slc_mpam_open,
	.mmap = slc_mpam_mmap,
	.unlocked_ioctl = slc_mpam_ioctl,
};

int slc_mpam_cdev_init(struct platform_device *pdev)
{
	struct slc_mpam_drvdata *drvdata;
	int ret;

	if (!get_msc_slc_res())
		return -ENODEV;

	drvdata = devm_kzalloc(&pdev->dev, sizeof(struct slc_mpam_drvdata),
			       GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	ret = alloc_chrdev_region(&drvdata->dev_no, 0, 1, DEVICE_NAME);
	if (ret)
		return ret;

	cdev_init(&drvdata->cdev, &slc_mpam_fops);
	ret = cdev_add(&drvdata->cdev, drvdata->dev_no, 1);
	if (ret)
		goto err_unregister;

	drvdata->class = class_create(DEVICE_NAME);
	if (IS_ERR_OR_NULL(drvdata->class)) {
		ret = PTR_ERR(drvdata->class);
		goto err_cdev_del;
	}

	drvdata->device = device_create(drvdata->class, &pdev->dev,
					drvdata->dev_no, NULL, "%s",
					DEVICE_NAME);
	if (IS_ERR(drvdata->device)) {
		ret = PTR_ERR(drvdata->device);
		dev_err(&pdev->dev, "device_create failed: %d\n", ret);
		goto err_class_destroy;
	}

	platform_set_drvdata(pdev, drvdata);

	return 0;

err_class_destroy:
	class_destroy(drvdata->class);
err_cdev_del:
	cdev_del(&drvdata->cdev);
err_unregister:
	unregister_chrdev_region(drvdata->dev_no, 1);
	return ret;
}

int slc_mpam_cdev_remove(struct platform_device *pdev)
{
	struct slc_mpam_drvdata *drvdata = platform_get_drvdata(pdev);

	if (!drvdata)
		return 0;

	device_destroy(drvdata->class, drvdata->dev_no);
	class_destroy(drvdata->class);
	cdev_del(&drvdata->cdev);
	unregister_chrdev_region(drvdata->dev_no, 1);

	return 0;
}
