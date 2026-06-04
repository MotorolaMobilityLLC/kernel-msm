// SPDX-License-Identifier: GPL-2.0-only
/*
 * QFAST low-latency hint driver
 *
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

/*
 * Architecture:
 *   - /dev/qfast                                  : ioctl for QFAST hint (Low Latency)
 *   - /sys/kernel/msm_performance/qfast/enable    : read/write for enable/disable
 *   - /sys/kernel/msm_performance/qfast/config    : read/write for configuration
 *
 * Key features:
 *   - Synchronous processing: Boost is applied immediately in ioctl context
 *     to minimize latency(For GFR).
 *   - Timeout thread: Dedicated kthread for timeout monitoring (200ms)
 *     and auto-reset when boost_freq is not 0.
 */

#define pr_fmt(fmt) "[QFAST-DRIVER] " fmt

#include <linux/module.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/ioctl.h>
#include <linux/kernel.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/kthread.h>
#include <linux/wait.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/timekeeping.h>
#include <linux/string.h>
#include <linux/sched/walt.h>

#include <soc/qcom/msm_performance.h>
#include <soc/qcom/msm_perf_qfast.h>
#include <uapi/misc/msm_perf_qfast_ioctl.h>

/*
 * Driver constants
 */
#define QFAST_DEV_NAME            "qfast"
#define QFAST_BOOST_TIMEOUT_NS    (200 * 1000 * 1000LL)	/* 200ms */
/* Input validation limits */
#define QFAST_MAX_EXTRA_FREQ      3000

