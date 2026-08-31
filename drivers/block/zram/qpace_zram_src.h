/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/bio.h>
#include <linux/blkdev.h>
#include <linux/device.h>
#include <linux/list.h>
#include <uapi/linux/sched/types.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/highmem.h>

#ifdef CONFIG_QPACE_INTEGRITY_DEBUG
#include <linux/crc32.h>
#endif
#include "../../soc/qcom/qpace/qpace.h"

#if IS_ENABLED(CONFIG_QTI_PAGE_COMPRESSION_ENGINE)
#define QPACE_READY() static_branch_likely(&qpace_drv_probed)
#else
#define QPACE_READY()    (false)
#endif

#define PENDING_THRESHOLD	1024

/*
 * Support (1<<14)*4k=64MB of compression requests at the same time.
 * The mempool does not consume its member if they can get obtained
 * directly.
 */
static unsigned int qpace_pool_size = (1 << 14);

static mempool_t zmeta_pool;

struct qpace_request_meta {
	struct zram *zram;
	struct bio *bio;
	unsigned long bio_acct_start_time;
	struct page *page;
	u32 bdev_page_index;
	unsigned long handle;
	struct list_head list_node;
	/* used to temporarily store zs object's addr */
	void *addr;
	/**
	 * copy_pos and comp_pos indicates the pos in transfer ring.
	 * For debugging, copy_pos may differ from comp_pos when straddling or
	 * replication occurs.
	 */
	int comp_pos;
	int copy_pos;
	bool free_page_on_completion; /* Set to true if page was allocated for partial write */
};

struct qpace_request {
	struct qpace_request_meta *zmeta;
	/* For compression ring, holds temporary buffers */
	struct page *out_page;
};

struct qpace_request_queue {
	struct qpace_request *request_arr;
	int arr_offset;
};

typedef int (*qpace_queue_op)(int tr_num, struct page *bio_page,
			      struct page *tmp_output_page,
			      struct zcomp_params *comp_param);

struct qpace_control {
	int queue_size;
	int batch_size;
	enum ring_vals ring;
	qpace_queue_op qpace_queue_op;
	int (*request_submit)(struct qpace_request_meta *zmeta);
	struct mutex queue_lock;
	struct list_head queue_pending_list;
	struct mutex queue_pending_list_lock;
	int pending_list_count;
	struct qpace_request_queue *output_queue;
	struct delayed_work dwork;
};

/* Compression control */
static struct qpace_request comp_out_arr[DESCRIPTORS_PER_RING];
static struct qpace_request_queue comp_out_queue = {
	.request_arr = comp_out_arr,
};

/* Copy control */
static struct qpace_request_meta *copy_out_queue[DESCRIPTORS_PER_RING];

static DECLARE_WAIT_QUEUE_HEAD(qpace_compress_wait);

static struct task_struct *qpace_thread;
static void pending_list_work_fn(struct work_struct *work);
static int comp_request_submit(struct qpace_request_meta *zmeta);
static int qpace_queue_compress_wrapper(int tr_num, struct page *bio_page,
					struct page *tmp_output_page,
					struct zcomp_params *comp_param);

struct qpace_control comp_control = {
	.queue_size = 0,
	.batch_size = 0,
	.ring = COMPRESS_RING,
	.qpace_queue_op = qpace_queue_compress_wrapper,
	.request_submit = comp_request_submit,
	.queue_lock = __MUTEX_INITIALIZER(comp_control.queue_lock),
	.queue_pending_list = LIST_HEAD_INIT(comp_control.queue_pending_list),
	.queue_pending_list_lock = __MUTEX_INITIALIZER(comp_control.queue_pending_list_lock),
	.pending_list_count = 0,
	.output_queue = &comp_out_queue,
	.dwork = __DELAYED_WORK_INITIALIZER(comp_control.dwork, pending_list_work_fn, 0),
};

static ssize_t sw_fallback_show(struct device *dev,
				   struct device_attribute *attr,
				   char *buf)
{
	struct zram *zram = dev_to_zram(dev);
	const char *comp;
	ssize_t sz;

	down_read(&zram->init_lock);
	comp = zram->comp_algs[ZRAM_FALLBACK_COMP];
	comp = comp ? comp : "";
	sz = zcomp_available_show(comp, buf, 0);
	up_read(&zram->init_lock);
	return sz;
}

static ssize_t sw_fallback_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf,
				    size_t len)
{
	struct zram *zram = dev_to_zram(dev);
	int ret;

	ret = __comp_algorithm_store(zram, ZRAM_FALLBACK_COMP, buf);
	return ret ? ret : len;
}
static DEVICE_ATTR_RW(sw_fallback);

