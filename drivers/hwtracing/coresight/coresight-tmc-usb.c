// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * Description: CoreSight TMC USB driver
 */

#include <linux/of_address.h>
#include <linux/delay.h>
#include <linux/qcom-iommu-util.h>
#include <linux/usb/usb_qdss.h>
#include <linux/time.h>
#include <linux/slab.h>
#include "coresight-tmc-usb.h"
#include "coresight-priv.h"
#include "coresight-common.h"
#include "coresight-tmc.h"

/*
 * USB_BLK_SIZE is the amount of data represented by one byte-counter IRQ,
 * i.e. the threshold programmed into the CSR byte counter. Making this
 * larger (256KB) reduces the byte-cntr interrupt rate, which mitigates
 * edge-triggered IRQ coalescing under high trace bandwidth.
 *
 * USB_WRITE_SIZE is the granularity of each usb_qdss_write() submission.
 * Even though one IRQ now represents USB_BLK_SIZE (256KB) of data, the
 * data is still handed to the USB stack in USB_WRITE_SIZE (64KB) chunks,
 * so the per-request size stays the same as before; only the interrupt
 * frequency changes.
 */
#define USB_BLK_SIZE (256 * 1024)
#define USB_WRITE_SIZE 65536
#define USB_SG_NUM (USB_WRITE_SIZE / PAGE_SIZE)
#define USB_BUF_NUM 255
#define USB_TIME_OUT (5 * HZ)

#define TMC_AXICTL_VALUE	(0xf02)
#define TMC_FFCR_VALUE		(0x133)

/*
 * Period (in jiffies) at which usb_read_work_fn re-derives the number of
 * pending USB_BLK_SIZE blocks from the RWP write pointer and recalibrates
 * irq_cnt. The byte-cntr interrupt is edge-triggered and can be coalesced
 * under high trace bandwidth, so irq_cnt may under-count the data actually
 * written by the ETR. Periodically comparing the RWP offset against the
 * current read offset lets us recover the true pending count without
 * relying solely on the (possibly coalesced) interrupt count.
 */
#define USB_IRQ_CALIB_PERIOD	(HZ * 3)

/**
 * usb_recalibrate_irq_cnt - recompute pending block count from RWP and
 * bump irq_cnt if it has under-counted due to IRQ coalescing.
 * @drvdata: byte counter context.
 *
 * Reads the current RWP offset and computes how many USB_BLK_SIZE blocks
 * are pending between the current read offset and the write pointer. If
 * that number is larger than the current irq_cnt, irq_cnt is raised to
 * match so the reader will drain all of the data that has actually been
 * written.
 */
static void usb_recalibrate_irq_cnt(struct byte_cntr *drvdata)
{
	struct tmc_drvdata *tmcdrvdata = drvdata->tmcdrvdata;
	struct etr_buf *etr_buf = tmcdrvdata->sysfs_buf;
	long w_offset;
	size_t pending;
	int pending_blocks, cur_blocks;

	w_offset = tmc_get_rwp_offset(tmcdrvdata);
	if (w_offset < 0) {
		dev_err_ratelimited(&tmcdrvdata->csdev->dev,
			"%s: RWP offset is invalid\n", __func__);
		return;
	}

	pending = ((w_offset < drvdata->offset) ? etr_buf->size : 0) +
			w_offset - drvdata->offset;

	pending_blocks = pending / USB_BLK_SIZE;

	cur_blocks = atomic_read(&drvdata->irq_cnt);
	if (pending_blocks > atomic_read(&drvdata->irq_cnt)) {
		dev_dbg(&tmcdrvdata->csdev->dev,
			"recalibrate irq_cnt: %d -> %d (pending %zu bytes)\n",
			cur_blocks, pending_blocks, pending);
		atomic_add(pending_blocks - cur_blocks, &drvdata->irq_cnt);
	}
}