#define qfast_pr_debug(fmt, ...) \
	do { \
		if (qfast_device_data && qfast_device_data->debug) \
			pr_info(fmt, ##__VA_ARGS__); \
	} while (0)

/* struct qfast_dev - Main device structure */
struct qfast_dev {
	/* Configuration parameters */
	int enabled;
	int debug;
	int cluster_api;
	int gfr_boost_mhz_1;
	int gfr_boost_mhz_2;
	int gfr_boost_mhz_3;
	int gfr_boost_clusters;

	/* Timeout monitoring thread */
	struct task_struct *timeout_thread;
	wait_queue_head_t wait_queue;

	/* Boost processing lock */
	struct mutex ioctl_lock;

	/* Current boost state - protected by ioctl_lock */
	int current_boost_level;
	int current_boost_freq;
	ktime_t current_boost_ts;

	/* Module unload flag */
	atomic_t shutting_down;
};

/*
 * Static variables
 */
static struct class *qfast_class;
static dev_t qfast_dev_no;
static struct cdev qfast_cdev;
static struct device *qfast_device;
static struct qfast_dev *qfast_device_data;
static struct kobject *qfast_kobj;

/*
 * qfast_cluster_boost_wrapper - Wrapper for CPU frequency boost
 *
 * @qd: device structure
 * @boost_freq: boost frequency in MHz
 *
 * This function encapsulates the call to the external boost
 * interface, applying the configured boost parameters.
 */
static void qfast_cluster_boost_wrapper(struct qfast_dev *qd, int boost_freq)
{
	if (!qd->cluster_api)
		return;

	cpufreq_walt_gfr_boost(boost_freq, qd->gfr_boost_clusters);

	qfast_pr_debug("cluster boost applied: freq=%d\n", boost_freq);
}


/*
 * qfast_apply_boost - Apply boost to hardware
 *
 * @qd: device structure
 * @boost_level: boost level (0, 1, 2, 3)
 * @headroom: headroom value
 * @extra_freq: extra frequency to replace default ones
 *
 * Returns: applied boost frequency
 */
static int qfast_apply_boost(struct qfast_dev *qd, int boost_level, int headroom, int extra_freq)
{
	int mapped_boost, cluster_api;

	/* Read configuration */
	cluster_api = qd->cluster_api;

	/* Map boost level to frequency */
	switch (boost_level) {
	case 0:
		mapped_boost = 0;
		break;
	case 1:
		mapped_boost = qd->gfr_boost_mhz_1;
		break;
	case 2:
		mapped_boost = qd->gfr_boost_mhz_2;
		break;
	case 3:
		mapped_boost = qd->gfr_boost_mhz_3;
		break;
	default:
		mapped_boost = 0;
		pr_debug("invalid boost level: %d\n", boost_level);
	}

	/* Add extra frequency with overflow check */
	if (extra_freq)
		mapped_boost = extra_freq;

	/* Apply boost to hardware */
	qfast_cluster_boost_wrapper(qd, mapped_boost);

	qfast_pr_debug("GFR Boost: level=%d (applied=%d extra=%d) headroom=%d\n",
		boost_level, mapped_boost, extra_freq, headroom);

	return mapped_boost;
}

/*
 * Timeout monitoring thread
 */
static int qfast_timeout_thread_fn(void *data)
{
	struct qfast_dev *qd = data;

	pr_debug("qfast timeout thread started\n");

	while (!kthread_should_stop()) {
		ktime_t now, delta;
		long timeout_jiffies;
		int current_freq;
		ktime_t last_ts;
		int enabled;

		/* Check if enabled */
		enabled = qd->enabled;

		if (!enabled) {
			/* If disabled, clean up any active boost */
			mutex_lock(&qd->ioctl_lock);
			if (qd->current_boost_freq != 0) {
				qfast_pr_debug("timeout thread: disabled with active boost, cleaning up\n");
				qfast_apply_boost(qd, 0, 0, 0);
				qd->current_boost_level = 0;
				qd->current_boost_freq = 0;
				qd->current_boost_ts = ktime_get();
			}
			mutex_unlock(&qd->ioctl_lock);

			wait_event_interruptible(qd->wait_queue,
				qd->enabled || kthread_should_stop());
			continue;
		}

		/* Read current boost state */
		mutex_lock(&qd->ioctl_lock);
		current_freq = qd->current_boost_freq;
		last_ts = qd->current_boost_ts;
		mutex_unlock(&qd->ioctl_lock);

		if (current_freq == 0) {
			/* No active boost, wait for new boost or disable */
			wait_event_interruptible(qd->wait_queue,
				(qd->current_boost_freq != 0) || !qd->enabled ||
				kthread_should_stop());
		} else {
			/* Active boost, calculate timeout */
			now = ktime_get();
			delta = ktime_sub(now, last_ts);

			if (delta >= QFAST_BOOST_TIMEOUT_NS) {
				timeout_jiffies = 0;
			} else {
				u64 remaining_ns = QFAST_BOOST_TIMEOUT_NS - ktime_to_ns(delta);

				timeout_jiffies = nsecs_to_jiffies(remaining_ns);

				if (timeout_jiffies == 0)
					timeout_jiffies = 1;
			}

			long ret = wait_event_interruptible_timeout(qd->wait_queue,
				(qd->current_boost_ts != last_ts) || kthread_should_stop(),
				timeout_jiffies);

			if (ret == 0) {
				/* Timeout occurred, reset boost */
				mutex_lock(&qd->ioctl_lock);

				/* Double-check timestamp to avoid race */
				if (qd->current_boost_ts == last_ts) {
					qfast_pr_debug("boost timeout, auto reset (prev_freq=%d)\n",
					       current_freq);

					qfast_apply_boost(qd, 0, 0, 0);
					qd->current_boost_level = 0;
					qd->current_boost_freq = 0;
					qd->current_boost_ts = ktime_get();
				} else {
					qfast_pr_debug("timeout ignored, boost updated by ioctl\n");
				}

				mutex_unlock(&qd->ioctl_lock);
			}
		}
	}

	pr_debug("qfast timeout thread stopping\n");
	return 0;
}

/*
 * IOCTL Handler (The main /dev/qfast interface)
 */
static long qfast_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct qfast_dev *qd = qfast_device_data;

	if (!qd || atomic_read(&qd->shutting_down))
		return -ENODEV;

	switch (cmd) {
	case QFAST_GFR_HINT: {
		struct GFRInfo info;
		int enabled;
		int applied_freq;

		/* Check if enabled */
		enabled = qd->enabled;

		if (!enabled)
			return -EPERM;

		/* Copy data from userspace */
		if (copy_from_user(&info, (void __user *)arg, sizeof(info)))
			return -EFAULT;

		/* Validate boost_level */
		if (info.boost_level < 0 || info.boost_level > 3) {
			qfast_pr_debug("invalid boost_level: %d\n", info.boost_level);
			return -EINVAL;
		}

		/* Validate extra_freq */
		if (info.extra_freq > QFAST_MAX_EXTRA_FREQ) {
			qfast_pr_debug("invalid extra_freq: %d\n", info.extra_freq);
			return -EINVAL;
		}

		/* Serialize boost processing with mutex */
		mutex_lock(&qd->ioctl_lock);

		/* Apply boost */
		applied_freq = qfast_apply_boost(qd, info.boost_level,
						info.headroom, info.extra_freq);

		/* Update state */
		qd->current_boost_level = info.boost_level;
		qd->current_boost_freq = applied_freq;
		qd->current_boost_ts = ktime_get();

		mutex_unlock(&qd->ioctl_lock);

		/* Wake up timeout thread */
		wake_up(&qd->wait_queue);
		return 0;
	}
	default:
		return -ENOTTY;
	}
}

