// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#define pr_fmt(fmt) "qti_virtio_mem: %s: " fmt, __func__

#include <linux/module.h>
#include <linux/file.h>
#include <linux/anon_inodes.h>
#include <linux/kref.h>
#include <linux/cdev.h>
#include <linux/slab.h>
#include <linux/oom.h>
#include <linux/mm.h>
#include <linux/mmzone.h>
#include <linux/mm_inline.h>
#include <linux/vmstat.h>
#include <linux/of.h>
#include <uapi/linux/qti_virtio_mem.h>
#include "qti_virtio_mem.h"
#include <linux/migrate.h>
#include <linux/workqueue.h>
#include <linux/pageblock-flags.h>
#include <linux/page_ref.h>
#include <linux/memcontrol.h>
#include <linux/mmdebug.h>
#include <linux/pgtable.h>

struct qti_virtio_mem_hint {
	struct list_head list;
	struct list_head kernel_plugged_list;
	struct kref kref;
	struct file *filp;
	s64 size;
	char name[QTI_VIRTIO_MEM_IOC_MAX_NAME_LEN];
};

struct movable_zone_fill_control {
	struct list_head freepages;
	unsigned long start_pfn;
	unsigned long end_pfn;
	unsigned long nr_migrate_pages;
	unsigned long nr_free_pages;
	unsigned long limit;
	int target;
	struct zone *zone;
};

#define QTI_VIRTIO_MEM_MAX_DEVS 1
static dev_t qvm_dev_no;
static struct class *qvm_class;
static struct cdev qvm_char_dev;

/* Protects qvm_hint_total and qvm_list */
static DEFINE_MUTEX(qvm_lock);
static LIST_HEAD(qvm_list);

static LIST_HEAD(qvm_kernel_plugged);
static DEFINE_MUTEX(qvm_kernel_plugged_lock);

static DEFINE_MUTEX(page_migrate_lock);
static void fill_movable_zone_fn(struct work_struct *work);
static DECLARE_WORK(fill_movable_zone_work, fill_movable_zone_fn);
static struct workqueue_struct *migrate_wq;

/* Sum of all hints */
static s64 qvm_hint_total;

static uint16_t kernel_plugged;

#define QVM_OOM_NOTIFY_PRIORITY	90
#define MIGRATE_TIMEOUT_SEC	20

static atomic_t target_migrate_pages = ATOMIC_INIT(0);
static atomic_t total_pages_migrated = ATOMIC_INIT(0);

/*
 * Static retry counter for zone-balance migration.
 * When pages_migrated==0 but require_zone_balance==1, pages in Normal
 * zone may be temporarily busy (under writeback, isolated, etc.).
 * Set *freed=1 to tell the allocator to retry rather than kill immediately.
 * Cap retries to avoid looping forever if migration is genuinely stuck.
 */
#define QVM_OOM_ZONE_BALANCE_MAX_RETRIES  3
static atomic_t qvm_oom_zone_balance_retries = ATOMIC_INIT(0);

static int zone_balance_enabled;

/* Caller holds qvm_lock */
static int virtio_mem_update_config_size(s64 size, bool sync)
{
	struct virtio_mem *vm = virtio_mem_dev;

	/* In future, may support multiple virtio_mem_devices for different zones */
	if (!vm)
		return -EINVAL;

	/* Round up if request not properly aligned. */
	if (vm->in_sbm)
		size = ALIGN(size, vm->sbm.sb_size);
	else
		size = ALIGN(size, vm->bbm.bb_size);

	if (size < 0 || size > vm->max_pluggable_size)
		return -EINVAL;

	vm->requested_size = size;
	virtio_mem_config_changed(vm->vdev);

	if (sync) {
		flush_work(&vm->wq);

		if (vm->requested_size != vm->plugged_size) {
			dev_err(&vm->vdev->dev, "Request failed: 0x%llx, plugged: 0x%llx\n",
				vm->requested_size, vm->plugged_size);
			return -ENOMEM;
		}
	}

	return 0;
}

static int qti_virtio_mem_hint_update(struct qti_virtio_mem_hint *hint,
					s64 new_size, bool sync)
{
	int ret;
	s64 total = 0;

	lockdep_assert_held(&qvm_lock);
	total = qvm_hint_total + new_size - hint->size;
	ret = virtio_mem_update_config_size(total, sync);
	if (ret) {
		pr_debug("Hint %s: Invalid request %llx would result in %llx\n",
			hint->name, new_size, total);
		return ret;
	}

	hint->size = new_size;
	qvm_hint_total = total;
	pr_debug("Hint %s: Updated size %llx, new_requested_size %llx\n",
		hint->name, hint->size, qvm_hint_total);
	return ret;
}