static int usb_bypass_start(struct byte_cntr *byte_cntr_data)
{
	struct tmc_drvdata *tmcdrvdata;

	if (!byte_cntr_data)
		return -ENOMEM;

	tmcdrvdata = byte_cntr_data->tmcdrvdata;
	mutex_lock(&byte_cntr_data->usb_bypass_lock);

	dev_info(&tmcdrvdata->csdev->dev,
			"%s: Start usb bypass\n", __func__);
	if (coresight_get_mode(tmcdrvdata->csdev) != CS_MODE_SYSFS) {
		mutex_unlock(&byte_cntr_data->usb_bypass_lock);
		return -EINVAL;
	}

	/*Ensure usbch is ready*/
	if (!tmcdrvdata->usb_data->usbch) {
		int i;

		for (i = TIMEOUT_US; i > 0; i--) {
			if (tmcdrvdata->usb_data->usbch)
				break;

			if (i - 1)
				udelay(1);
			else {
				dev_err(&tmcdrvdata->csdev->dev,
					"timeout while waiting usbch to be ready\n");
				mutex_unlock(&byte_cntr_data->usb_bypass_lock);
				return -EAGAIN;
			}
		}
	}
	atomic_set(&byte_cntr_data->usb_free_buf, USB_BUF_NUM);

	byte_cntr_data->read_active = true;
	tmcdrvdata->usb_data->etr_enabled_usb_dis = false;
	mutex_unlock(&byte_cntr_data->usb_bypass_lock);

	return 0;
}

static void usb_bypass_stop(struct byte_cntr *byte_cntr_data)
{
	if (!byte_cntr_data)
		return;

	mutex_lock(&byte_cntr_data->usb_bypass_lock);
	if (byte_cntr_data->read_active)
		byte_cntr_data->read_active = false;
	else {
		mutex_unlock(&byte_cntr_data->usb_bypass_lock);
		return;
	}
	wake_up(&byte_cntr_data->usb_wait_wq);
	pr_info("coresight: stop usb bypass\n");
	byte_cntr_data->rwp_offset = tmc_get_rwp_offset(byte_cntr_data->tmcdrvdata);
	coresight_csr_disable_hbeat(byte_cntr_data->tmcdrvdata->swao_csr);
	coresight_csr_set_byte_cntr(byte_cntr_data->csr, byte_cntr_data->irqctrl_offset, 0);
	dev_dbg(&byte_cntr_data->tmcdrvdata->csdev->dev,
		"USB total size: %lld, total irq: %lld,current irq:%d, offset: %ld, rwp_offset: %ld, drop_data: %lld\n",
		byte_cntr_data->total_size, byte_cntr_data->total_irq,
		atomic_read(&byte_cntr_data->irq_cnt),
		byte_cntr_data->offset,
		byte_cntr_data->rwp_offset,
		byte_cntr_data->tmcdrvdata->usb_data->drop_data_size);
	mutex_unlock(&byte_cntr_data->usb_bypass_lock);

}

static int usb_transfer_small_packet(struct byte_cntr *drvdata, size_t *small_size)
{
	int ret = 0;
	struct tmc_drvdata *tmcdrvdata = drvdata->tmcdrvdata;
	struct etr_buf *etr_buf = tmcdrvdata->sysfs_buf;
	struct qdss_request *usb_req = NULL;
	size_t req_size;
	long actual;
	long w_offset;

	w_offset = tmc_get_rwp_offset(tmcdrvdata);
	if (w_offset < 0) {
		ret = w_offset;
		dev_err_ratelimited(&tmcdrvdata->csdev->dev,
			"%s: RWP offset is invalid\n", __func__);
		goto out;
	}

	if (unlikely(atomic_read(&drvdata->irq_cnt) >
		     tmcdrvdata->usb_data->usb_buf_size / USB_BLK_SIZE)) {
		tmcdrvdata->usb_data->data_overwritten = true;
		dev_err_ratelimited(&tmcdrvdata->csdev->dev, "ETR data is overwritten.\n");
	}

	req_size = ((w_offset < drvdata->offset) ? etr_buf->size : 0) +
				w_offset - drvdata->offset;

	/*
	 * Byte-cntr irq number may mismatch with the data size in ETR sink.
	 * When irq_cnt is 0 and pending data size is more than block size,
	 * calculate the irq_cnt by SW.
	 */
	if (req_size + *small_size >= USB_BLK_SIZE) {
		if (atomic_read(&drvdata->irq_cnt) == 0)
			atomic_set(&drvdata->irq_cnt, (req_size + *small_size)/USB_BLK_SIZE);
		goto out;
	}

	while (req_size > 0) {
		size_t chunk = min_t(size_t, req_size, USB_WRITE_SIZE);

		usb_req = kzalloc(sizeof(*usb_req), GFP_KERNEL);
		if (!usb_req) {
			ret = -EFAULT;
			goto out;
		}

		actual = tmc_etr_buf_get_data(etr_buf, drvdata->offset,
					chunk, &usb_req->buf);

		if (actual <= 0 || actual > req_size) {
			kfree(usb_req);
			usb_req = NULL;
			dev_err_ratelimited(&tmcdrvdata->csdev->dev,
				"%s: Invalid data in ETR\n", __func__);
			ret = -EINVAL;
			goto out;
		}

		usb_req->length = actual;
		drvdata->usb_req = usb_req;
		req_size -= actual;

		if ((drvdata->offset + actual) >=
				tmcdrvdata->sysfs_buf->size)
			drvdata->offset = 0;
		else
			drvdata->offset += actual;

		*small_size += actual;

		if (atomic_read(&drvdata->usb_free_buf) > 0) {
			ret = usb_qdss_write(tmcdrvdata->usb_data->usbch, usb_req);

			if (ret) {
				kfree(usb_req);
				usb_req = NULL;
				drvdata->usb_req = NULL;
				dev_err_ratelimited(&tmcdrvdata->csdev->dev,
					"Write data failed:%d\n", ret);
				goto out;
			}
			drvdata->total_size += actual;
			atomic_dec(&drvdata->usb_free_buf);
		} else {
			dev_err_ratelimited(&tmcdrvdata->csdev->dev,
			"Drop data, offset = %lu, len = %zu\n",
				drvdata->offset, req_size);
			tmcdrvdata->usb_data->drop_data_size += actual;
			kfree(usb_req);
			drvdata->usb_req = NULL;
		}
	}

out:
	return ret;
}