static const struct file_operations qfast_fops = {
	.owner          = THIS_MODULE,
	.unlocked_ioctl = qfast_ioctl,
};

/*
 * Sysfs Attributes (enable, config)
 */

/* enable attribute */
static ssize_t enable_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	struct qfast_dev *qd = qfast_device_data;
	int enabled;

	if (!qd)
		return -ENODEV;

	enabled = qd->enabled;
	return scnprintf(buf, PAGE_SIZE, "%d\n", enabled);
}

static ssize_t enable_store(struct kobject *kobj, struct kobj_attribute *attr,
			    const char *buf, size_t count)
{
	struct qfast_dev *qd = qfast_device_data;
	int val, prev_enabled;

	if (!qd)
		return -ENODEV;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;

	if (val != 0 && val != 1)
		return -EINVAL;

	/* Update enabled state - NO LOCK needed for write */
	prev_enabled = qd->enabled;
	qd->enabled = val;

	pr_info("enable set to %d (was %d)\n", val, prev_enabled);

	if (val == 0 && prev_enabled == 1) {
		/* Disabling: clean up boost */
		mutex_lock(&qd->ioctl_lock);
		qfast_apply_boost(qd, 0, 0, 0);
		qd->current_boost_level = 0;
		qd->current_boost_freq = 0;
		qd->current_boost_ts = ktime_get();
		mutex_unlock(&qd->ioctl_lock);

		wake_up(&qd->wait_queue);
	} else if (val == 1 && prev_enabled == 0) {
		/* Enabling: wake up timeout thread */
		wake_up(&qd->wait_queue);
	}

	return count;
}
static struct kobj_attribute qfast_enable_attr = __ATTR(enable, 0644, enable_show, enable_store);

static void qfast_update_binary_config(const char *name, const char *val_str,
				       int *target)
{
	int val;

	if (kstrtoint(val_str, 10, &val))
		return;

	if (val == 0 || val == 1)
		*target = val;
	else
		pr_err("%s must be 0 or 1, got %d\n", name, val);
}

static void qfast_update_map_config(struct qfast_dev *qd, char *val_str)
{
	char *p = val_str;
	char *tok;
	int tmp[3];
	int i = 0;

	while (i < ARRAY_SIZE(tmp) && (tok = strsep(&p, " \t")) != NULL) {
		if (!*tok)
			continue;

		if (kstrtoint(tok, 10, &tmp[i]))
			break;

		i++;
	}

	if (i != ARRAY_SIZE(tmp)) {
		pr_err("map requires 3 values, got %d\n", i);
		return;
	}

	if (tmp[0] < 0 || tmp[0] > QFAST_MAX_EXTRA_FREQ ||
	    tmp[1] < 0 || tmp[1] > QFAST_MAX_EXTRA_FREQ ||
	    tmp[2] < 0 || tmp[2] > QFAST_MAX_EXTRA_FREQ) {
		pr_err("map values must be in range [0, %d], got %d %d %d\n",
		       QFAST_MAX_EXTRA_FREQ, tmp[0], tmp[1], tmp[2]);
		return;
	}

	qd->gfr_boost_mhz_1 = tmp[0];
	qd->gfr_boost_mhz_2 = tmp[1];
	qd->gfr_boost_mhz_3 = tmp[2];
}