static void qti_virtio_mem_hint_kref_release(struct kref *kref)
{
	struct qti_virtio_mem_hint *hint;
	int rc;

	mutex_lock(&qvm_lock);
	hint = container_of(kref, struct qti_virtio_mem_hint, kref);
	rc = qti_virtio_mem_hint_update(hint, 0, true);
	if (rc)
		pr_err("Possible permanent plug of memory to vm\n");

	list_del(&hint->list);
	mutex_unlock(&qvm_lock);
	kfree(hint);
}

static void *qti_virtio_mem_hint_create(char *name, s64 size)
{
	struct qti_virtio_mem_hint *hint;

	lockdep_assert_held(&qvm_lock);
	hint = kzalloc(sizeof(*hint), GFP_KERNEL);
	if (!hint)
		return ERR_PTR(-ENOMEM);

	INIT_LIST_HEAD(&hint->list);
	kref_init(&hint->kref);
	hint->size = 0;
	if (!name || !strlen(name))
		name = "(none)";
	strscpy(hint->name, name, ARRAY_SIZE(hint->name));

	if (qti_virtio_mem_hint_update(hint, size, true)) {
		kfree(hint);
		return ERR_PTR(-EINVAL);
	}

	list_add(&hint->list, &qvm_list);
	return hint;
}

static void qti_virtio_mem_hint_release(void *handle)
{
	struct qti_virtio_mem_hint *hint = handle;

	kref_put(&hint->kref, qti_virtio_mem_hint_kref_release);
}

static int qti_virtio_mem_hint_file_release(struct inode *inode, struct file *filp)
{
	qti_virtio_mem_hint_release(filp->private_data);
	return 0;
}

static const struct file_operations qti_virtio_mem_hint_fops = {
	.release = qti_virtio_mem_hint_file_release,
};

static int qti_virtio_mem_hint_create_fd(char *name, u64 size)
{
	struct qti_virtio_mem_hint *hint;
	int fd;

	mutex_lock(&qvm_lock);
	hint = qti_virtio_mem_hint_create(name, size);
	mutex_unlock(&qvm_lock);
	if (IS_ERR(hint))
		return PTR_ERR(hint);

	hint->filp = anon_inode_getfile("virtio_mem_hint",
						&qti_virtio_mem_hint_fops,
						hint, O_RDWR);
	if (IS_ERR(hint->filp)) {
		int ret = PTR_ERR(hint->filp);

		qti_virtio_mem_hint_release(hint);
		return ret;
	}

	fd = get_unused_fd_flags(O_CLOEXEC);
	if (fd < 0) {
		fput(hint->filp);
		return fd;
	}

	fd_install(fd, hint->filp);
	return fd;
}

union qti_virtio_mem_ioc_arg {
	struct qti_virtio_mem_ioc_hint_create_arg hint_create;
};

static int qti_virtio_mem_ioc_hint_create(struct qti_virtio_mem_ioc_hint_create_arg *arg)
{
	int fd;

	/* Validate arguments */
	if (arg->size <= 0 || arg->reserved0 || arg->reserved1)
		return -EINVAL;

	/* ensure name is null-terminated */
	arg->name[QTI_VIRTIO_MEM_IOC_MAX_NAME_LEN - 1] = '\0';

	fd = qti_virtio_mem_hint_create_fd(arg->name, arg->size);
	if (fd < 0)
		return fd;

	arg->fd = fd;

	/*
	 * migrate any movable pages from Normal to Movable zone.
	 * Keep target as 1/4th of the virtio_mem block size.
	 */
	atomic_add((virtio_mem_dev->device_block_size / PAGE_SIZE), &target_migrate_pages);
	if (zone_balance_enabled && !work_pending(&fill_movable_zone_work))
		queue_work(migrate_wq, &fill_movable_zone_work);

	return 0;
}