#ifdef CONFIG_QPACE_INTEGRITY_DEBUG
static inline void zram_set_crc(struct zram *zram, u32 index, u32 crc)
{
	zram->table[index].crc = crc;
}

static inline u32 zram_get_crc(struct zram *zram, u32 index)
{
	return zram->table[index].crc;
}
#endif

static long qpace_congestion_wait(unsigned long timeout)
{
	long ret;
	DEFINE_WAIT(wait);
	wait_queue_head_t *qwh = &qpace_compress_wait;

	/* to ensure precise control of wakeup count */
	prepare_to_wait_exclusive(qwh, &wait, TASK_UNINTERRUPTIBLE);
	ret = io_schedule_timeout(timeout);
	finish_wait(qwh, &wait);

	return ret;
}

/* after enqueue_from_pending_list, we get hw slot */
static void clear_qpace_congested(int pending_consumed)
{
	/*
	 * avoid wake_up*() when no waiters, safe because missing wakeup
	 * one time is fine.
	 */
	if (waitqueue_active(&qpace_compress_wait))
		wake_up_nr(&qpace_compress_wait, pending_consumed);
}

static inline void do_end_bio(struct qpace_request_meta *zmeta)
{
	struct bio *bio = zmeta->bio;

	bio_end_io_acct(bio, zmeta->bio_acct_start_time);
	bio_endio(bio);
}

static void put_qpace_request_meta(struct qpace_request_meta *zmeta)
{
	mempool_free(zmeta, &zmeta_pool);
}

/* set IOERR and bio_endio */
static void zram_qpace_req_err_handler(struct qpace_request_meta *zmeta)
{
	zmeta->bio->bi_status = BLK_STS_IOERR;
	do_end_bio(zmeta);

	/* Free the page if it was allocated for partial write */
	if (zmeta->free_page_on_completion)
		__free_page(zmeta->page);
}

static inline void zram_ring_increment(struct qpace_request_queue *queue)
{
	if (queue->arr_offset == DESCRIPTORS_PER_RING - 1)
		queue->arr_offset = 0;
	else
		queue->arr_offset++;
}

static inline void _signal_work_available(struct qpace_control *qpace_ctl)
{
	if (READ_ONCE(qpace_ctl->batch_size)) {
		qpace_ctl->batch_size = 0;
		/* last layer to trigger_tr is here, assert lock held */
		lockdep_assert_held(&qpace_ctl->queue_lock);
		qpace_trigger_tr(qpace_ctl->ring);
	}
}

static int enqueue_from_pending_list(struct qpace_control *qpace_ctl);

static void pending_list_work_fn(struct work_struct *work)
{
	struct qpace_control *qpace_ctl =
		container_of(work, struct qpace_control, dwork.work);

	/* hold wakelock before touching HW ring */
	get_qpace();
	mutex_lock(&qpace_ctl->queue_lock);
	enqueue_from_pending_list(qpace_ctl);

	/*
	 * If pending_list still has entries it means the HW ring was
	 * full and enqueue_from_pending_list() stopped early.  Do NOT
	 * reschedule here: the zram_qpace kthread will call
	 * enqueue_from_pending_list() again after it consumes the ring,
	 * which will drain the remainder naturally.
	 */
	mutex_unlock(&qpace_ctl->queue_lock);
	put_qpace();
}

static inline int zram_compress_req_queue(struct qpace_control *qpace_ctl,
					struct qpace_request_meta *zmeta)
{
	int pos;
	int arr_offset = qpace_ctl->output_queue->arr_offset;
	struct zcomp_params *comp_param = &zmeta->zram->params[ZRAM_PRIMARY_COMP];
	struct page *tmp_output_page;

	lockdep_assert_held(&qpace_ctl->queue_lock);

	if (qpace_ctl->queue_size == DESCRIPTORS_PER_RING - 1)
		return -ENOMEM;

	tmp_output_page = qpace_ctl->output_queue->request_arr[arr_offset].out_page;

	pos = qpace_ctl->qpace_queue_op(qpace_ctl->ring, zmeta->page, tmp_output_page, comp_param);

	/* if get_ring failed because of suspend */
	if (pos < 0)
		return pos;

	zmeta->comp_pos = pos;

	qpace_ctl->output_queue->request_arr[pos].zmeta = zmeta;

	qpace_ctl->queue_size++;

	zram_ring_increment(qpace_ctl->output_queue);