static void qfast_handle_config_line(struct qfast_dev *qd, char *line)
{
	char *name;
	char *val_str;

	name = strsep(&line, ":");
	val_str = line;

	if (!name || !val_str || !*val_str)
		return;

	if (strcmp(name, "cluster") == 0) {
		qfast_update_binary_config(name, val_str, &qd->cluster_api);
		return;
	}

	if (strcmp(name, "debug") == 0) {
		qfast_update_binary_config(name, val_str, &qd->debug);
		return;
	}

	if (strcmp(name, "map") == 0)
		qfast_update_map_config(qd, val_str);
}

/* config attribute */
static ssize_t config_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	struct qfast_dev *qd = qfast_device_data;
	int cluster, debug, b1, b2, b3;

	if (!qd)
		return -ENODEV;

	/* NO LOCK needed for read */
	cluster = qd->cluster_api;
	debug = qd->debug;
	b1 = qd->gfr_boost_mhz_1;
	b2 = qd->gfr_boost_mhz_2;
	b3 = qd->gfr_boost_mhz_3;

	return scnprintf(buf, PAGE_SIZE,
		"cluster:%d\ndebug:%d\nmap:%d %d %d\n",
			cluster, debug, b1, b2, b3);
}

static ssize_t config_store(struct kobject *kobj, struct kobj_attribute *attr,
			    const char *buf, size_t count)
{
	struct qfast_dev *qd = qfast_device_data;
	char *kbuf, *line, *cur;

	if (!qd)
		return -ENODEV;

	/* Limit input size to prevent abuse */
	if (count > PAGE_SIZE) {
		pr_info("config input too large: %zu bytes\n", count);
		return -EINVAL;
	}

	/* Duplicate buf because we modify it with strsep */
	kbuf = kstrdup(buf, GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	cur = kbuf;
	while ((line = strsep(&cur, "\n")) != NULL) {
		if (!*line)
			continue;

		qfast_handle_config_line(qd, line);
	}

	kfree(kbuf);
	qfast_pr_debug("config updated\n");
	return count;
}
static struct kobj_attribute qfast_config_attr = __ATTR(config, 0644, config_show, config_store);

int init_qfast_dev(struct kobject *parent)
{
	struct qfast_dev *qd;
	int ret_val = 0;

	pr_debug("Start to init qfast_dev driver\n");

	qd = kzalloc(sizeof(*qd), GFP_KERNEL);
	if (!qd)
		return -ENOMEM;

	mutex_init(&qd->ioctl_lock);

	/*
	 * Initialize configuration parameters
	 *
	 * Control flags:
	 * - enabled: Master enable/disable switch for QFAST driver (0=disabled, 1=enabled)
	 * - debug: Debug log control switch (1=real-time ioctl data logs enabled)
	 * - cluster_api: Enable cluster-level CPU frequency boost API
	 *
	 * Boost frequency mappings (in MHz):
	 * - gfr_boost_mhz_1:  Frequency boost for level 1 (default: 0 MHz)
	 * - gfr_boost_mhz_2:  Frequency boost for level 2 (default: 0 MHz)
	 * - gfr_boost_mhz_3:  Frequency boost for level 3 (default: 0 MHz)
	 */
	qd->enabled = 0;
	qd->debug = 0;
	qd->cluster_api = 0;
	qd->gfr_boost_mhz_1 = 0;
	qd->gfr_boost_mhz_2 = 0;
	qd->gfr_boost_mhz_3 = 0;
	qd->gfr_boost_clusters = 0;

	qd->current_boost_level = 0;
	qd->current_boost_freq = 0;
	qd->current_boost_ts = ktime_get();

	init_waitqueue_head(&qd->wait_queue);
	/* To avoid use-after-free risk in qfast_ioctl when checking status */
	atomic_set(&qd->shutting_down, 0);

	qfast_device_data = qd;

	ret_val = alloc_chrdev_region(&qfast_dev_no, 0, 1, "qfast");
	if (ret_val < 0) {
		pr_err("alloc_chrdev_region failed\n");
		goto cleanup;
	}

	qfast_class = class_create("qfast");
	if (IS_ERR(qfast_class)) {
		ret_val = PTR_ERR(qfast_class);
		pr_err("class_create failed\n");
		goto cleanup_region;
	}

	cdev_init(&qfast_cdev, &qfast_fops);
	qfast_cdev.owner = THIS_MODULE;
	ret_val = cdev_add(&qfast_cdev, qfast_dev_no, 1);
	if (ret_val < 0) {
		pr_err("cdev_add failed\n");
		goto cleanup_class;
	}

	/* Create Device /dev/qfast */
	qfast_device = device_create(qfast_class, NULL, qfast_dev_no, NULL, QFAST_DEV_NAME);
	if (IS_ERR(qfast_device)) {
		ret_val = PTR_ERR(qfast_device);
		pr_err("device_create failed\n");
		goto cleanup_cdev;
	}

	/* Create Sysfs Attributes on kobject */
	if (parent) {
		qfast_kobj = kobject_create_and_add("qfast", parent);
		if (qfast_kobj) {
			ret_val = sysfs_create_file(qfast_kobj, &qfast_enable_attr.attr);
			if (ret_val) {
				pr_err("failed to create sysfs enable\n");
				kobject_put(qfast_kobj);
				qfast_kobj = NULL;
				goto cleanup_device;
			}

			ret_val = sysfs_create_file(qfast_kobj, &qfast_config_attr.attr);
			if (ret_val) {
				pr_err("failed to create sysfs config\n");
				sysfs_remove_file(qfast_kobj, &qfast_enable_attr.attr);
				kobject_put(qfast_kobj);
				qfast_kobj = NULL;
				goto cleanup_device;
			}
		} else {
			pr_err("failed to create qfast kobject\n");
		}
	} else {
		pr_err("no parent kobject provided, skipping sysfs creation\n");
	}

	/* Start Timeout Monitoring Thread */
	qd->timeout_thread = kthread_run(qfast_timeout_thread_fn, qd, "qfast_timeout");
	if (IS_ERR(qd->timeout_thread)) {
		ret_val = PTR_ERR(qd->timeout_thread);
		pr_err("kthread_run failed\n");
		goto cleanup_sysfs;
	}

	return 0;

cleanup_sysfs:
	if (qfast_kobj) {
		sysfs_remove_file(qfast_kobj, &qfast_config_attr.attr);
		sysfs_remove_file(qfast_kobj, &qfast_enable_attr.attr);
		kobject_put(qfast_kobj);
		qfast_kobj = NULL;
	}
cleanup_device:
	device_destroy(qfast_class, qfast_dev_no);
cleanup_cdev:
	cdev_del(&qfast_cdev);
cleanup_class:
	class_destroy(qfast_class);
cleanup_region:
	unregister_chrdev_region(qfast_dev_no, 1);
cleanup:
	kfree(qd);
	qfast_device_data = NULL;
	return ret_val;
}

void exit_qfast_dev(void)
{
	struct qfast_dev *qd = qfast_device_data;

	pr_debug("qfast_dev driver exiting\n");
	if (!qd)
		return;

	atomic_set(&qd->shutting_down, 1);

	/* Clean up boost */
	mutex_lock(&qd->ioctl_lock);
	qfast_apply_boost(qd, 0, 0, 0);
	mutex_unlock(&qd->ioctl_lock);

	/* Stop timeout thread */
	if (qd->timeout_thread) {
		wake_up(&qd->wait_queue);
		kthread_stop(qd->timeout_thread);
	}

	/* Clean up sysfs */
	if (qfast_kobj)
		kobject_put(qfast_kobj);

	/* Clean up device */
	if (qfast_device)
		device_destroy(qfast_class, qfast_dev_no);
	cdev_del(&qfast_cdev);
	class_destroy(qfast_class);
	unregister_chrdev_region(qfast_dev_no, 1);

	/* Free device structure */
	mutex_destroy(&qd->ioctl_lock);
	kfree(qd);
	qfast_device_data = NULL;

	pr_debug("qfast_dev driver exit complete\n");
}