static long qti_virtio_mem_ioctl(struct file *filp, unsigned int cmd,
			      unsigned long arg)
{
	int ret;
	unsigned int dir = _IOC_DIR(cmd);
	union qti_virtio_mem_ioc_arg ioctl_arg;

	if (_IOC_SIZE(cmd) > sizeof(ioctl_arg))
		return -EINVAL;

	if (copy_from_user(&ioctl_arg, (void __user *)arg, _IOC_SIZE(cmd)))
		return -EFAULT;

	if (!(dir & _IOC_WRITE))
		memset(&ioctl_arg, 0, sizeof(ioctl_arg));

	switch (cmd) {
	case QTI_VIRTIO_MEM_IOC_HINT_CREATE:
	{
		ret = qti_virtio_mem_ioc_hint_create(&ioctl_arg.hint_create);
		if (ret)
			return ret;
		break;
	}
	default:
		return -ENOTTY;
	}

	if (dir & _IOC_READ) {
		if (copy_to_user((void __user *)arg, &ioctl_arg,
				 _IOC_SIZE(cmd)))
			return -EFAULT;
	}

	return 0;
}

static const struct file_operations qti_virtio_mem_dev_fops = {
	.unlocked_ioctl = qti_virtio_mem_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static bool folio_isolate_lru(struct folio *folio)
{
	bool ret = false;

	VM_BUG_ON_FOLIO(!folio_ref_count(folio), folio);

	if (folio_test_clear_lru(folio)) {
		struct lruvec *lruvec;

		folio_get(folio);
		lruvec = folio_lruvec_lock_irq(folio);
		lruvec_del_folio(lruvec, folio);
		unlock_page_lruvec_irq(lruvec);
		ret = true;
	}

	return ret;
}

static int isolate_movable_lru_page(struct page *page)
{
	int ret;

	if (!page_has_movable_ops(page) && !PageAnon(page) && !PageLRU(page))
		return -EINVAL;

	if (!get_page_unless_zero(page))
		return -EINVAL;

	if (page_has_movable_ops(page))
		ret = isolate_movable_ops_page(page, ISOLATE_ASYNC_MIGRATE);
	else {
		ret = folio_isolate_lru(page_folio(page));
		if (!ret)
			inc_node_page_state(page, NR_ISOLATED_ANON +
					page_is_file_lru(page));
	}

	put_page(page);

	return ret;
}

static unsigned long get_movable_pages(
			struct movable_zone_fill_control *fc,
			unsigned long start_pfn,
			unsigned long end_pfn, struct list_head *list)
{
	int found = 0, pfn;
	int limit = min_t(int, fc->target, (int)pageblock_nr_pages);

	fc->nr_migrate_pages = 0;
	for (pfn = start_pfn; pfn < end_pfn && found < limit; ++pfn) {
		struct page *page = pfn_to_page(pfn);

		if (!pfn_valid(pfn))
			continue;

		if (PageCompound(page)) {
			struct page *head = compound_head(page);
			int skip;

			skip = (1 << compound_order(head)) - (page - head);
			pfn += skip - 1;
			continue;
		}

		if (PageBuddy(page)) {
			unsigned long freepage_order;

			freepage_order = READ_ONCE(page_private(page));
			if (freepage_order > 0 && freepage_order < MAX_PAGE_ORDER)
				pfn += (1 << page_private(page)) - 1;
			continue;
		}

		if (isolate_movable_lru_page(page) <= 0)
			continue;

		list_add_tail(&page->lru, list);
		found++;
		++fc->nr_migrate_pages;
	}
	pr_debug("qvm: found %lu pages movable pages to migrate\n", fc->nr_migrate_pages);

	return pfn;
}

static void prepare_fc(struct movable_zone_fill_control *fc)
{
	struct zone *zone;

	zone = &(NODE_DATA(0)->node_zones[ZONE_MOVABLE]);
	fc->zone = zone;
	fc->start_pfn = ALIGN(zone->zone_start_pfn, pageblock_nr_pages);
	fc->end_pfn = zone_end_pfn(zone);
	fc->limit = atomic64_read(&zone->managed_pages);
	INIT_LIST_HEAD(&fc->freepages);
}

static void release_freepages(struct list_head *freelist)
{
	struct page *page, *next;

	list_for_each_entry_safe(page, next, freelist, lru) {
		list_del(&page->lru);
		__free_page(page);
	}
}

static enum migratetype __get_pageblock_migratetype(const struct page *page, unsigned long pfn)
{
	unsigned long mask = MIGRATETYPE_AND_ISO_MASK;
	unsigned long flags;

	flags = get_pfnblock_flags_mask(page, pfn, mask);

#ifdef CONFIG_MEMORY_ISOLATION
	if (flags & BIT(PB_migrate_isolate))
		return MIGRATE_ISOLATE;
#endif
	return flags & MIGRATETYPE_MASK;
}

static void isolate_free_pages(struct movable_zone_fill_control *fc)
{
	struct page *page;
	unsigned long flags;
	unsigned long start_pfn = fc->start_pfn;
	unsigned long end_pfn = fc->end_pfn;
	struct list_head tmp[NR_PAGE_ORDERS];
	struct zone *dst_zone;

	if (!(start_pfn < end_pfn))
		return;

	dst_zone = page_zone(pfn_to_page(start_pfn));
	if (zone_page_state(dst_zone, NR_FREE_PAGES) < high_wmark_pages(dst_zone))
		return;

	for (int i = 0; i < NR_PAGE_ORDERS; ++i)
		INIT_LIST_HEAD(&tmp[i]);
	spin_lock_irqsave(&fc->zone->lock, flags);
	for (; start_pfn < end_pfn; start_pfn++) {
		unsigned long isolated;

		if (!pfn_valid(start_pfn))
			continue;

		page = pfn_to_page(start_pfn);
		if (!page)
			continue;

		if (PageCompound(page)) {
			struct page *head = compound_head(page);
			int skip;

			skip = (1 << compound_order(head)) - (page - head);
			start_pfn += skip - 1;
			continue;
		}

		if (!(start_pfn % pageblock_nr_pages) &&
			__get_pageblock_migratetype(page, page_to_pfn(page)) == MIGRATE_ISOLATE) {
			start_pfn += pageblock_nr_pages - 1;
			continue;
		}
		/*
		 * Make sure that the zone->lock is not held for long by
		 * returning once we have SWAP_CLUSTER_MAX pages in the
		 * free list for migration.
		 */
		if (!(start_pfn % pageblock_nr_pages) &&
			(fc->nr_free_pages >= SWAP_CLUSTER_MAX))
			break;

		if (!PageBuddy(page))
			continue;

		isolated = isolate_and_split_free_page(page, tmp, __GFP_MOVABLE);
		if (!isolated) {
			fc->start_pfn = ALIGN(fc->start_pfn, pageblock_nr_pages);
			goto out;
		}

		list_splice_init(&tmp[0], &fc->freepages);
		fc->nr_free_pages += isolated;
		start_pfn += isolated - 1;
	}
	fc->start_pfn = start_pfn;
out:
	spin_unlock_irqrestore(&fc->zone->lock, flags);
}

static struct folio *movable_page_alloc(struct folio *folio, unsigned long data)
{
	struct movable_zone_fill_control *fc;
	struct page *freepage;
	struct folio *freefolio;

	fc = (struct movable_zone_fill_control *)data;
	if (list_empty(&fc->freepages)) {
		isolate_free_pages(fc);
		if (list_empty(&fc->freepages))
			return NULL;
	}

	freepage = list_entry(fc->freepages.next, struct page, lru);
	freefolio = page_folio(freepage);
	list_del(&freepage->lru);
	fc->nr_free_pages--;

	return freefolio;
}

static void movable_page_free(struct folio *folio, unsigned long data)
{
	struct movable_zone_fill_control *fc;
	struct page *page = folio_page(folio, 0);

	fc = (struct movable_zone_fill_control *)data;
	list_add(&page->lru, &fc->freepages);
	fc->nr_free_pages++;
}

static void fill_movable_zone_fn(struct work_struct *work)
{
	unsigned long start_pfn, end_pfn;
	unsigned long movable_highmark;
	struct zone *normal_zone = &(NODE_DATA(0)->node_zones[ZONE_NORMAL]);
	struct zone *movable_zone = &(NODE_DATA(0)->node_zones[ZONE_MOVABLE]);
	LIST_HEAD(source);
	int ret, free;
	struct movable_zone_fill_control fc = { {0} };
	unsigned long timeout = MIGRATE_TIMEOUT_SEC * HZ, expire;

	start_pfn = normal_zone->zone_start_pfn;
	end_pfn = zone_end_pfn(normal_zone);
	movable_highmark = high_wmark_pages(movable_zone);

	if (!mutex_trylock(&page_migrate_lock))
		return;
	prepare_fc(&fc);
	if (!fc.limit)
		goto out;

	expire = jiffies + timeout;
restart:
	fc.target = atomic_xchg(&target_migrate_pages, 0);
	if (!fc.target)
		goto out;
repeat:
	cond_resched();
	if (time_after(jiffies, expire))
		goto out;
	free = zone_page_state(movable_zone, NR_FREE_PAGES);
	if (free - fc.target <= movable_highmark)
		fc.target = free - movable_highmark;
	if (fc.target <= 0)
		goto out;

	start_pfn = get_movable_pages(&fc, start_pfn, end_pfn, &source);
	if (list_empty(&source) && start_pfn < end_pfn)
		goto repeat;

	ret = migrate_pages(&source, movable_page_alloc, movable_page_free,
			(unsigned long) &fc, MIGRATE_ASYNC, MR_MEMORY_HOTPLUG, NULL);

	if (ret != -ENOMEM && (fc.nr_migrate_pages - ret))
		pr_info("qvm: migrated %lu movable pages to Movable zone\n",
				fc.nr_migrate_pages - ret);
	/* consumer sets it to 0 */
	if (ret != -ENOMEM)
		atomic_add((fc.nr_migrate_pages - ret), &total_pages_migrated);

	if (ret)
		putback_movable_pages(&source);

	fc.target -= fc.nr_migrate_pages;
	if (ret == -ENOMEM || start_pfn >= end_pfn)
		goto out;
	else if (fc.target <= 0)
		goto restart;

	goto repeat;
out:
	if (fc.nr_free_pages > 0)
		release_freepages(&fc.freepages);
	mutex_unlock(&page_migrate_lock);
}

static ssize_t device_block_size_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	if (!virtio_mem_dev)
		return -ENODEV;

	return scnprintf(buf, PAGE_SIZE, "%lld\n", virtio_mem_dev->device_block_size);
}