	/*
	 * Trigger compression immediately if the queue is full, queue
	 * delayed work otherwise. Kick compressor wait-queue if not
	 * kicked already.
	 */
	qpace_ctl->batch_size++;
	/*
	 * Carefully tune batch_size to avoid few reqeusts batch, now it is
	 * 64, 63 which is fine.
	 */
	if (qpace_ctl->batch_size == DESCRIPTORS_PER_RING / 2 ||
		qpace_ctl->queue_size == DESCRIPTORS_PER_RING - 1) {
		pr_debug("%s: queue_size %d batch_size %d\n", __func__,
			qpace_ctl->queue_size, qpace_ctl->batch_size);
		_signal_work_available(qpace_ctl);
	}

	return 0;
}

static int _zram_comp_req_queue_pending_list_insert(struct qpace_control *qpace_ctl,
						 struct qpace_request_meta *zmeta)
{
	struct zram *zram = zmeta->zram;
	bool allow_swfallback = zram->comp_algs[ZRAM_FALLBACK_COMP] != NULL;

	if ((qpace_ctl->pending_list_count == PENDING_THRESHOLD) &&
	     allow_swfallback)
		return -EINVAL;

	lockdep_assert_held(&qpace_ctl->queue_pending_list_lock);
	list_add(&zmeta->list_node, &qpace_ctl->queue_pending_list);
	qpace_ctl->pending_list_count++;

	return 0;
}

static int qpace_queue_compress_wrapper(int tr_num, struct page *bio_page,
					struct page *tmp_output_page,
					struct zcomp_params *comp_param)
{
	struct algorithm *algo = (struct algorithm *)comp_param->drv_data;

	return qpace_queue_compress(tr_num, page_to_phys(bio_page),
				    page_to_phys(tmp_output_page),
				    algo);
}

static int comp_request_submit(struct qpace_request_meta *zmeta)
{
	int ret;

	pr_debug("%s: queueing page for Qpace compression.\n", __func__);

	/*
	 * Always insert into the pending_list first. The dwork will
	 * drain it into the HW ring in batches. This keeps the submit
	 * path out of direct HW ring manipulation and avoids calling
	 * dev_pm_qos_update_request() from direct-reclaim context.
	 */
	mutex_lock(&comp_control.queue_pending_list_lock);
	ret = _zram_comp_req_queue_pending_list_insert(&comp_control, zmeta);
	if (!ret) {
		/*
		 * Trigger immediately if we hit the batch threshold,
		 * otherwise arm a 1-jiffie (≈4ms at HZ=250) timer so
		 * that small bursts are coalesced before hitting the HW.
		 */
		if (comp_control.pending_list_count == DESCRIPTORS_PER_RING / 2)
			mod_delayed_work(system_highpri_wq, &comp_control.dwork, 0);
		else if (comp_control.pending_list_count == 1)
			mod_delayed_work(system_highpri_wq, &comp_control.dwork, 1);
	}
	mutex_unlock(&comp_control.queue_pending_list_lock);

	/* fallback case && PENDING_THRESHOLD return -EINVAL*/
	return ret;
}

static int enqueue_from_pending_list(struct qpace_control *qpace_ctl)
{
	lockdep_assert_held(&qpace_ctl->queue_lock);
	int consumed = 0;

	/*
	 * Check pending list. Grab its contents and queue it up,
	 * oldest submissions are at the tail of the list.
	 */
	mutex_lock(&qpace_ctl->queue_pending_list_lock);

	if (!list_empty(&qpace_ctl->queue_pending_list)) {
		struct qpace_request_meta *zmeta, *tmp;

		list_for_each_entry_safe_reverse(zmeta, tmp,
				&qpace_ctl->queue_pending_list,
				list_node) {
			if (qpace_ctl->queue_size == DESCRIPTORS_PER_RING - 1)
				break;

			/* wait lock hold, no need to check return value */
			zram_compress_req_queue(qpace_ctl, zmeta);
			qpace_ctl->pending_list_count--;
			list_del(&zmeta->list_node);
			consumed++;
		}
	}
	if (!qpace_ctl->pending_list_count)
		_signal_work_available(qpace_ctl);
	mutex_unlock(&qpace_ctl->queue_pending_list_lock);

	if (consumed)
		clear_qpace_congested(consumed);

	return consumed;
}

static inline void zram_copy_req_queue(struct qpace_request_meta *zmeta,
				   phys_addr_t compressed_input_addr,
				   phys_addr_t output_addr,
				   unsigned int size)
{
	int pos = qpace_queue_copy(COPY_RING, compressed_input_addr,
			output_addr, size);

	WARN_ON(pos < 0);

	zmeta->copy_pos = pos;
	copy_out_queue[pos] = zmeta;
}