/**
 * usb_wait_for_data - block until a byte-counter IRQ fires or a timeout occurs.
 *
 * For TMC instances with tmc_id set, waits indefinitely (no timeout, no
 * small-packet flush).  For other instances, waits up to USB_TIME_OUT and
 * then flushes any sub-block residual data.
 *
 * Context: workqueue (may sleep)
 *
 * Return:
 *   0        - IRQ fired; caller should process a full block
 *  -EINTR    - interrupted or tracing stopped; caller should exit the loop
 *  -EAGAIN   - timeout handled (small-packet flush attempted); caller should
 *              restart the loop iteration
 *  other < 0 - fatal error from usb_transfer_small_packet(); caller should
 *              return immediately
 */
static int usb_wait_for_data(struct byte_cntr *drvdata, size_t *small_size)
{
	struct tmc_drvdata *tmcdrvdata = drvdata->tmcdrvdata;
	int ret = 0;

	if (tmcdrvdata->tmc_id) {
		ret = wait_event_interruptible(
			drvdata->usb_wait_wq,
			atomic_read(&drvdata->irq_cnt) > 0
			|| coresight_get_mode(tmcdrvdata->csdev) != CS_MODE_SYSFS
			|| tmcdrvdata->out_mode != TMC_ETR_OUT_MODE_USB
			|| !drvdata->read_active);
		if (ret == -ERESTARTSYS
		    || coresight_get_mode(tmcdrvdata->csdev) != CS_MODE_SYSFS
		    || tmcdrvdata->out_mode != TMC_ETR_OUT_MODE_USB
		    || !drvdata->read_active)
			return -EINTR;
		return 0;
	}

	ret = wait_event_interruptible_timeout(
		drvdata->usb_wait_wq,
		atomic_read(&drvdata->irq_cnt) > 0
		|| coresight_get_mode(tmcdrvdata->csdev) != CS_MODE_SYSFS
		|| tmcdrvdata->out_mode != TMC_ETR_OUT_MODE_USB
		|| !drvdata->read_active, USB_TIME_OUT);

	if (ret == -ERESTARTSYS
	    || coresight_get_mode(tmcdrvdata->csdev) != CS_MODE_SYSFS
	    || tmcdrvdata->out_mode != TMC_ETR_OUT_MODE_USB
	    || !drvdata->read_active)
		return -EINTR;

	if (ret == 0) {
		/* Timeout: flush any sub-block residual data */
		ret = usb_transfer_small_packet(drvdata, small_size);
		if (ret && ret != -EAGAIN)
			return ret;
		return -EAGAIN;
	}

	return 0;
}