static ssize_t max_plugin_threshold_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	if (!virtio_mem_dev)
		return -ENODEV;

	return scnprintf(buf, PAGE_SIZE, "%lld\n", virtio_mem_dev->max_pluggable_size);
}

static ssize_t device_block_plugged_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	uint16_t device_block_plugged;

	device_block_plugged = ALIGN(qvm_hint_total, virtio_mem_dev->device_block_size)
				/ virtio_mem_dev->device_block_size;
	return scnprintf(buf, PAGE_SIZE, "%d\n", device_block_plugged);
}

static ssize_t kernel_plugged_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", kernel_plugged);
}

static ssize_t kernel_unplug_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t size)
{
	int val = 0, ret;
	uint16_t plugged_out;
	struct qti_virtio_mem_hint *hint;

	ret = kstrtoint(buf, 0, &val);
	if (ret < 0)
		return ret;

	mutex_lock(&qvm_kernel_plugged_lock);
	val = min_t(uint16_t, val, kernel_plugged);

	for (plugged_out = 0; plugged_out < val && !list_empty(&qvm_kernel_plugged);
			plugged_out++) {
		hint = list_first_entry(&qvm_kernel_plugged, struct qti_virtio_mem_hint,
				kernel_plugged_list);
		list_del(&hint->kernel_plugged_list);
		qti_virtio_mem_hint_release(hint);
		kernel_plugged--;
	}

	mutex_unlock(&qvm_kernel_plugged_lock);
	return size;
}