#ifdef CONFIG_QPACE_INTEGRITY_DEBUG
static void zram_compute_crc(struct zram *zram, struct page *page, u32 index)
{
	u32 crc;

	crc = crc32_le(0, page_to_virt(page), PAGE_SIZE);
	zram_set_crc(zram, index, crc);
}
#else
static void zram_compute_crc(struct zram *zram, struct page *page, u32 index) {}
#endif

static int zram_write_finish(struct qpace_request_meta *zmeta,
			     unsigned int comp_len)
{
	struct zram *zram = zmeta->zram;

	unsigned long handle = zmeta->handle;
	u32 index = zmeta->bdev_page_index;

	/*
	 * Free memory associated with this sector
	 * before overwriting unused sectors.
	 */
	slot_lock(zram, index);
	slot_free(zram, index);

	/* huge case: set handle and obj size as well */
	if (comp_len == PAGE_SIZE) {
		set_slot_flag(zram, index, ZRAM_HUGE);
		atomic64_inc(&zram->stats.huge_pages);
		atomic64_inc(&zram->stats.huge_pages_since);
	}

	set_slot_handle(zram, index, handle);
	set_slot_size(zram, index, comp_len);

	zram_compute_crc(zram, zmeta->page, index);
	mark_slot_accessed(zram, index);
	slot_unlock(zram, index);

	/* Update stats */
	atomic64_inc(&zram->stats.pages_stored);
	atomic64_add(comp_len, &zmeta->zram->stats.compr_data_size);

	do_end_bio(zmeta);

	/* Free the page if it was allocated for partial write case. */
	if (zmeta->free_page_on_completion)
		__free_page(zmeta->page);

	return 0;
}

/* handle compress and submit copy requests */
static void zram_compress_and_copy_handler(struct qpace_event_descriptor *ed, int ed_index)
{
	struct qpace_request_meta *zmeta = comp_out_queue.request_arr[ed_index].zmeta;
	unsigned long rep_word = ed->rep_word;
	u32 index = zmeta->bdev_page_index;
	struct zram *zram = zmeta->zram;
	unsigned long handle;
	unsigned int no_reclaim;
	phys_addr_t comp_buf;
	bool page_straddle;
	int size;
	int ret = 0;

	if (qpace_check_compress_err(ed))
		panic("Compression failed! err=%d, index=%d\n", ed->completion_code, ed_index);

	if (zmeta->bio->bi_status == BLK_STS_IOERR) {
		pr_debug("comp-success-handler, index: %d, bio failed\n", ed_index);
		goto done;
	}

	if (ed->replication_found) {
		ret = write_same_filled_page(zram, ((rep_word << 32) | rep_word), index);
		slot_lock(zram, index);
		mark_slot_accessed(zram, index);
		slot_unlock(zram, index);
		/* no copy needed */
		goto done;
	}

	/* incompressible page: ed->size may >= PAGE_SIZE */
	if (ed->size >= PAGE_SIZE) {
		size = PAGE_SIZE;
		comp_buf = page_to_phys(zmeta->page);
	} else {
		size = ed->size;
		comp_buf = ed->out_addr;
	}
	/* Incorporate the huge-page scenario */
	no_reclaim = memalloc_noreclaim_save();
	handle = zs_malloc(zram->mem_pool, size, GFP_NOIO |
			   __GFP_NOWARN | __GFP_HIGHMEM | __GFP_MOVABLE,
			   page_to_nid(zmeta->page));
	memalloc_noreclaim_restore(no_reclaim);

	if (IS_ERR_VALUE(handle)) {
		ret = PTR_ERR((void *)handle);
		goto done;
	}

	if (!zram_can_store_page(zram)) {
		zs_free(zram->mem_pool, handle);
		pr_err("Surpassed ZRAM limit of %lu pages, bailing!\n",
			zram->limit_pages);
		ret = -ENOMEM;
		goto done;
	}

	zmeta->handle = handle;
	/*
	 * zs_map_object_straddle_info API was deprecated.
	 * Judge if the zs object is within one page and return mapped addr:
	 * If page straddles, zs_obj_straddle_read_begin() does not map and
	 * returns NULL.
	 * Acquired zspage lock so *handle will not be changed by migration.
	 */
	zmeta->addr = zs_obj_straddle_read_begin(zmeta->zram->mem_pool,
					zmeta->handle, size, &page_straddle);
	if (page_straddle) {
		/**
		 * cpu copy.
		 * The object in the zspage straddles two physical pages. This means
		 * that memcpy() will do the final copy for us.
		 * Call zs_obj_write directly.
		 * Mark the underlying bio as complete.
		 * Reason of not utilizing copy engine is it incorporates
		 * complex logic and may not benefit much as we need to queue
		 * twice with two event descriptors. Using existing API
		 * zs_obj_write to handle straddle case now.
		 */
		zs_obj_write(zmeta->zram->mem_pool, zmeta->handle,
			phys_to_virt(comp_buf), size);
		/* passing NULL is safe for straddle case */
		zs_obj_read_end(zmeta->zram->mem_pool, zmeta->handle, zmeta->addr);
		/* completed, write_finish and free zmeta */
		zram_write_finish(zmeta, size);
		put_qpace_request_meta(zmeta);
		return;
	}

	/* leave write_finish and free zmeta to copy handler */
	zram_copy_req_queue(zmeta, comp_buf, virt_to_phys(zmeta->addr), size);

	return;

done:
	if (ret) {
		zram_qpace_req_err_handler(zmeta);
		put_qpace_request_meta(zmeta);
		atomic64_inc(&zram->stats.failed_writes);
	} else {
		/* don't need to go through copy, just end bio */
		do_end_bio(zmeta);
		/* Free the page if it was allocated for partial write */
		if (zmeta->free_page_on_completion)
			__free_page(zmeta->page);
		put_qpace_request_meta(zmeta);
	}

	return;
}

