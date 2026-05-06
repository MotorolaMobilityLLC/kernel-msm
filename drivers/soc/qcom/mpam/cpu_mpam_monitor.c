// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#define pr_fmt(fmt) "cpu_mpam_monitor: " fmt

#include <linux/io.h>
#include <linux/limits.h>
#include <linux/of.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/cdev.h>
#include <linux/mm.h>
#include <soc/qcom/mpam.h>
#include <soc/qcom/cpu_mpam.h>
#include <soc/qcom/cpu_mpam_monitor.h>
#include <uapi/linux/mpam/cpu_monitor.h>

#define OFFSET_IN_PAGE(start) ((uint64_t)(start) & (~PAGE_MASK))

static int cpu_msc_cnt;
static struct monitors_value *cpu_mon_base;

struct msc_dev {
	int id;
	char name[32];
	struct device *dev;
};

struct cpu_mpam_drvdata {
	int cnt;
	int dev_base;
	dev_t dev_no;
	struct cdev cdev;
	struct class *class;
	struct msc_dev *devs;
};

int get_cpu_monitor_info(void *mon_info, int msc_id)
{
	int monitor_id = 0;
	unsigned int offset = 0;
	unsigned int data_size = 0;
	struct monitors_value *mon_base = NULL;
	struct cpu_monitor_info *cpu_monitor = NULL;

	if (!mon_info) {
		pr_err("mon_info is NULL\n");
		return -EINVAL;
	}

	if (msc_id < 0 || msc_id >= cpu_msc_cnt) {
		pr_err("msc_id %d is invalid\n", msc_id);
		return -EINVAL;
	}

	if (!cpu_mon_base || !get_cpu_mpam_res()) {
		pr_err("Device resource is NULL.\n");
		return -ENODEV;
	}

	mon_base = cpu_mon_base;
	cpu_monitor = (struct cpu_monitor_info *)mon_info;

	monitor_id = cpu_mpam_find_monitor_by_part_id(cpu_monitor->part_id);
	if (monitor_id < 0) {
		pr_err("get monitor_id from %d failed.\n",
		       cpu_monitor->part_id);
		return -EFAULT;
	}

	switch (cpu_monitor->type) {
	case CAPTURE_STATUS:
		offset = (uint64_t)(&mon_base[msc_id]) - (uint64_t)(mon_base);
		data_size = sizeof(mon_base[msc_id].capture_status);
		break;
	case LAST_CAPTURE_TIME:
		offset = (uint64_t)(&mon_base[msc_id].last_capture_time) -
			 (uint64_t)(mon_base);
		data_size = sizeof(mon_base[msc_id].last_capture_time);
		break;
	case CSU_MON:
		offset =
			(uint64_t)(&mon_base[msc_id].csu_mon_value[monitor_id]) -
			(uint64_t)(mon_base);
		data_size = sizeof(mon_base[msc_id].csu_mon_value[0]);
		break;
	case MBW_MON:
		offset =
			(uint64_t)(&mon_base[msc_id].mbw_mon_value[monitor_id]) -
			(uint64_t)(mon_base);
		data_size = sizeof(mon_base[msc_id].mbw_mon_value[0]);
		break;

	default:
		pr_err("Invalid monitor type.\n");
		return -ENOTTY;
	}

	offset += OFFSET_IN_PAGE(get_cpu_mpam_res()->start);

	cpu_monitor->offset = offset;
	cpu_monitor->data_size = data_size;

	return 0;
}

static int cpu_mpam_open(struct inode *inode, struct file *filp)
{
	struct cpu_mpam_drvdata *drvdata;
	int id;

	if (!get_cpu_mpam_res()) {
		pr_err("Device resource is NULL, open failed.\n");
		return -ENODEV;
	}

	drvdata = container_of(inode->i_cdev, struct cpu_mpam_drvdata, cdev);
	if (!drvdata || !drvdata->devs) {
		pr_err("Invalid driver data\n");
		return -ENODEV;
	}

	id = iminor(inode) - MINOR(drvdata->dev_no);
	if (id < 0 || id >= drvdata->cnt)
		return -EINVAL;

	filp->private_data = &drvdata->devs[id];

	return 0;
}

static int cpu_mpam_mmap(struct file *filp, struct vm_area_struct *vma)
{
	unsigned long vma_size = (unsigned long)(vma->vm_end - vma->vm_start);

	if (vma_size > PAGE_ALIGN(resource_size(get_cpu_mpam_res())))
		return -EINVAL;

	/* Write operation not permitted */
	if (vma->vm_flags & (VM_WRITE | VM_MAYWRITE))
		return -EPERM;

	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	vm_flags_set(vma, VM_IO | VM_DONTEXPAND | VM_DONTDUMP);
	return vm_iomap_memory(vma, get_cpu_mpam_res()->start, vma_size);
}