static DEVICE_ATTR_RO(device_block_size);
static DEVICE_ATTR_RO(max_plugin_threshold);
static DEVICE_ATTR_RO(device_block_plugged);
static DEVICE_ATTR_RO(kernel_plugged);
static DEVICE_ATTR_WO(kernel_unplug);

static struct attribute *dev_attrs[] = {
	&dev_attr_device_block_size.attr,
	&dev_attr_max_plugin_threshold.attr,
	&dev_attr_device_block_plugged.attr,
	&dev_attr_kernel_plugged.attr,
	&dev_attr_kernel_unplug.attr,
	NULL,
};

static struct attribute_group dev_group = {
	.attrs = dev_attrs,
};

static inline unsigned long get_zone_free_pages(enum zone_type zone_class)
{
	return zone_page_state(&NODE_DATA(numa_node_id())->node_zones[zone_class],
		NR_FREE_PAGES);
}

#if (!IS_ENABLED(CONFIG_ZSMALLOC))
static unsigned long get_zram_pages(struct zone *zone)
{
	unsigned long start_pfn, end_pfn;
	unsigned long num_zspages = 0, pfn = 0;

	start_pfn = zone->zone_start_pfn;
	end_pfn = zone_end_pfn(zone);

	for (pfn = start_pfn; pfn < end_pfn; ++pfn) {
		struct page *page = pfn_to_page(pfn);

		if (!pfn_valid(pfn))
			continue;

		if (PageCompound(page)) {
			struct page *head = compound_head(page);
			int skip;

			skip = (1 << compound_order(head)) - (page - head);
			pfn += skip - 1;
			continue;
		}

		if (PageBuddy(page)) {
			unsigned long freepage_order;

			freepage_order = READ_ONCE(page_private(page));
			if (freepage_order > 0 && freepage_order < MAX_PAGE_ORDER)
				pfn += (1 << page_private(page)) - 1;
			continue;
		}

#ifdef CONFIG_CMA
		if (!(pfn % pageblock_nr_pages) &&
				get_pageblock_migratetype(page) == MIGRATE_CMA) {
			pfn += pageblock_nr_pages - 1;
			continue;
		}
#endif
		if (PageZsmalloc(page))
			num_zspages++;

	}

	return num_zspages;
}
#endif /* !IS_ENABLED(CONFIG_ZSMALLOC)) */