static void zram_copy_success_handler(struct qpace_event_descriptor *ed,
						int ed_index)
{
	struct qpace_request_meta *zmeta = copy_out_queue[ed_index];

	zs_obj_read_end(zmeta->zram->mem_pool, zmeta->handle, zmeta->addr);

	zram_write_finish(zmeta, (ed->size < PAGE_SIZE) ? ed->size : PAGE_SIZE);
	put_qpace_request_meta(zmeta);
}

static void zram_copy_failure_handler(struct qpace_event_descriptor *ed,
						int ed_index)
{
	struct qpace_request_meta *zmeta = copy_out_queue[ed_index];

	zs_obj_read_end(zmeta->zram->mem_pool, zmeta->handle, zmeta->addr);

	pr_err("QPACE: Copy failed! err=%d\n", ed->completion_code);

	zs_free(zmeta->zram->mem_pool, zmeta->handle);
	zram_qpace_req_err_handler(zmeta);
	put_qpace_request_meta(zmeta);
}

static int zram_qpace_swfb(struct zram *zram, struct page *page,
			   u32 index, struct bio *bio,
			   unsigned long start_time)
{
	int ret;

	ret = zram_write_page(zram, page, index);
	if (ret) {
		bio->bi_status = BLK_STS_IOERR;
		goto done;
	}

#ifdef CONFIG_QPACE_INTEGRITY_DEBUG
	/*
	 * Set crc iff lz4 used, since the data might be decompressed succssfully
	 * by QPACE further at later stage, do the check there.
	 *
	 * zram->comp_algs[ZRAM_FALLBACK_COMP] should not be NULL in
	 * zram_qpace_swfb, skip the checking here.
	 */
	if (strcmp(zram->comp_algs[ZRAM_FALLBACK_COMP], "lz4") == 0)
		zram_compute_crc(zram, page, index);
#endif

	slot_lock(zram, index);
	mark_slot_accessed(zram, index);
	slot_unlock(zram, index);

done:
	bio_end_io_acct(bio, start_time);
	bio_endio(bio);
	return ret;
}