static long cpu_mpam_ioctl(struct file *filp, unsigned int cmd,
			   unsigned long arg)
{
	int ret = 0;
	void __user *argp = (void __user *)arg;
	struct msc_dev *mdev = filp->private_data;

	if (!argp)
		return -EFAULT;

	switch (cmd) {
	case GET_CPU_MPAM_MSC_OFFSET: {
		int msc_id = mdev->id;
		struct cpu_monitor_info cpu_monitor;

		if (msc_id >= cpu_msc_cnt || msc_id < 0)
			return -EINVAL;

		if (copy_from_user(&cpu_monitor, argp,
				   sizeof(struct cpu_monitor_info)))
			return -EFAULT;

		pr_info("cpu_monitor_info type = %d, partid = %d\n",
			cpu_monitor.type, cpu_monitor.part_id);

		ret = get_cpu_monitor_info(&cpu_monitor, msc_id);
		if (ret)
			return ret;

		if (copy_to_user(argp, &cpu_monitor,
				 sizeof(struct cpu_monitor_info)))
			return -EFAULT;

		break;
	}

	default:
		return -ENOTTY;
	}

	return ret;
}

static const struct file_operations cpu_mpam_fops = {
	.owner = THIS_MODULE,
	.open = cpu_mpam_open,
	.mmap = cpu_mpam_mmap,
	.unlocked_ioctl = cpu_mpam_ioctl,
};

int cpu_mpam_cdev_init(struct platform_device *pdev, int mpam_msc_cnt,
		       struct monitors_value *mpam_mon_base)
{
	struct cpu_mpam_drvdata *drvdata;
	int ret, i;
	dev_t devt;

	cpu_msc_cnt = mpam_msc_cnt;
	cpu_mon_base = mpam_mon_base;

	drvdata = devm_kzalloc(&pdev->dev, sizeof(struct cpu_mpam_drvdata),
			       GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	drvdata->dev_base = 0;
	drvdata->cnt = mpam_msc_cnt;
	drvdata->devs = devm_kcalloc(&pdev->dev, drvdata->cnt,
				     sizeof(struct msc_dev), GFP_KERNEL);
	if (!drvdata->devs)
		return -ENOMEM;

	ret = alloc_chrdev_region(&drvdata->dev_no, drvdata->dev_base,
				  drvdata->cnt, DEVICE_NAME);
	if (ret)
		return ret;

	cdev_init(&drvdata->cdev, &cpu_mpam_fops);
	ret = cdev_add(&drvdata->cdev, drvdata->dev_no, drvdata->cnt);
	if (ret)
		goto err_unregister;

	drvdata->class = class_create(DEVICE_NAME);
	if (IS_ERR_OR_NULL(drvdata->class)) {
		ret = PTR_ERR(drvdata->class);
		goto err_cdev;
	}

	for (i = 0; i < drvdata->cnt; i++) {
		struct msc_dev *mdev = &drvdata->devs[i];

		mdev->id = i;
		snprintf(mdev->name, sizeof(mdev->name), "%s_%d", DEVICE_NAME,
			 i);

		devt = MKDEV(MAJOR(drvdata->dev_no),
			     MINOR(drvdata->dev_no) + i);

		mdev->dev = device_create(drvdata->class, &pdev->dev, devt,
					  NULL, "%s_%d", DEVICE_NAME, i);
		if (IS_ERR(mdev->dev)) {
			ret = PTR_ERR(mdev->dev);
			goto err_devices;
		}
	}

	platform_set_drvdata(pdev, drvdata);

	return 0;

err_devices:
	while (--i >= 0) {
		devt = MKDEV(MAJOR(drvdata->dev_no),
			     MINOR(drvdata->dev_no) + i);
		device_destroy(drvdata->class, devt);
	}
	class_destroy(drvdata->class);
err_cdev:
	cdev_del(&drvdata->cdev);
err_unregister:
	unregister_chrdev_region(drvdata->dev_no, drvdata->cnt);
	return ret;
}

int cpu_mpam_cdev_remove(struct platform_device *pdev)
{
	struct cpu_mpam_drvdata *drvdata = platform_get_drvdata(pdev);
	int i;
	dev_t devt;

	if (!drvdata)
		return 0;

	for (i = 0; i < drvdata->cnt; i++) {
		devt = MKDEV(MAJOR(drvdata->dev_no),
			     MINOR(drvdata->dev_no) + i);
		device_destroy(drvdata->class, devt);
	}

	class_destroy(drvdata->class);
	cdev_del(&drvdata->cdev);
	unregister_chrdev_region(drvdata->dev_no, drvdata->cnt);

	return 0;
}