/* returns the size of block plugged-in if success, 1 if qvm_lock is taken, 0 in failure */
static inline uint64_t qvm_plug_block(void)
{
	struct qti_virtio_mem_hint *hint;
	uint64_t device_block_size = virtio_mem_dev->device_block_size;

	if (qvm_hint_total >= virtio_mem_dev->max_pluggable_size) {
		pr_err_ratelimited("Out of pluggable memory\n");
		return 0;
	}

	if (!mutex_trylock(&qvm_lock)) {
		pr_err_ratelimited("qvm_lock taken during oom notify\n");
		/* we could be making progress if qvm_lock is taken */
		return 1;
	}
	hint = qti_virtio_mem_hint_create("qvm_plug_block", device_block_size);
	mutex_unlock(&qvm_lock);
	if (IS_ERR(hint)) {
		pr_err("failed to add memory\n");
		return 0;
	}

	mutex_lock(&qvm_kernel_plugged_lock);
	list_add(&hint->kernel_plugged_list, &qvm_kernel_plugged);
	kernel_plugged++;
	mutex_unlock(&qvm_kernel_plugged_lock);

	return device_block_size;
}

static int qvm_oom_notify(struct notifier_block *self,
		unsigned long dummy, void *parm)
{
	unsigned long *freed = parm;
	uint64_t device_block_size = virtio_mem_dev->device_block_size;
	unsigned long normal_free_pages, movable_free_pages;
	struct zone *normal_zone, *movable_zone;
	unsigned long anon, file, zspages = 0;
	unsigned long pages_migrated = 0;
	int require_zone_balance = 0, require_block_plug = 0;
	unsigned int busy;
	uint64_t plug_size = 0;

	normal_zone = &NODE_DATA(numa_node_id())->node_zones[ZONE_NORMAL];
	normal_free_pages = get_zone_free_pages(ZONE_NORMAL);

	movable_zone = &NODE_DATA(numa_node_id())->node_zones[ZONE_MOVABLE];
	movable_free_pages = get_zone_free_pages(ZONE_MOVABLE);

		anon = zone_page_state(normal_zone, NR_ZONE_ACTIVE_ANON) +
				zone_page_state(normal_zone, NR_ZONE_INACTIVE_ANON);

		file = zone_page_state(normal_zone, NR_ZONE_ACTIVE_FILE) +
				zone_page_state(normal_zone, NR_ZONE_INACTIVE_FILE);

#if IS_ENABLED(CONFIG_ZSMALLOC)
		zspages = zone_page_state(normal_zone, NR_ZSPAGES);
#else
		zspages = get_zram_pages(normal_zone);
#endif

	if (normal_free_pages < low_wmark_pages(normal_zone)) {
		/*
		 * we will likely hit OOM here if we don't make any progress on freeing
		 * up Normal zone memory. Check if any movable and anon pages exists
		 * in Normal zone which can be migrated out.
		 */
		if (anon + file + zspages)
			require_zone_balance = 1;
	}

	/* add a block if movable zone is exhausted */
	require_block_plug = movable_free_pages <
			(high_wmark_pages(movable_zone) + device_block_size / PAGE_SIZE);

	/* add a block if zone balancing is required _or_ Movable zone is exhausted */
	if (!require_zone_balance && !require_block_plug) {
		atomic_set(&qvm_oom_zone_balance_retries, 0);
		return NOTIFY_OK;
	}

	pr_info_ratelimited("comm: %s totalram_pages: %lu Normal free_pages: %lu Movable free_pages: %lu Normal anon: %lu file: %lu zspage: %lu require_zone_balance: %d require_block_plug %d\n",
			current->comm, totalram_pages(),
			get_zone_free_pages(ZONE_NORMAL),
			get_zone_free_pages(ZONE_MOVABLE),
			anon, file, zspages, require_zone_balance, require_block_plug);

	if (require_block_plug) {
		plug_size = qvm_plug_block();
		if (plug_size == device_block_size)
			*freed += device_block_size / PAGE_SIZE;
		else if (plug_size == 1)
			*freed += 1;
	}

	/*
	 * we will try reverse migration irrespective if qvm_block_plug succeeded or not.
	 * If qvm_block_plug failed and Movable zone doesn't have sufficient free pages
	 * to host reverse migrated pages, then total_pages_migrated will just be 0.
	 */
	if (zone_balance_enabled && require_zone_balance) {

		atomic_add((virtio_mem_dev->device_block_size / PAGE_SIZE),
			&target_migrate_pages);

		busy = work_busy(&fill_movable_zone_work);
		if (busy) {
			pr_info_ratelimited("zone-balance wq busy (0x%x), waiting for completion\n",
				busy);
		} else {
			atomic_set(&total_pages_migrated, 0);
			queue_work(migrate_wq, &fill_movable_zone_work);
		}

		/* synchronous wait — covers both the busy and newly-queued cases */
		flush_work(&fill_movable_zone_work);
		pages_migrated = atomic_xchg(&total_pages_migrated, 0);
		pr_info_ratelimited("migrated %lu movable/anon pages during oom notifier\n",
				pages_migrated);
		*freed += pages_migrated;

		/*
		 * Reset the retry counter if any real forward progress was made
		 * this OOM notify call — either pages were migrated out of Normal
		 * zone, or a new memory block was successfully plugged in.
		 * Both represent genuine memory relief; retries should start
		 * fresh on the next OOM event.
		 *
		 * If neither made progress (pages_migrated==0 and no block was
		 * plugged), pages in Normal zone may be temporarily busy (under
		 * writeback, isolated by compaction, etc.). Set *freed=1 to
		 * signal "making progress" to the allocator slowpath so it
		 * retries direct reclaim and comes back to this notifier, giving
		 * temporarily-busy pages a chance to become available.
		 *
		 * Cap retries to avoid looping forever if migration is genuinely
		 * stuck (e.g. all pages permanently pinned).
		 */
		if (pages_migrated > 0 ||
		    (require_block_plug && plug_size == device_block_size)) {
			/* Real progress made — reset retry counter */
			atomic_set(&qvm_oom_zone_balance_retries, 0);
		} else {
			if (atomic_read(&qvm_oom_zone_balance_retries) <
					QVM_OOM_ZONE_BALANCE_MAX_RETRIES) {
				atomic_inc(&qvm_oom_zone_balance_retries);
				pr_info_ratelimited(
					"zone-balance migrated 0 pages, retry %d/%d to avoid premature OOM kill\n",
					atomic_read(&qvm_oom_zone_balance_retries),
					QVM_OOM_ZONE_BALANCE_MAX_RETRIES);
				*freed += 1;
			} else {
				pr_info_ratelimited(
					"zone-balance migrated 0 pages, max retries (%d) reached, allowing OOM kill\n",
					QVM_OOM_ZONE_BALANCE_MAX_RETRIES);
				atomic_set(&qvm_oom_zone_balance_retries, 0);
			}
		}
	}

	return NOTIFY_OK;
}