static int zram_qpace(void *unused)
{
	int n_comp_entries_consumed;
	int n_copy_entries_consumed;
	bool triggered_copy;

	struct sched_attr attr = {
		.sched_policy = SCHED_NORMAL,
		.sched_nice = -10,
	};

	WARN_ON_ONCE(sched_setattr_nocheck(current, &attr) != 0);

	while (!kthread_should_stop()) {
		qpace_wait_for_tr_consumption(COMPRESS_RING);

		/* ensure qpace alive when queuing requests from pending_list */
		get_qpace();
		pr_debug("compress: compression done\n");

		/*
		 * Multiple zspage_read_locks are held simultaneously across
		 * the compress, copy pipeline (one per queued entry). This
		 * exceeds lockdep's MAX_LOCK_DEPTH (48) when the batch is
		 * large. The pattern is intentional and safe: all locks are
		 * released in the matching copy success/failure handlers
		 * below. Suppress lockdep tracking for this window.
		 */
		lockdep_off();
		/**
		 * Two actions for COMPRESS_RING:
		 * 1. Handle compression success or failure
		 * 2. Enqueue copy requests if required
		 * The event ring should be consumed only after both steps complete.
		 */
		n_comp_entries_consumed = qpace_consume_er(COMPRESS_RING,
							zram_compress_and_copy_handler,
							zram_compress_and_copy_handler);
		pr_debug("compress: consumed %d entries\n", n_comp_entries_consumed);

		/*
		 * No need to protect with queue_lock because COPY operations are
		 * fully serialized:
		 * queue requests, trigger, wait and consume
		 */
		triggered_copy = qpace_trigger_tr(COPY_RING);
		if (!triggered_copy)
			goto free_comp_ring;

		/* The context can sleep now. */
		qpace_wait_for_tr_consumption(COPY_RING);
		n_copy_entries_consumed = qpace_consume_er(COPY_RING, zram_copy_success_handler,
				zram_copy_failure_handler);
		pr_debug("copy: consume %d entries\n", n_copy_entries_consumed);

		qpace_free_tr_er_entries(COPY_RING, n_copy_entries_consumed);
		/* Safe to acquire ref_lock in put_ring() */
		put_ring(COPY_RING, n_copy_entries_consumed);
free_comp_ring:
		lockdep_on();
		qpace_free_tr_er_entries(COMPRESS_RING, n_comp_entries_consumed);
		/*
		 *  Protects comp_control.queue_size and the compression
		 *  queue itself, if we end up placing items into the
		 *  queue from the pending list. Grabbing this lock
		 *  also prevents starvation for the requests coming
		 *  from the pending list, by preventing new
		 *  submissions going to the now-empty compression queue
		 *  until we fully empty the pending list.
		 *
		 *  As get_qpace() called, it is holding wakelock.
		 */
		mutex_lock(&comp_control.queue_lock);
		put_ring(COMPRESS_RING, n_comp_entries_consumed);
		comp_control.queue_size -= n_comp_entries_consumed;
		enqueue_from_pending_list(&comp_control);
		mutex_unlock(&comp_control.queue_lock);
		put_qpace();
	}

	return 0;
}

static struct page *copy_bvec_partial_page(struct zram *zram, struct bio_vec *bvec,
					   u32 index, int offset, struct bio *bio)
{
	struct page *page;
	int ret;

	/* Allocate a temporary page for the full page data */
	page = alloc_page(GFP_NOIO);
	if (!page) {
		pr_err("%s: Failed to allocate temporary page\n", __func__);
		return ERR_PTR(-ENOMEM);
	}

	/* Read the existing page content into temporary page */
	ret = zram_read_page(zram, page, index, NULL);
	if (ret) {
		pr_err("%s: Failed to read existing page, index=%u\n",
		       __func__, index);
		goto out_free_page;
	}

	/* Copy the partial data from bio_vec into the full page at the correct offset */
	memcpy_from_bvec(page_address(page) + offset, bvec);

	return page;

out_free_page:
	__free_page(page);
	return ERR_PTR(ret);
}