static void usb_read_work_fn(struct work_struct *work)
{
	int ret, i, seq = 0;
	struct qdss_request *usb_req = NULL;
	size_t block_left, req_size, req_sg_num, small_size = 0;
	long actual;
	ssize_t actual_total = 0;
	char *buf;
	unsigned long next_calib = jiffies + USB_IRQ_CALIB_PERIOD;
	struct byte_cntr *drvdata =
		container_of(work, struct byte_cntr, read_work);
	struct tmc_drvdata *tmcdrvdata = drvdata->tmcdrvdata;
	struct etr_buf *etr_buf = tmcdrvdata->sysfs_buf;

	while (coresight_get_mode(tmcdrvdata->csdev) == CS_MODE_SYSFS
		&& tmcdrvdata->out_mode == TMC_ETR_OUT_MODE_USB) {
		/*
		 * Every USB_IRQ_CALIB_PERIOD recompute the number of pending
		 * blocks from the RWP write pointer and recalibrate irq_cnt.
		 * This recovers any blocks lost to edge-triggered byte-cntr
		 * IRQ coalescing under high trace bandwidth, so the reader
		 * keeps draining all data actually written even if the
		 * interrupt count under-counted.
		 */
		if (time_after_eq(jiffies, next_calib)) {
			usb_recalibrate_irq_cnt(drvdata);
			next_calib = jiffies + USB_IRQ_CALIB_PERIOD;
		}

		if (!atomic_read(&drvdata->irq_cnt)) {
			ret = usb_wait_for_data(drvdata, &small_size);
			if (ret == -EINTR)
				break;
			if (ret == -EAGAIN)
				continue;
			if (ret)
				return;
		}

		if (unlikely(atomic_read(&drvdata->irq_cnt) >
			     tmcdrvdata->usb_data->usb_buf_size / USB_BLK_SIZE)) {
			tmcdrvdata->usb_data->data_overwritten = true;
			dev_err_ratelimited(&tmcdrvdata->csdev->dev, "ETR data is overwritten.\n");
		}

		/*
		 * One byte-cntr IRQ represents USB_BLK_SIZE (256KB) of data.
		 * Rather than submitting the whole block in a single
		 * usb_qdss_write(), split it into USB_WRITE_SIZE (64KB) chunks
		 * and issue one usb_qdss_write() per chunk, keeping each USB
		 * request at the original 64KB while allowing the byte-cntr
		 * IRQ threshold to be larger.
		 */
		block_left = USB_BLK_SIZE - small_size;
		small_size = 0;

		while (block_left > 0) {
			req_size = min_t(size_t, block_left, USB_WRITE_SIZE);
			actual_total = 0;

			seq++;
			req_sg_num = (req_size - 1) / PAGE_SIZE + 1;
			usb_req = kzalloc(sizeof(*usb_req), GFP_KERNEL);
			if (!usb_req)
				continue;
			usb_req->sg = kcalloc(req_sg_num,
				sizeof(*(usb_req->sg)), GFP_KERNEL);
			if (!usb_req->sg) {
				kfree(usb_req);
				usb_req = NULL;
				dev_err(&tmcdrvdata->csdev->dev,
					"memory allocation failed, req_size = %zu\n", req_size);
				continue;
			}

			for (i = 0; i < req_sg_num; i++) {
				actual = tmc_etr_buf_get_data(etr_buf,
							drvdata->offset,
							PAGE_SIZE, &buf);

				if (actual <= 0 || actual > PAGE_SIZE) {
					kfree(usb_req->sg);
					kfree(usb_req);
					usb_req = NULL;
					dev_err_ratelimited(
						&tmcdrvdata->csdev->dev,
						"Invalid data in ETR\n");
					return;
				}

				sg_set_buf(&usb_req->sg[i], buf, actual);

				if (i == 0)
					usb_req->buf = buf;
				if (i == req_sg_num - 1)
					sg_mark_end(&usb_req->sg[i]);

				if ((drvdata->offset + actual) >=
					tmcdrvdata->sysfs_buf->size)
					drvdata->offset = 0;
				else
					drvdata->offset += actual;
				actual_total += actual;
			}

			usb_req->length = actual_total;
			drvdata->usb_req = usb_req;
			usb_req->num_sgs = i;

			if (atomic_read(&drvdata->usb_free_buf) > 0) {
				ret = usb_qdss_write(tmcdrvdata->usb_data->usbch,
						drvdata->usb_req);
				if (ret) {
					kfree(usb_req->sg);
					kfree(usb_req);
					usb_req = NULL;
					drvdata->usb_req = NULL;
					dev_err_ratelimited(
						&tmcdrvdata->csdev->dev,
						"Write data failed:%d\n", ret);
					if (ret == -EAGAIN)
						continue;
					return;
				}
				drvdata->total_size += actual_total;
				atomic_dec(&drvdata->usb_free_buf);

			} else {
				dev_err_ratelimited(&tmcdrvdata->csdev->dev,
				"Drop data, offset = %lu, seq = %d, irq = %d\n",
					drvdata->offset, seq,
					atomic_read(&drvdata->irq_cnt));
				tmcdrvdata->usb_data->drop_data_size += actual_total;
				kfree(usb_req->sg);
				kfree(usb_req);
				drvdata->usb_req = NULL;
			}

			if (actual_total <= 0)
				break;

			block_left -= actual_total;
		}

		if (atomic_read(&drvdata->irq_cnt) > 0)
			atomic_dec(&drvdata->irq_cnt);
	}
	dev_err(&tmcdrvdata->csdev->dev, "TMC has been stopped.\n");
}