static struct notifier_block qvm_oom_nb = {
		.notifier_call = qvm_oom_notify,
		.priority = QVM_OOM_NOTIFY_PRIORITY,
};

static int add_initial_blocks(struct device *dev)
{
	u32 requested_size, size = 0;
	int ret;
	struct qti_virtio_mem_hint *hint, *tmp;
	uint64_t device_block_size = virtio_mem_dev->device_block_size;

	/* Optional */
	if (of_property_read_u32(dev->of_node, "qcom,initial-movable-zone-size",
				 &requested_size))
		return 0;

	while (size < requested_size) {
		mutex_lock(&qvm_lock);
		hint = qti_virtio_mem_hint_create("init-movable-zone", device_block_size);
		mutex_unlock(&qvm_lock);
		if (IS_ERR(hint)) {
			ret = PTR_ERR(hint);
			goto err;
		}

		mutex_lock(&qvm_kernel_plugged_lock);
		list_add(&hint->kernel_plugged_list, &qvm_kernel_plugged);
		kernel_plugged++;
		mutex_unlock(&qvm_kernel_plugged_lock);

		size += device_block_size;
	}

	dev_dbg(dev, "Setup Movable Zone with size %x\n", size);
	return 0;
err:
	mutex_lock(&qvm_kernel_plugged_lock);
	list_for_each_entry_safe(hint, tmp, &qvm_kernel_plugged, kernel_plugged_list) {
		list_del(&hint->kernel_plugged_list);
		qti_virtio_mem_hint_release(hint);
		kernel_plugged--;
	}
	mutex_unlock(&qvm_kernel_plugged_lock);
	return ret;
}

