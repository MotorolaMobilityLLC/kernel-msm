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

#include "../../soc/qcom/qpace/qpace.h"

#if IS_ENABLED(CONFIG_QTI_PAGE_COMPRESSION_ENGINE)
#define QPACE_READY() static_branch_likely(&qpace_drv_probed)
#else
#define QPACE_READY()    (false)
#endif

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
	bool queue_non_empty;
	enum ring_vals ring;
	qpace_queue_op qpace_queue_op;
	int (*request_submit)(struct qpace_request_meta *zmeta);
	struct mutex queue_lock;
	struct list_head queue_overflow_list;
	struct mutex queue_overflow_list_lock;
	int overflow_list_count;
	struct qpace_request_queue *output_queue;
	struct completion work_available;
	spinlock_t work_available_lock;
	struct timer_list work_available_timer;
};

/* Compression control */
static struct qpace_request comp_out_arr[DESCRIPTORS_PER_RING];
static struct qpace_request_queue comp_out_queue = {
	.request_arr = comp_out_arr,
};

static DECLARE_WAIT_QUEUE_HEAD(qpace_compress_wait);

static struct task_struct *comp_thread;
static void signal_comp_work_available(struct timer_list *unused);
static int comp_request_submit(struct qpace_request_meta *zmeta);
static int qpace_queue_compress_wrapper(int tr_num, struct page *bio_page,
					struct page *tmp_output_page,
					struct zcomp_params *comp_param);

struct qpace_control comp_control = {
	.queue_size = 0,
	.queue_non_empty = false,
	.ring = COMPRESS_RING,
	.qpace_queue_op = qpace_queue_compress_wrapper,
	.request_submit = comp_request_submit,
	.queue_lock = __MUTEX_INITIALIZER(comp_control.queue_lock),
	.queue_overflow_list = LIST_HEAD_INIT(comp_control.queue_overflow_list),
	.queue_overflow_list_lock = __MUTEX_INITIALIZER(comp_control.queue_overflow_list_lock),
	.overflow_list_count = 0,
	.output_queue = &comp_out_queue,
	.work_available = COMPLETION_INITIALIZER(comp_control.work_available),
	.work_available_lock = __SPIN_LOCK_UNLOCKED(comp_control.work_available_lock),
	.work_available_timer = __TIMER_INITIALIZER(signal_comp_work_available, 0),
};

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