static void usb_write_done(struct byte_cntr *drvdata,
				   struct qdss_request *d_req)
{
	atomic_inc(&drvdata->usb_free_buf);
	if (d_req->status)
		pr_err_ratelimited("USB write failed err:%d\n", d_req->status);
	kfree(d_req->sg);
	kfree(d_req);
}

static int usb_bypass_init(struct byte_cntr *byte_cntr_data)
{
	byte_cntr_data->usb_wq = create_singlethread_workqueue("byte-cntr");
	if (!byte_cntr_data->usb_wq)
		return -ENOMEM;

	byte_cntr_data->offset = 0;
	mutex_init(&byte_cntr_data->usb_bypass_lock);
	init_waitqueue_head(&byte_cntr_data->usb_wait_wq);
	atomic_set(&byte_cntr_data->usb_free_buf, USB_BUF_NUM);
	INIT_WORK(&(byte_cntr_data->read_work), usb_read_work_fn);

	return 0;
}

static void usb_notifier(void *priv, unsigned int event, struct qdss_request *d_req,
		  struct usb_qdss_ch *ch)
{
	struct tmc_drvdata *drvdata = priv;
	int ret = 0;

	if (!drvdata)
		return;

	if (drvdata->out_mode != TMC_ETR_OUT_MODE_USB) {
		dev_err(&drvdata->csdev->dev,
		"%s: ETR is not USB mode.\n", __func__);
		return;
	}

	switch (event) {
	case USB_QDSS_CONNECT:
		if (coresight_get_mode(drvdata->csdev) == CS_MODE_DISABLED) {
			dev_err_ratelimited(&drvdata->csdev->dev,
				"%s: ETR is disabled.\n", __func__);
			return;
		}

		if (drvdata->usb_data->etr_enabled_usb_dis)
			tmc_usb_pre_enable(drvdata->usb_data);

		if (drvdata->usb_data->usb_mode == TMC_ETR_USB_SW) {
			ret = usb_bypass_start(drvdata->byte_cntr);
			if (ret < 0)
				return;

			usb_qdss_alloc_req(ch, USB_BUF_NUM);
			queue_work(drvdata->byte_cntr->usb_wq, &(drvdata->byte_cntr->read_work));
		}
		break;

	case USB_QDSS_DISCONNECT:
		if (coresight_get_mode(drvdata->csdev) == CS_MODE_DISABLED) {
			dev_err_ratelimited(&drvdata->csdev->dev,
				 "%s: ETR is disabled.\n", __func__);
			return;
		}

		if (drvdata->usb_data->usb_mode == TMC_ETR_USB_SW) {
			usb_bypass_stop(drvdata->byte_cntr);
			flush_work(&((drvdata->byte_cntr->read_work)));
			usb_qdss_free_req(drvdata->usb_data->usbch);
			drvdata->usb_data->etr_enabled_usb_dis = true;
		}
		break;

	case USB_QDSS_DATA_WRITE_DONE:
		if (drvdata->usb_data->usb_mode == TMC_ETR_USB_SW)
			usb_write_done(drvdata->byte_cntr, d_req);
		break;

	default:
		break;
	}

}