static int qpace_zram_submit_bio(struct zram *zram, struct bio *bio)
{
	unsigned long start_time = bio_start_io_acct(bio);
	struct bvec_iter iter = bio->bi_iter;
	struct qpace_request_meta *zmeta;
	bool allow_fallback = zram->comp_algs[ZRAM_FALLBACK_COMP] != NULL;
	int ret = 0;

	if (!QPACE_READY()) {
		pr_err("Qpace probe has not happened yet. Can't submit request.\n");
		WARN_ON_ONCE(1);
		bio->bi_status = BLK_STS_IOERR;
		bio_end_io_acct(bio, start_time);
		bio_endio(bio);
		return -EINVAL;
	}

	do {
		struct page *partial_page = NULL;
		u32 index = iter.bi_sector >> SECTORS_PER_PAGE_SHIFT;
		u32 offset = (iter.bi_sector & (SECTORS_PER_PAGE - 1)) <<
				SECTOR_SHIFT;

		struct bio_vec bv = bio_iter_iovec(bio, iter);

		bv.bv_len = min_t(u32, bv.bv_len, PAGE_SIZE - offset);
		if (bv.bv_len != PAGE_SIZE) {
			pr_debug("%s: Handling partial page write, len=%u, offset=%u\n",
				 __func__, bv.bv_len, offset);
			partial_page = copy_bvec_partial_page(zram, &bv, index, offset, bio);
			if (IS_ERR_OR_NULL(partial_page)) {
				bio->bi_status = BLK_STS_IOERR;
				bio_end_io_acct(bio, start_time);
				ret = PTR_ERR(partial_page);
				break;
			}
		}

		/*
		 * zmeta stands for every page request! which has 1 max refcount
		 * now. Use bio->__bi_remaining for bio refcount instead.
		 */
		bio_inc_remaining(bio);

		/*
		 * GFP_NOWAIT disallows use of the mempool waitqueue.
		 * We have implemented exclusive waitqueue to precisely control
		 * the number of tasks which need to be waken up.
		 * mempool_alloc() also sets __GFP_NOMEMALLOC, so it will not
		 * deplete low memory reserves if called from direct reclaim.
		 */
		if (!(zmeta = mempool_alloc(&zmeta_pool, GFP_NOWAIT))) {
			if (allow_fallback)
				goto sw_fallback;
			while (!(zmeta = mempool_alloc(&zmeta_pool, GFP_NOWAIT)))
				qpace_congestion_wait(HZ/10);
		}

		zmeta->zram = zram;
		zmeta->bio = bio;
		zmeta->bio_acct_start_time = start_time;
		zmeta->handle = -ENOMEM;
		zmeta->page = partial_page ? partial_page : bv.bv_page;
		zmeta->free_page_on_completion = partial_page ? true : false;
		zmeta->bdev_page_index = index;

		ret = comp_request_submit(zmeta);
		if (ret) {
			if (allow_fallback) {
				put_qpace_request_meta(zmeta);
				goto sw_fallback;
			} else {
				zram_qpace_req_err_handler(zmeta);
				put_qpace_request_meta(zmeta);
				break;
			}
		} else {
			goto next;
		}
sw_fallback:
		pr_debug("%s: Falling back to SW compession.\n", __func__);
		ret = zram_qpace_swfb(zram,
				      partial_page ? partial_page : bv.bv_page,
				      index, bio, start_time);
		if (partial_page)
			__free_page(partial_page);

		if (ret)
			break;
next:
		bio_advance_iter_single(bio, &iter, bv.bv_len);
	} while (iter.bi_size);

	if (ret)
		atomic64_inc(&zram->stats.failed_writes);

	/* release original bio refcount */
	bio_endio(bio);
	return ret;
}

static int qpace_zram_urgent_decompress_wrapper(struct zram *zram, struct page *page, u32 index)
{
	struct zcomp_strm *zstrm;
	struct page *straddle_page;
	unsigned long handle;
	unsigned int size;
	void *src, *dst;
	int ret, prio;
	struct zcomp_params *param;
	struct algorithm *algo;
#ifdef CONFIG_QPACE_INTEGRITY_DEBUG
	u32 crc;
	unsigned long pfn;
#endif

	handle = get_slot_handle(zram, index);
	size = get_slot_size(zram, index);
	prio = get_slot_comp_priority(zram, index);

	if (prio > ZRAM_FALLBACK_COMP) {
		/*
		 * CONFIG_ZRAM_MULTI_COMP is enabled and recompression
		 * was used on this page.
		 * Return to SW to carry out decompression accordingly.
		 */
		return -EAGAIN;
	}

	param = &zram->params[ZRAM_PRIMARY_COMP];

	if (!param->drv_data)
		return -EINVAL;

	/*
	 * If SW compression was used on this page,
	 * Go straight to sw decompression if Qpace is using lzq or
	 * if sw-lz4 was not used.
	 */
	if (prio == ZRAM_FALLBACK_COMP &&
	    (param->level == LZQ_ALGORITHM ||
	    (strcmp(zram->comp_algs[ZRAM_FALLBACK_COMP], "lz4") != 0)))
			return -EAGAIN;

	algo = (struct algorithm *)param->drv_data;
	zstrm = zcomp_stream_get(zram->comps[ZRAM_PRIMARY_COMP]);
	straddle_page = vmalloc_to_page(zstrm->local_copy);
	src = zs_obj_read_begin(zram->mem_pool, handle, page_address(straddle_page));
	dst = kmap_local_page(page);

	pr_debug("%d: About to urgent-decomp: src: %p, dest: %p, size: %x!\n",
		current->pid, src, dst, size);
	ret = qpace_urgent_decompress(virt_to_phys(src), virt_to_phys(dst), size, algo);
#ifdef CONFIG_QPACE_INTEGRITY_DEBUG
	if (ret > 0) {
		/* successfully decompressed by QPACE, do CRC check*/
		crc = crc32_le(0, dst, PAGE_SIZE);
		if (zram_get_crc(zram, index) != crc) {
			pfn = page_to_pfn(page);
			panic("zram_read_from_zspool: CRC check failed, dst pfn 0x%lx!\n", pfn);
		}
	}
#endif
	kunmap_local(dst);
	zs_obj_read_end(zram->mem_pool, handle, src);
	zcomp_stream_put(zstrm);

	if (ret > 0) {
		pr_debug("Decompressed: src: %p, dest: %p, size: %x!\n",
			src, dst, size);
		ret = 0;
	} else {
		if (param->level == LZ4_ALGORITHM)
			/* goto sw fallback. */
			return -EAGAIN;
	}

	return ret;
}