/* after enqueue_from_overflow_list, we get hw slot */
static void clear_qpace_congested(int overflow_consumed)
{
	/*
	 * avoid wake_up*() when no waiters, safe because missing wakeup
	 * one time is fine.
	 */
	if (waitqueue_active(&qpace_compress_wait))
		wake_up_nr(&qpace_compress_wait, overflow_consumed);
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

static void zram_qpace_req_err_handler(struct qpace_request_meta *zmeta)
{
	zmeta->bio->bi_status = BLK_STS_IOERR;
	do_end_bio(zmeta);
	put_qpace_request_meta(zmeta);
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
	timer_delete(&qpace_ctl->work_available_timer);
	if (READ_ONCE(qpace_ctl->queue_non_empty)) {
		WRITE_ONCE(qpace_ctl->queue_non_empty, false);
		complete(&qpace_ctl->work_available);
	}
}

static inline void signal_work_available(struct qpace_control *qpace_ctl)
{
	spin_lock_irq(&qpace_ctl->work_available_lock);
	_signal_work_available(qpace_ctl);
	spin_unlock_irq(&qpace_ctl->work_available_lock);
}

static void signal_comp_work_available(struct timer_list *unused)
{
	signal_work_available(&comp_control);
}

static inline int _zram_req_queue(struct qpace_control *qpace_ctl,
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

	qpace_ctl->output_queue->request_arr[pos].zmeta = zmeta;

	qpace_ctl->queue_size++;

	zram_ring_increment(qpace_ctl->output_queue);

	/*
	 * Trigger compression immediately if the queue is full, queue
	 * delayed work otherwise. Kick compressor wait-queue if not
	 * kicked already.
	 */
	spin_lock_irq(&qpace_ctl->work_available_lock);
	if (qpace_ctl->queue_size == DESCRIPTORS_PER_RING - 1) {
		/*
		 * This case occurs when the timer has just been
		 * triggered, and queue_non_empty hasn’t yet been set to
		 * true by any other queue operation.
		 * Ensure that queue_non_empty is set to true so that
		 * complete() will be invoked.
		 */
		WRITE_ONCE(qpace_ctl->queue_non_empty, true);
		_signal_work_available(qpace_ctl);
	} else if (!READ_ONCE(qpace_ctl->queue_non_empty)) {
		WRITE_ONCE(qpace_ctl->queue_non_empty, true);
		mod_timer(&qpace_ctl->work_available_timer,
			  jiffies + 1);
	}
	spin_unlock_irq(&qpace_ctl->work_available_lock);

	return 0;
}

static void _zram_req_queue_overflow_list_insert(struct qpace_control *qpace_ctl,
						 struct qpace_request_meta *zmeta)
{
	lockdep_assert_held(&qpace_ctl->queue_overflow_list_lock);
	list_add(&zmeta->list_node, &qpace_ctl->queue_overflow_list);
	qpace_ctl->overflow_list_count++;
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

	mutex_lock(&comp_control.queue_lock);
	ret = _zram_req_queue(&comp_control, zmeta);

	if (ret) {
		mutex_lock(&comp_control.queue_overflow_list_lock);
		_zram_req_queue_overflow_list_insert(&comp_control, zmeta);
		mutex_unlock(&comp_control.queue_overflow_list_lock);
	}
	mutex_unlock(&comp_control.queue_lock);

	return 0;
}

static int enqueue_from_overflow_list(struct qpace_control *qpace_ctl)
{
	lockdep_assert_held(&qpace_ctl->queue_lock);
	int consumed = 0;

	/*
	 * Check overflow list. Grab its contents and queue it up,
	 * oldest submissions are at the tail of the list.
	 */
	mutex_lock(&qpace_ctl->queue_overflow_list_lock);

	if (!list_empty(&qpace_ctl->queue_overflow_list)) {
		struct qpace_request_meta *zmeta, *tmp;

		list_for_each_entry_safe_reverse(zmeta, tmp,
				&qpace_ctl->queue_overflow_list,
				list_node) {
			if (qpace_ctl->queue_size == DESCRIPTORS_PER_RING - 1)
				break;

			_zram_req_queue(qpace_ctl, zmeta);
			qpace_ctl->overflow_list_count--;
			list_del(&zmeta->list_node);
			consumed++;
		}
	}
	mutex_unlock(&qpace_ctl->queue_overflow_list_lock);

	return consumed;
}

static void zram_compress_success_handler(struct qpace_event_descriptor *ed, int ed_index)
{

	struct qpace_request_meta *zmeta = comp_out_queue.request_arr[ed_index].zmeta;
	unsigned long rep_word = ed->rep_word;
	u32 index = zmeta->bdev_page_index;
	struct zram *zram = zmeta->zram;
	unsigned long handle;
	unsigned int no_reclaim;
	int ret = 0;

	if (qpace_check_compress_err(ed))
		panic("Compression failed! err=%d, index=%d\n", ed->completion_code, ed_index);

	if (zmeta->bio->bi_status == BLK_STS_IOERR) {
		ret = -EINVAL;
		pr_debug("comp-success-handler, index: %d, bio failed\n", ed_index);
		goto done;
	}

	/* Free memory allocated to this slot (if any) */
	zram_slot_lock(zram, index);
	zram_free_page(zram, index);
	zram_slot_unlock(zram, index);


	if (ed->replication_found) {
		ret = write_same_filled_page(zram, ((rep_word << 32) | rep_word), index);
	} else  if (ed->size >= huge_class_size) {
		no_reclaim = memalloc_noreclaim_save();
		ret = write_incompressible_page(zram, zmeta->page, index);
		memalloc_noreclaim_restore(no_reclaim);
	} else {
		no_reclaim = memalloc_noreclaim_save();
		handle = zs_malloc(zram->mem_pool, ed->size, GFP_NOIO |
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

		zs_obj_write(zram->mem_pool, handle, phys_to_virt(ed->out_addr), ed->size);
		zram_slot_lock(zram, index);
		zram_set_handle(zram, index, handle);
		zram_set_obj_size(zram, index, ed->size);
		zram_slot_unlock(zram, index);

		/* Update stats */
		atomic64_inc(&zram->stats.pages_stored);
		atomic64_add(ed->size, &zram->stats.compr_data_size);
	}

done:
	if (ret) {
		zram_qpace_req_err_handler(zmeta);
		atomic64_inc(&zram->stats.failed_writes);
		return;
	}

	zram_slot_lock(zram, index);
	zram_accessed(zram, index);
	zram_slot_unlock(zram, index);

	do_end_bio(zmeta);
	put_qpace_request_meta(zmeta);
}

static int zram_qpace_comp(void *unused)
{
	bool triggered_compress;
	int n_entries_consumed;
	int overflow_consumed;

	struct sched_attr attr = {
		.sched_policy = SCHED_NORMAL,
		.sched_nice = -10,
	};

	WARN_ON_ONCE(sched_setattr_nocheck(current, &attr) != 0);

	while (!kthread_should_stop()) {
		pr_debug("waiting for comp work\n");
		wait_for_completion(&comp_control.work_available);

		get_qpace();
		pr_debug("kthread: about to kick off compression\n");

		/*
		 * Triggering a ring is not atomic, and must be syncrhonized with
		 * adding items to a ring.
		 */
		mutex_lock(&comp_control.queue_lock);
		triggered_compress = qpace_trigger_tr(COMPRESS_RING);
		mutex_unlock(&comp_control.queue_lock);

		if (!triggered_compress) {
			pr_debug("Nothing to compress!\n");
			goto wait_for_comp_request;
		}

		qpace_wait_for_tr_consumption(COMPRESS_RING, false);

		pr_debug("compression done\n");

		/*
		 * For now, use the same handler for errors to cover compression failures,
		 * which is not a failure case for ZRAM.
		 */

		n_entries_consumed = qpace_consume_er(COMPRESS_RING,
							zram_compress_success_handler,
							zram_compress_success_handler, true);

		/*
		 *  Protects comp_control.queue_size and the compression
		 *  queue itself, if we end up placing items into the
		 *  queue from the overflow list. Grabbing this lock
		 *  also prevents starvation for the requests coming
		 *  from the overflow list, by preventing new
		 *  submissions going to the now-empty compression queue
		 *  until we fully empty the overflow list.
		 */

		mutex_lock(&comp_control.queue_lock);
		comp_control.queue_size -= n_entries_consumed;
		overflow_consumed = enqueue_from_overflow_list(&comp_control);
		mutex_unlock(&comp_control.queue_lock);

		/* get sw slots in overflow_list now, wake up */
		if (overflow_consumed)
			clear_qpace_congested(overflow_consumed);

wait_for_comp_request:
		put_qpace();
	}

	return 0;
}

static int qpace_zram_submit_bio(struct zram *zram, struct bio *bio)
{
	unsigned long start_time = bio_start_io_acct(bio);
	struct bvec_iter iter = bio->bi_iter;
	struct qpace_request_meta *zmeta;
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
		u32 index = iter.bi_sector >> SECTORS_PER_PAGE_SHIFT;
		u32 offset = (iter.bi_sector & (SECTORS_PER_PAGE - 1)) <<
				SECTOR_SHIFT;

		struct bio_vec bv = bio_iter_iovec(bio, iter);

		bv.bv_len = min_t(u32, bv.bv_len, PAGE_SIZE - offset);
		if (bv.bv_len != PAGE_SIZE) {
			pr_err("%s: Offset leads to non-page-sized request\n", __func__);
			bio->bi_status = BLK_STS_IOERR;
			bio_end_io_acct(bio, start_time);
			ret = -EINVAL;
			break;
		}

		/*
		 * GFP_NOWAIT disallows use of the mempool waitqueue.
		 * We have implemented exclusive waitqueue to precisely control
		 * the number of tasks which need to be waken up.
		 * mempool_alloc() also sets __GFP_NOMEMALLOC, so it will not
		 * deplete low memory reserves if called from direct reclaim.
		 */

		while (!(zmeta = mempool_alloc(&zmeta_pool, GFP_NOWAIT)))
			qpace_congestion_wait(HZ/10);

		/*
		 * zmeta stands for every page request! which has 1 max refcount
		 * now. Use bio->__bi_remaining for bio refcount instead.
		 */
		bio_inc_remaining(bio);

		zmeta->zram = zram;
		zmeta->bio = bio;
		zmeta->bio_acct_start_time = start_time;
		zmeta->handle = -ENOMEM;
		zmeta->page = bv.bv_page;
		zmeta->bdev_page_index = index;

		ret = comp_request_submit(zmeta);
		if (ret) {
			zram_qpace_req_err_handler(zmeta);
			break;
		}

		bio_advance_iter_single(bio, &iter, bv.bv_len);
	} while (iter.bi_size);

	if (ret)
		atomic64_inc(&zram->stats.failed_writes);

	/* release original bio refcount */
	bio_endio(bio);
	return ret;

}

static int qpace_zram_urgent_decompress_wrapper(void *src, void *dst, unsigned int size,
						struct zcomp_params *comp_param)
{
	int ret = 0;
	struct algorithm *algo = (struct algorithm *)comp_param->drv_data;

	pr_debug("%d: About to urgent-decomp: src: %p, dest: %p, size: %x!\n",
		current->pid, src, dst, size);
	ret = qpace_urgent_decompress(virt_to_phys(src), virt_to_phys(dst), size, algo);

	if (ret > 0) {
		pr_debug("Decompressed: src: %p, dest: %p, size: %x!\n",
			src, dst, size);
		ret = 0;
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

	if (PAGE_SIZE == SZ_16K) {
		pr_err("16k not yet supported for Qpace. Continue with SW compression only.\n");
		return 0;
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

	comp_thread = kthread_run(zram_qpace_comp, NULL, "zram_comp");
	if (IS_ERR(comp_thread)) {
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
	complete_all(&comp_control.work_available);
	kthread_stop(comp_thread);
	comp_thread = NULL;

	/* Delete qpace compress queue */
	zram_delete_compress_queue(DESCRIPTORS_PER_RING - 1);

	/* remove mempool */
	mempool_exit(&zmeta_pool);
	zram->qpace = false;
}

module_param(qpace_pool_size, uint, 0);
MODULE_PARM_DESC(qpace_pool_size, "fs_bio_set pool size used by QPaCE");