static bool tmc_etr_support_usb_bypass(struct device *dev)
{
	return fwnode_property_present(dev->fwnode, "qcom,sw-usb");
}

int tmc_usb_pre_enable(struct tmc_usb_data *usb_data)
{
	struct tmc_drvdata *tmcdrvdata;
	struct byte_cntr *byte_cntr_data;
	long offset;

	if (!usb_data)
		return -ENOMEM;

	tmcdrvdata = usb_data->tmcdrvdata;
	byte_cntr_data = tmcdrvdata->byte_cntr;
	mutex_lock(&byte_cntr_data->usb_bypass_lock);

	if (usb_data->etr_enabled_usb_dis) {
		offset = tmc_get_rwp_offset(tmcdrvdata);
		if (offset < 0) {
			dev_err(&tmcdrvdata->csdev->dev,
				"%s: invalid rwp offset value\n", __func__);
			mutex_unlock(&byte_cntr_data->usb_bypass_lock);
			return offset;
		}
		byte_cntr_data->offset = offset;
	} else
		byte_cntr_data->offset = 0;

	byte_cntr_data->total_irq = 0;
	usb_data->drop_data_size = 0;
	usb_data->data_overwritten = false;

	atomic_set(&byte_cntr_data->irq_cnt, 0);
	byte_cntr_data->total_size = 0;

	/*
	 * IRQ is a '8- byte' counter and to observe interrupt at
	 * 'block_size' bytes of data
	 */
	coresight_csr_set_byte_cntr(byte_cntr_data->csr,
			byte_cntr_data->irqctrl_offset,
			USB_BLK_SIZE / 8);
	coresight_csr_set_hbeat(tmcdrvdata->swao_csr);

	mutex_unlock(&byte_cntr_data->usb_bypass_lock);

	return 0;
}

int tmc_usb_enable(struct tmc_usb_data *usb_data)
{
	struct tmc_drvdata *tmcdrvdata;

	if (!usb_data)
		return -EINVAL;

	tmcdrvdata = usb_data->tmcdrvdata;
	if (usb_data->usb_mode == TMC_ETR_USB_SW)
		usb_data->usbch = usb_qdss_open(USB_QDSS_CH_SW, tmcdrvdata, usb_notifier);

	if (IS_ERR_OR_NULL(usb_data->usbch)) {
		dev_err(&tmcdrvdata->csdev->dev, "usb_qdss_open failed for qdss.\n");
		return -ENODEV;
	}
	return 0;
}

void tmc_usb_disable(struct tmc_usb_data *usb_data)
{
	struct tmc_drvdata *tmcdrvdata = usb_data->tmcdrvdata;

	if (usb_data->usb_mode == TMC_ETR_USB_SW)
		usb_bypass_stop(tmcdrvdata->byte_cntr);

	if (usb_data->usbch)
		usb_qdss_close(usb_data->usbch);
	else
		dev_err(&tmcdrvdata->csdev->dev, "usb channel is null.\n");
}

int tmc_etr_usb_init(struct device *dev,
		     struct tmc_drvdata *drvdata)
{
	struct tmc_usb_data *usb_data;
	struct byte_cntr *byte_cntr_data;
	int ret;

	usb_data = devm_kzalloc(dev, sizeof(*usb_data), GFP_KERNEL);
	if (!usb_data)
		return -ENOMEM;

	drvdata->usb_data = usb_data;
	drvdata->usb_data->tmcdrvdata = drvdata;
	byte_cntr_data = drvdata->byte_cntr;

	if (tmc_etr_support_usb_bypass(dev)) {
		usb_data->usb_mode = TMC_ETR_USB_SW;
		usb_data->drop_data_size = 0;
		usb_data->data_overwritten = false;
		if (of_property_read_u32(dev->of_node, "qcom,usb-buf-size",
					 &usb_data->usb_buf_size))
			usb_data->usb_buf_size = TMC_ETR_SW_USB_BUF_SIZE;
		if (!byte_cntr_data)
			return -EINVAL;

		ret = usb_bypass_init(byte_cntr_data);
		if (ret)
			return -EINVAL;

		return 0;
	}

	usb_data->usb_mode = TMC_ETR_USB_NONE;
	pr_err("%s: ETR usb property is not configured!\n", dev_name(dev));
	return 0;
}