static void zram_delete_compress_queue(int page_index)
{
	for (; page_index >= 0; page_index--) {
		__free_page(comp_out_queue.request_arr[page_index].out_page);
		comp_out_queue.request_arr[page_index].out_page = NULL;
	}
}

static int zram_init_compress_queue(void)
{
	struct page *page_ptr;
	int page_index;

	for (page_index = 0; page_index < DESCRIPTORS_PER_RING; page_index++) {
		page_ptr = alloc_page(GFP_KERNEL);
		if (!page_ptr) {
			pr_err("qpace mem alloc failed\n");
			goto free_pages;
		}

		comp_out_queue.request_arr[page_index].out_page = page_ptr;
	}
	return 0;

free_pages:
	/* page_index - 1 holds the last allocated page */
	zram_delete_compress_queue(page_index - 1);
	return -ENOMEM;
}

static int qpace_zram_init(struct zram *zram)
{
	static bool use_qpace = true;
	bool sw_fallback_enabled = zram->comp_algs[ZRAM_FALLBACK_COMP] != NULL;
	struct queue_limits *lim = &zram->disk->queue->limits;
	int ret = 0;

#if !IS_ENABLED(CONFIG_QTI_PAGE_COMPRESSION_ENGINE)
	use_qpace = false;
#else
	if (!is_qpace_dev_available())
		use_qpace = false;
#endif

	if (!use_qpace) {
		pr_err("Qpace already being used by a ZRAM device or is not available.\n");
		return -EINVAL;
	}

	if (sw_fallback_enabled) {
		/*
		 * Limit the value of qpace_pool_size to PENDING_THRESHOLD +
		 * DESCRIPTORS_PER_RING if sw_fallback is enabled.
		 * Since compressions will fallback to SW after these many
		 * requests are queued, there is no need having a pool size
		 * larger than this.
		 */
		qpace_pool_size = PENDING_THRESHOLD + DESCRIPTORS_PER_RING;
	}

	ret = mempool_init_kmalloc_pool(&zmeta_pool, qpace_pool_size,
					sizeof(struct qpace_request_meta));
	if (ret) {
		pr_err("zmeta mempool create failed.\n");
		goto out;
	}

	/*
	 * qpace case is asynchronous, need to allocate bio. Increase
	 * bio pool to qpace_pool_size to mitigate bio allocation
	 * delay/pending.
	 */
	ret = mempool_resize(&fs_bio_set.bio_pool, qpace_pool_size);
	if (ret)
		pr_warn("Failed to resize fs_bio_set pool, continuing with default size.\n");

	/* Allocate memory for qpace compress queue */
	ret = zram_init_compress_queue();
	if (ret)
		goto free_mempool;

	qpace_thread = kthread_run(zram_qpace, NULL, "zram_qpace");
	if (IS_ERR(qpace_thread)) {
		pr_err("Failed to create compression thread for qpace!\n");
		ret = -EINVAL;
		goto del_comp_queue;
	}

	use_qpace = false;
	zram->qpace = true;
	lim->features &= ~BLK_FEAT_SYNCHRONOUS;

	return 0;

del_comp_queue:
	zram_delete_compress_queue(DESCRIPTORS_PER_RING - 1);
free_mempool:
	mempool_exit(&zmeta_pool);
out:
	return ret;
}

static void qpace_zram_destroy(struct zram *zram)
{
	pr_debug("Cleaning up qpace resources.\n");
	qpace_complete_events(COMPRESS_RING);
	kthread_stop(qpace_thread);
	qpace_thread = NULL;

	/* Delete qpace compress queue */
	zram_delete_compress_queue(DESCRIPTORS_PER_RING - 1);

	/* remove mempool */
	mempool_exit(&zmeta_pool);
	zram->qpace = false;
}

module_param(qpace_pool_size, uint, 0);
MODULE_PARM_DESC(qpace_pool_size, "fs_bio_set pool size used by QPaCE");