int qti_virtio_mem_init(struct platform_device *pdev)
{
	int ret;
	struct device *dev;
	struct device_node *node;

	ret = alloc_chrdev_region(&qvm_dev_no, 0, QTI_VIRTIO_MEM_MAX_DEVS,
				  "qti_virtio_mem");
	if (ret < 0)
		goto err_chrdev_region;

	qvm_class = class_create("qti_virtio_mem");
	if (IS_ERR(qvm_class)) {
		ret = PTR_ERR(qvm_class);
		goto err_class_create;
	}

	cdev_init(&qvm_char_dev, &qti_virtio_mem_dev_fops);
	ret = cdev_add(&qvm_char_dev, qvm_dev_no, 1);
	if (ret < 0)
		goto err_cdev_add;

	dev = device_create(qvm_class, NULL, qvm_dev_no, NULL,
				  "qti_virtio_mem");
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		goto err_dev_create;
	}

	ret = sysfs_create_group(&dev->kobj, &dev_group);
	if (ret < 0) {
		dev_err(dev, "failed to create sysfs group\n");
		goto err_dev_create;
	}

	ret = register_oom_notifier(&qvm_oom_nb);
	if (ret < 0) {
		dev_err(dev, "Failed to register to oom notifier\n");
		goto err_dev_create;
	}

	ret = add_initial_blocks(&pdev->dev);
	if (ret)
		goto err_oom_notifier;

	migrate_wq = alloc_workqueue("qvm_reverse_migrate_wq",
			WQ_UNBOUND | WQ_FREEZABLE | WQ_MEM_RECLAIM, 0);

	if (!migrate_wq) {
		pr_err("Failed to create the worker for reverse migration\n");
		ret = -ENOMEM;
		goto err_oom_notifier;
	}

	node = pdev->dev.of_node;
	if (of_property_read_bool(node, "qcom,qvm-zone-balance"))
		zone_balance_enabled = 1;

	return 0;
err_oom_notifier:
	unregister_oom_notifier(&qvm_oom_nb);
err_dev_create:
	cdev_del(&qvm_char_dev);
err_cdev_add:
	class_destroy(qvm_class);
err_class_create:
	unregister_chrdev_region(qvm_dev_no, QTI_VIRTIO_MEM_MAX_DEVS);
err_chrdev_region:
	return ret;
}

void qti_virtio_mem_exit(struct platform_device *pdev)
{
	struct device *dev;

	WARN(!list_empty(&qvm_list), "Unloading driver with nonzero hint objects\n");

	unregister_oom_notifier(&qvm_oom_nb);
	dev = class_find_device_by_devt(qvm_class, qvm_dev_no);
	if (dev)
		sysfs_remove_group(&dev->kobj, &dev_group);
	device_destroy(qvm_class, qvm_dev_no);
	cdev_del(&qvm_char_dev);
	class_destroy(qvm_class);
	destroy_workqueue(migrate_wq);
	unregister_chrdev_region(qvm_dev_no, QTI_VIRTIO_MEM_MAX_DEVS);
}
