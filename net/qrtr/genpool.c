// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/bitfield.h>
#include <linux/genalloc.h>
#include <linux/mailbox_client.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/reboot.h>
#include <linux/sizes.h>
#include <linux/skbuff.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/vmalloc.h>
#include <linux/remoteproc/qcom_rproc.h>
#include "qrtr.h"
#if IS_ENABLED(CONFIG_GUNYAH_CRASH_CLEANER)
#include <linux/gunyah/gunyah_crash_cleaner.h>
#endif

#define MAX_PKT_SZ		SZ_64K
#define LABEL_SIZE		32

#define FIFO_FULL_RESERVE	8
#define FIFO_SIZE		0x4000

#define HDR_KEY_VALUE		0xdead

#define MAGIC_KEY_VALUE		0x495043	/* "IPC" in ASCII */
#define VERSION_VALUE		2
#define FEATURES_VALUE		0

#define MAGIC_MASK		GENMASK(23, 0)
#define VERSION_MASK		GENMASK(31, 24)
#define SIZE_MASK		GENMASK(23, 0)
#define FEATURES_MASK		GENMASK(31, 24)

#define SRAM_HDR_WORD0		0x0
#define SRAM_HDR_WORD1		0x4

#define FIFO_0_START_OFFSET	0x1000
#define FIFO_0_BASE		0x8
#define FIFO_0_SIZE		0xc
#define FIFO_0_TAIL		0x10
#define FIFO_0_HEAD		0x14
#define FIFO_0_NOTIFY		0x18

#define FIFO_1_START_OFFSET	(FIFO_0_START_OFFSET + FIFO_SIZE)
#define FIFO_1_BASE		0x1c
#define FIFO_1_SIZE		0x20
#define FIFO_1_TAIL		0x24
#define FIFO_1_HEAD		0x28
#define FIFO_1_NOTIFY		0x2c

#define HOST_STATE		0x30
#define HOST_EPOCH		0x34
#define DEVICE_STATE		0x38
#define DEVICE_ACK_EPOCH	0x3c

#define IRQ_SETUP_IDX		0
#define IRQ_XFER_IDX		1

#define STATE_WAIT_TIMEOUT	msecs_to_jiffies(1000)

enum {
	GENPOOL_STATE_STOP,
	GENPOOL_STATE_START,
};

enum qrtr_genpool_stop_mode {
	GENPOOL_STOP_NO_WAIT,
	GENPOOL_STOP_SLEEP_WAIT,
};

struct qrtr_genpool_hdr {
	__le16 len;
	__le16 magic;
};

struct qrtr_genpool_ring {
	void *buf;
	size_t len;
	u32 offset;
};

struct qrtr_genpool_pipe {
	__le32 *tail;
	__le32 *head;
	__le32 *read_notify;

	void *fifo;
	size_t length;
};

/**
 * qrtr_genpool_dev - qrtr genpool fifo transport structure
 * @ep: qrtr endpoint specific info
 * @ep_registered: tracks the registration state of the qrtr endpoint
 * @dev: device from platform_device
 * @label: label of the edge on the other side
 * @ring: buf for reading from fifo
 * @rx_pipe: RX genpool fifo specific info
 * @tx_pipe: TX genpool fifo specific info
 * @tx_avail_notify: wait queue for available tx
 * @pool: handle to gen_pool framework
 * @dma_addr: dma_addr of shared fifo
 * @base: base of the shared fifo
 * @size: fifo size
 * @mbox_client: mailbox client signaling
 * @mbox_setup_chan: mailbox channel for setup
 * @mbox_xfer_chan: mailbox channel for transfers
 * @irq_setup: IRQ for signaling completion of fifo setup
 * @irq_setup_label: IRQ name for irq_setup
 * @setup_work: worker to maintain shared memory between edges
 * @setup_lock: lock for setup and cleanup
 * @rebooting: one-way latch set on reboot; blocks any further start
 * @irq_xfer: IRQ for incoming transfers
 * @irq_xfer_label: IRQ name for irq_xfer
 * @state: current state of the local side
 * @lock: lock for updating local state
 * @state_wait: wait queue for specific state
 * @ss_name: subsystem name used for SSR notifier registration
 * @reboot_handler: handle for getting reboot notifications
 * @ssr_handler: handle for getting ssr notifications
 * @ssr_notifier_handle: handle returned from SSR registration
 * @vm_crash_nb: notifier block for VM crash events
 */
struct qrtr_genpool_dev {
	struct qrtr_endpoint ep;
	bool ep_registered;
	struct device *dev;
	const char *label;
	struct qrtr_genpool_ring ring;
	struct qrtr_genpool_pipe rx_pipe;
	struct qrtr_genpool_pipe tx_pipe;
	wait_queue_head_t tx_avail_notify;

	struct gen_pool *pool;
	dma_addr_t dma_addr;
	void *base;
	size_t size;

	struct mbox_client mbox_client;
	struct mbox_chan *mbox_setup_chan;
	struct mbox_chan *mbox_xfer_chan;

	int irq_setup;
	char irq_setup_label[LABEL_SIZE];
	struct work_struct setup_work;
	struct mutex setup_lock; /* lock for setup and cleanup */
	bool rebooting;

	int irq_xfer;
	char irq_xfer_label[LABEL_SIZE];

	u32 state;
	u32 epoch;
	spinlock_t lock; /* lock for local state updates */
	wait_queue_head_t state_wait;

	struct notifier_block reboot_handler;

	const char *ss_name;
	struct notifier_block ssr_handler;
	void *ssr_notifier_handle;

#if defined(CONFIG_ARCH_QTI_VM) && IS_ENABLED(CONFIG_GUNYAH_CRASH_CLEANER)
	struct notifier_block vm_crash_nb;
#endif
};

static void qrtr_genpool_set_state(struct qrtr_genpool_dev *qdev)
{
	*(u32 *)(qdev->base + HOST_STATE) = cpu_to_le32(qdev->state);
	*(u32 *)(qdev->base + HOST_EPOCH) = cpu_to_le32(qdev->epoch);
	dev_info(qdev->dev, "genpool state: %s, epoch: %u\n",
		 qdev->state == GENPOOL_STATE_START ? "START" : "STOP", qdev->epoch);
}

static u32 qrtr_genpool_get_device_state(struct qrtr_genpool_dev *qdev)
{
	return le32_to_cpu(*(u32 *)(qdev->base + DEVICE_STATE));
}

static u32 qrtr_genpool_get_device_ack_epoch(struct qrtr_genpool_dev *qdev)
{
	return le32_to_cpu(*(u32 *)(qdev->base + DEVICE_ACK_EPOCH));
}

static void qrtr_genpool_signal(struct qrtr_genpool_dev *qdev,
				struct mbox_chan *mbox_chan)
{
	mbox_send_message(mbox_chan, NULL);
	mbox_client_txdone(mbox_chan, 0);
}

static void qrtr_genpool_signal_setup(struct qrtr_genpool_dev *qdev)
{
	qrtr_genpool_signal(qdev, qdev->mbox_setup_chan);
}

static void qrtr_genpool_signal_xfer(struct qrtr_genpool_dev *qdev)
{
	qrtr_genpool_signal(qdev, qdev->mbox_xfer_chan);
}

/**
 * qrtr_genpool_tx_write() - write data into the TX ring buffer
 * @pipe: TX pipe descriptor
 * @data: source buffer
 * @count: number of bytes to write
 *
 * Copies @count bytes into the FIFO, wrapping around the end of the buffer
 * if needed. Issues a write barrier before updating the head pointer so the
 * remote side always sees complete data before the updated index.
 */
static void qrtr_genpool_tx_write(struct qrtr_genpool_pipe *pipe, const void *data,
				  size_t count)
{
	size_t len;
	u32 head;

	head = le32_to_cpu(*pipe->head);

	len = min_t(size_t, count, pipe->length - head);
	if (len)
		memcpy_toio(pipe->fifo + head, data, len);

	if (len != count)
		memcpy_toio(pipe->fifo, data + len, count - len);

	head += count;
	if (head >= pipe->length)
		head %= pipe->length;

	/* Ensure ordering of fifo and head update */
	smp_wmb();

	*pipe->head = cpu_to_le32(head);
}

static void qrtr_genpool_clr_tx_notify(struct qrtr_genpool_dev *qdev)
{
	*qdev->tx_pipe.read_notify = 0;
}

static void qrtr_genpool_set_tx_notify(struct qrtr_genpool_dev *qdev)
{
	*qdev->tx_pipe.read_notify = cpu_to_le32(1);
}

/**
 * qrtr_genpool_tx_avail() - return available space in the TX FIFO
 * @pipe: TX pipe descriptor
 *
 * Computes free bytes in the ring buffer. Reserves FIFO_FULL_RESERVE bytes
 * to prevent the head from catching the tail, which would be indistinguishable
 * from an empty FIFO.
 *
 * Return: number of bytes available for writing.
 */
static size_t qrtr_genpool_tx_avail(struct qrtr_genpool_pipe *pipe)
{
	u32 avail;
	u32 head;
	u32 tail;

	head = le32_to_cpu(*pipe->head);
	tail = le32_to_cpu(*pipe->tail);

	if (tail <= head)
		avail = pipe->length - head + tail;
	else
		avail = tail - head;

	if (avail < FIFO_FULL_RESERVE)
		avail = 0;
	else
		avail -= FIFO_FULL_RESERVE;

	return avail;
}

static void qrtr_genpool_wait_for_tx_avail(struct qrtr_genpool_dev *qdev)
{
	qrtr_genpool_set_tx_notify(qdev);
	wait_event_timeout(qdev->tx_avail_notify,
			   qrtr_genpool_tx_avail(&qdev->tx_pipe), 10 * HZ);
}

static void qrtr_genpool_generate_hdr(struct qrtr_genpool_dev *qdev,
				      struct qrtr_genpool_hdr *hdr)
{
	size_t hdr_len = sizeof(*hdr);

	while (qrtr_genpool_tx_avail(&qdev->tx_pipe) < hdr_len)
		qrtr_genpool_wait_for_tx_avail(qdev);

	qrtr_genpool_tx_write(&qdev->tx_pipe, hdr, hdr_len);
};

/**
 * qrtr_genpool_send() - transmit a packet over the genpool FIFO
 * @ep: qrtr endpoint
 * @skb: socket buffer containing the packet
 *
 * Writes a header followed by the payload into the TX FIFO in chunks,
 * waiting for space if the FIFO is full. Signals the remote side after
 * each chunk. Clears the TX notify flag before returning to suppress
 * spurious remote wake-ups.
 *
 * Return: 0 on success, negative errno if linearization fails.
 */
/* from qrtr to genpool fifo */
static int qrtr_genpool_send(struct qrtr_endpoint *ep, struct sk_buff *skb)
{
	struct qrtr_genpool_dev *qdev;
	struct qrtr_genpool_hdr hdr;
	size_t tx_avail;
	int chunk_size;
	int left_size;
	int offset;
	int rc;

	qdev = container_of(ep, struct qrtr_genpool_dev, ep);

	rc = skb_linearize(skb);
	if (rc) {
		kfree_skb(skb);
		return rc;
	}

	hdr.len = cpu_to_le16(skb->len);
	hdr.magic = cpu_to_le16(HDR_KEY_VALUE);
	qrtr_genpool_generate_hdr(qdev, &hdr);

	left_size = skb->len;
	offset = 0;
	while (left_size > 0) {
		tx_avail = qrtr_genpool_tx_avail(&qdev->tx_pipe);
		if (!tx_avail) {
			qrtr_genpool_wait_for_tx_avail(qdev);
			continue;
		}

		if (tx_avail < left_size)
			chunk_size = tx_avail;
		else
			chunk_size = left_size;

		qrtr_genpool_tx_write(&qdev->tx_pipe, skb->data + offset,
				      chunk_size);
		offset += chunk_size;
		left_size -= chunk_size;

		qrtr_genpool_signal_xfer(qdev);
	}
	qrtr_genpool_clr_tx_notify(qdev);
	kfree_skb(skb);

	return 0;
}

/**
 * qrtr_genpool_rx_avail() - return bytes available to read from the RX FIFO
 * @pipe: RX pipe descriptor
 *
 * Return: number of unread bytes in the ring buffer.
 */
static size_t qrtr_genpool_rx_avail(struct qrtr_genpool_pipe *pipe)
{
	size_t len;
	u32 head;
	u32 tail;

	head = le32_to_cpu(*pipe->head);
	tail = le32_to_cpu(*pipe->tail);

	if (head < tail)
		len = pipe->length - tail + head;
	else
		len = head - tail;

	if (WARN_ON_ONCE(len > pipe->length))
		len = 0;

	return len;
}

/**
 * qrtr_genpool_rx_advance() - consume bytes from the RX ring buffer
 * @pipe: RX pipe descriptor
 * @count: number of bytes to consume
 *
 * Advances the tail pointer by @count, wrapping around if needed.
 */
static void qrtr_genpool_rx_advance(struct qrtr_genpool_pipe *pipe, size_t count)
{
	u32 tail;

	tail = le32_to_cpu(*pipe->tail);
	tail += count;
	if (tail >= pipe->length)
		tail %= pipe->length;

	*pipe->tail = cpu_to_le32(tail);
}

/**
 * qrtr_genpool_rx_peak() - peek at data in the RX ring buffer without consuming it
 * @pipe: RX pipe descriptor
 * @data: destination buffer
 * @offset: byte offset from the current tail to start reading
 * @count: number of bytes to copy
 *
 * Copies @count bytes starting at tail + @offset, wrapping around if needed.
 * Does not advance the tail pointer.
 */
static void qrtr_genpool_rx_peak(struct qrtr_genpool_pipe *pipe, void *data,
				 unsigned int offset, size_t count)
{
	size_t len;
	u32 tail;

	tail = le32_to_cpu(*pipe->tail);
	tail += offset;
	if (tail >= pipe->length)
		tail %= pipe->length;

	len = min_t(size_t, count, pipe->length - tail);
	if (len)
		memcpy_fromio(data, pipe->fifo + tail, len);

	if (len != count)
		memcpy_fromio(data + len, pipe->fifo, count - len);
}

static bool qrtr_genpool_get_read_notify(struct qrtr_genpool_dev *qdev)
{
	return le32_to_cpu(*qdev->rx_pipe.read_notify);
}

/**
 * qrtr_genpool_read_new() - read the start of a new packet from the RX FIFO
 * @qdev: internal qrtr genpool state variable
 *
 * Reads the packet header to determine payload length, then copies as much
 * of the payload as is currently available. If the full packet is present
 * it is posted to the qrtr stack immediately. Otherwise the partial data
 * and expected length are saved in @qdev->ring for completion by
 * qrtr_genpool_read_frag().
 */
static void qrtr_genpool_read_new(struct qrtr_genpool_dev *qdev)
{
	struct qrtr_genpool_ring *ring = &qdev->ring;
	struct qrtr_genpool_hdr hdr = {0, 0};
	size_t rx_avail;
	size_t pkt_len;
	size_t hdr_len;
	int rc;

	/* copy hdr from rx_pipe and check hdr for pkt size */
	hdr_len = sizeof(hdr);
	qrtr_genpool_rx_peak(&qdev->rx_pipe, &hdr, 0, hdr_len);
	pkt_len = le16_to_cpu(hdr.len);
	if (pkt_len > MAX_PKT_SZ) {
		dev_err(qdev->dev, "invalid pkt_len %zu\n", pkt_len);
		return;
	}
	qrtr_genpool_rx_advance(&qdev->rx_pipe, hdr_len);

	rx_avail = qrtr_genpool_rx_avail(&qdev->rx_pipe);
	if (rx_avail > pkt_len)
		rx_avail = pkt_len;

	qrtr_genpool_rx_peak(&qdev->rx_pipe, ring->buf, 0, rx_avail);
	qrtr_genpool_rx_advance(&qdev->rx_pipe, rx_avail);

	if (rx_avail == pkt_len) {
		rc = qrtr_endpoint_post(&qdev->ep, ring->buf, pkt_len);
		if (rc == -EINVAL)
			dev_err(qdev->dev, "invalid ipcrouter packet\n");
	} else {
		ring->len = pkt_len;
		ring->offset = rx_avail;
	}
}

/**
 * qrtr_genpool_read_frag() - continue reading a partially received packet
 * @qdev: internal qrtr genpool state variable
 *
 * Called when qrtr_genpool_read_new() could not read the full packet.
 * Appends newly available bytes to @qdev->ring.buf. Once the complete
 * packet is received it is posted to the qrtr stack and the ring state
 * is reset.
 */
static void qrtr_genpool_read_frag(struct qrtr_genpool_dev *qdev)
{
	struct qrtr_genpool_ring *ring = &qdev->ring;
	size_t rx_avail;
	int rc;

	rx_avail = qrtr_genpool_rx_avail(&qdev->rx_pipe);
	if (rx_avail + ring->offset > ring->len)
		rx_avail = ring->len - ring->offset;

	qrtr_genpool_rx_peak(&qdev->rx_pipe, ring->buf + ring->offset, 0, rx_avail);
	qrtr_genpool_rx_advance(&qdev->rx_pipe, rx_avail);

	if (rx_avail + ring->offset == ring->len) {
		rc = qrtr_endpoint_post(&qdev->ep, ring->buf, ring->len);
		if (rc == -EINVAL)
			dev_err(qdev->dev, "invalid ipcrouter packet\n");
		ring->offset = 0;
		ring->len = 0;
	} else {
		ring->offset += rx_avail;
	}
}

/**
 * qrtr_genpool_read() - drain all available packets from the RX FIFO
 * @qdev: internal qrtr genpool state variable
 *
 * Called from the xfer IRQ handler. Wakes TX waiters first since the
 * remote reading its RX FIFO (our TX FIFO) may have freed TX space.
 * Dispatches each packet to qrtr_genpool_read_new() or
 * qrtr_genpool_read_frag() depending on whether a partial read is in
 * progress. Signals the remote side if it set the read-notify flag.
 */
static void qrtr_genpool_read(struct qrtr_genpool_dev *qdev)
{
	wake_up_all(&qdev->tx_avail_notify);

	while (qrtr_genpool_rx_avail(&qdev->rx_pipe)) {
		if (qdev->ring.offset)
			qrtr_genpool_read_frag(qdev);
		else
			qrtr_genpool_read_new(qdev);

		if (qrtr_genpool_get_read_notify(qdev))
			qrtr_genpool_signal_xfer(qdev);
	}
}

static void qrtr_genpool_memory_free(struct qrtr_genpool_dev *qdev)
{
	if (!qdev->base)
		return;

	gen_pool_free(qdev->pool, (unsigned long)qdev->base, qdev->size);
	qdev->base = NULL;
	qdev->dma_addr = 0;
	qdev->size = 0;
}

static int qrtr_genpool_memory_alloc(struct qrtr_genpool_dev *qdev)
{
	qdev->size = gen_pool_size(qdev->pool);
	qdev->base = gen_pool_dma_alloc(qdev->pool, qdev->size, &qdev->dma_addr);
	if (!qdev->base) {
		dev_err(qdev->dev, "failed to dma alloc\n");
		return -ENOMEM;
	}

	return 0;
}

static irqreturn_t qrtr_genpool_setup_intr(int irq, void *data)
{
	struct qrtr_genpool_dev *qdev = data;

	schedule_work(&qdev->setup_work);

	return IRQ_HANDLED;
}

static irqreturn_t qrtr_genpool_xfer_intr(int irq, void *data)
{
	struct qrtr_genpool_dev *qdev = data;
	unsigned long flags;

	spin_lock_irqsave(&qdev->lock, flags);
	if (qdev->state != GENPOOL_STATE_START) {
		spin_unlock_irqrestore(&qdev->lock, flags);
		return IRQ_HANDLED;
	}
	spin_unlock_irqrestore(&qdev->lock, flags);

	qrtr_genpool_read(qdev);

	return IRQ_HANDLED;
}

static int qrtr_genpool_irq_init(struct qrtr_genpool_dev *qdev)
{
	struct device *dev = qdev->dev;
	int irq, rc;

	irq = of_irq_get(dev->of_node, IRQ_XFER_IDX);
	if (irq < 0)
		return irq;

	qdev->irq_xfer = irq;
	snprintf(qdev->irq_xfer_label, LABEL_SIZE, "%s-xfer", qdev->label);
	rc = devm_request_irq(dev, qdev->irq_xfer, qrtr_genpool_xfer_intr, IRQF_NO_AUTOEN,
			      qdev->irq_xfer_label, qdev);
	if (rc) {
		dev_err(dev, "failed to request xfer IRQ: %d\n", rc);
		return rc;
	}
	enable_irq_wake(qdev->irq_xfer);

	irq = of_irq_get(dev->of_node, IRQ_SETUP_IDX);
	if (irq < 0)
		return irq;

	qdev->irq_setup = irq;
	snprintf(qdev->irq_setup_label, LABEL_SIZE, "%s-setup", qdev->label);
	rc = devm_request_irq(dev, qdev->irq_setup, qrtr_genpool_setup_intr, IRQF_NO_AUTOEN,
			      qdev->irq_setup_label, qdev);
	if (rc) {
		dev_err(dev, "failed to request setup IRQ: %d\n", rc);
		return rc;
	}
	enable_irq_wake(qdev->irq_setup);

	return 0;
}

static int qrtr_genpool_mbox_init(struct qrtr_genpool_dev *qdev)
{
	struct device *dev = qdev->dev;
	int rc;

	qdev->mbox_client.dev = dev;
	qdev->mbox_client.knows_txdone = true;
	qdev->mbox_setup_chan = mbox_request_channel(&qdev->mbox_client, IRQ_SETUP_IDX);
	if (IS_ERR(qdev->mbox_setup_chan)) {
		rc = PTR_ERR(qdev->mbox_setup_chan);
		if (rc != -EPROBE_DEFER)
			dev_err(dev, "failed to acquire IPC setup channel %d\n", rc);
		return rc;
	}

	qdev->mbox_xfer_chan = mbox_request_channel(&qdev->mbox_client, IRQ_XFER_IDX);
	if (IS_ERR(qdev->mbox_xfer_chan)) {
		rc = PTR_ERR(qdev->mbox_xfer_chan);
		if (rc != -EPROBE_DEFER)
			dev_err(dev, "failed to acquire IPC xfer channel %d\n", rc);
		return rc;
	}

	return 0;
}

/**
 * qrtr_genpool_fifo_init() - initialise the shared-memory FIFO layout
 * @qdev: internal qrtr genpool state variable
 *
 * Writes the magic/version header and FIFO descriptor fields into the
 * shared memory region, then sets up tx_pipe and rx_pipe pointers.
 * FIFO 0 is used for TX (host to device) and FIFO 1 for RX (device to
 * host). The local head and remote tail indices are reset to zero to
 * start from a clean state.
 */
static void qrtr_genpool_fifo_init(struct qrtr_genpool_dev *qdev)
{
	u8 *descs;

	memset(qdev->base, 0, FIFO_0_START_OFFSET);
	descs = qdev->base;
	*(u32 *)(descs + SRAM_HDR_WORD0) =
		cpu_to_le32(FIELD_PREP(MAGIC_MASK, MAGIC_KEY_VALUE) |
				FIELD_PREP(VERSION_MASK, VERSION_VALUE));

	*(u32 *)(descs + SRAM_HDR_WORD1) =
		cpu_to_le32(FIELD_PREP(SIZE_MASK, qdev->size) |
				FIELD_PREP(FEATURES_MASK, FEATURES_VALUE));

	*(u32 *)(descs + FIFO_0_BASE) = FIFO_0_START_OFFSET;
	*(u32 *)(descs + FIFO_0_SIZE) = FIFO_SIZE;
	qdev->tx_pipe.fifo = (u32 *)(descs + FIFO_0_START_OFFSET);
	qdev->tx_pipe.tail = (u32 *)(descs + FIFO_0_TAIL);
	qdev->tx_pipe.head = (u32 *)(descs + FIFO_0_HEAD);
	qdev->tx_pipe.read_notify = (u32 *)(descs + FIFO_0_NOTIFY);
	qdev->tx_pipe.length = FIFO_SIZE;

	*(u32 *)(descs + FIFO_1_BASE) = FIFO_1_START_OFFSET;
	*(u32 *)(descs + FIFO_1_SIZE) = FIFO_SIZE;
	qdev->rx_pipe.fifo = (u32 *)(descs + FIFO_1_START_OFFSET);
	qdev->rx_pipe.tail = (u32 *)(descs + FIFO_1_TAIL);
	qdev->rx_pipe.head = (u32 *)(descs + FIFO_1_HEAD);
	qdev->rx_pipe.read_notify = (u32 *)(descs + FIFO_1_NOTIFY);
	qdev->rx_pipe.length = FIFO_SIZE;

	/* Reset respective index */
	*qdev->tx_pipe.head = 0;
	*qdev->rx_pipe.tail = 0;
}

static int qrtr_genpool_memory_init(struct qrtr_genpool_dev *qdev)
{
	struct device_node *np;

	np = of_parse_phandle(qdev->dev->of_node, "gen-pool", 0);
	if (!np) {
		dev_err(qdev->dev, "failed to parse gen-pool\n");
		return -ENODEV;
	}

	qdev->pool = of_gen_pool_get(np, "qrtr-gen-pool", 0);
	of_node_put(np);
	if (!qdev->pool)
		return -EPROBE_DEFER;

	/* check if pool has any entries */
	if (!gen_pool_avail(qdev->pool))
		return -EPROBE_DEFER;

	return 0;
}

/**
 * qrtr_genpool_setup_work() - worker to maintain shared memory setup state
 * @work: work struct embedded in qrtr_genpool_dev
 *
 * Checks the device state and epoch to decide whether to re-signal the DSP
 * or acknowledge a stop.
 */
static void qrtr_genpool_setup_work(struct work_struct *work)
{
	struct qrtr_genpool_dev *qdev = container_of(work, struct qrtr_genpool_dev, setup_work);
	unsigned long flags;
	u32 device_state, device_ack_epoch;

	mutex_lock(&qdev->setup_lock);

	if (!qdev->base)
		goto unlock;

	spin_lock_irqsave(&qdev->lock, flags);
	device_state = qrtr_genpool_get_device_state(qdev);
	device_ack_epoch = qrtr_genpool_get_device_ack_epoch(qdev);

	if (qdev->state == GENPOOL_STATE_START && device_state == GENPOOL_STATE_STOP &&
	    qdev->epoch != device_ack_epoch)
		qrtr_genpool_signal_setup(qdev);
	else if (qdev->state == GENPOOL_STATE_STOP && device_ack_epoch == qdev->epoch)
		wake_up_all(&qdev->state_wait);

	spin_unlock_irqrestore(&qdev->lock, flags);

unlock:
	mutex_unlock(&qdev->setup_lock);
}

/**
 * qrtr_genpool_start() - start the genpool transport
 * @qdev: internal qrtr genpool state variable
 *
 * Allocates shared memory, initialises the FIFO layout, and registers the
 * qrtr endpoint. The spinlock is released before the memory allocation and
 * all subsequent operations that may sleep. It is re-acquired before
 * updating state and epoch so the transition is atomic with respect to the
 * xfer IRQ handler. Signals the remote side to begin communication.
 *
 * Return: 0 on success, negative errno on failure.
 */
static int qrtr_genpool_start(struct qrtr_genpool_dev *qdev)
{
	unsigned long flags;
	int rc = 0;

	mutex_lock(&qdev->setup_lock);
	spin_lock_irqsave(&qdev->lock, flags);

	if (qdev->state == GENPOOL_STATE_START || qdev->rebooting)
		goto unlock;

	spin_unlock_irqrestore(&qdev->lock, flags);

	rc = qrtr_genpool_memory_alloc(qdev);
	if (rc) {
		dev_err(qdev->dev, "Memory Allocation Failed %d\n", rc);
		goto setup_unlock;
	}

	qrtr_genpool_fifo_init(qdev);

	qdev->ep.xmit = qrtr_genpool_send;
	rc = qrtr_endpoint_register(&qdev->ep, QRTR_EP_NET_ID_AUTO, false, NULL);
	if (rc) {
		dev_err(qdev->dev, "failed to register qrtr endpoint rc%d\n", rc);
		qrtr_genpool_memory_free(qdev);
		goto setup_unlock;
	}
	qdev->ep_registered = true;
	enable_irq(qdev->irq_xfer);

	spin_lock_irqsave(&qdev->lock, flags);

	qdev->state = GENPOOL_STATE_START;
	qdev->epoch++;
	qrtr_genpool_set_state(qdev);
	qrtr_genpool_signal_setup(qdev);

unlock:
	spin_unlock_irqrestore(&qdev->lock, flags);
setup_unlock:
	mutex_unlock(&qdev->setup_lock);
	return rc;
}

/**
 * qrtr_genpool_stop() - stop the genpool transport
 * @qdev: internal qrtr genpool state variable
 * @mode: GENPOOL_STOP_SLEEP_WAIT to wait for DSP acknowledgment,
 *        GENPOOL_STOP_NO_WAIT otherwise (e.g. during SSR when DSP may be unresponsive)
 *
 * If the transport is already stopped, returns immediately. Otherwise,
 * signals the DSP to stop, optionally waits for acknowledgment, then
 * unregisters the qrtr endpoint and frees shared memory.
 */
static void qrtr_genpool_stop(struct qrtr_genpool_dev *qdev, u32 mode)
{
	int rc;
	unsigned long flags;

	mutex_lock(&qdev->setup_lock);
	spin_lock_irqsave(&qdev->lock, flags);

	if (qdev->state == GENPOOL_STATE_STOP) {
		spin_unlock_irqrestore(&qdev->lock, flags);
		mutex_unlock(&qdev->setup_lock);
		return;
	}

	qdev->state = GENPOOL_STATE_STOP;
	qdev->epoch++;
	qrtr_genpool_set_state(qdev);
	qrtr_genpool_signal_setup(qdev);

	if (mode == GENPOOL_STOP_SLEEP_WAIT) {
		mutex_unlock(&qdev->setup_lock);

		rc = wait_event_lock_irq_timeout(qdev->state_wait,
				qrtr_genpool_get_device_ack_epoch(qdev) == qdev->epoch &&
				qrtr_genpool_get_device_state(qdev) == GENPOOL_STATE_STOP,
				qdev->lock,
				STATE_WAIT_TIMEOUT);
		if (!rc)
			dev_warn(qdev->dev,
				 "timed out waiting for %s to acknowledge stop\n",
				 qdev->ss_name);

		spin_unlock_irqrestore(&qdev->lock, flags);
		mutex_lock(&qdev->setup_lock);
	} else {
		spin_unlock_irqrestore(&qdev->lock, flags);
	}

	disable_irq(qdev->irq_xfer);

	if (qdev->ep_registered) {
		qrtr_endpoint_unregister(&qdev->ep);
		qdev->ep_registered = false;
	}

	qrtr_genpool_memory_free(qdev);
	mutex_unlock(&qdev->setup_lock);
}

/**
 * qrtr_genpool_ssr_cb() - SSR notification callback
 * @nb: notifier block registered with the SSR framework
 * @code: SSR event code of type &enum qcom_ssr_notify_type
 * @data: unused
 *
 * Stops the transport on BEFORE_SHUTDOWN and restarts it on AFTER_POWERUP.
 *
 * Return: %NOTIFY_DONE
 */
static int qrtr_genpool_ssr_cb(struct notifier_block *nb,
			       unsigned long code, void *data)
{
	struct qrtr_genpool_dev *qdev = container_of(nb, struct qrtr_genpool_dev, ssr_handler);
	enum qcom_ssr_notify_type ssr_state = (enum qcom_ssr_notify_type)code;

	switch (ssr_state) {
	case QCOM_SSR_BEFORE_SHUTDOWN:
		cancel_work_sync(&qdev->setup_work);
		qrtr_genpool_stop(qdev, GENPOOL_STOP_NO_WAIT);
		dev_info(qdev->dev, "%s SSR: BEFORE_SHUTDOWN, genpool state: %u\n",
			 qdev->ss_name, qdev->state);
		break;
	case QCOM_SSR_AFTER_SHUTDOWN:
		dev_info(qdev->dev, "%s SSR: AFTER_SHUTDOWN, genpool state: %u\n",
			 qdev->ss_name, qdev->state);
		break;
	case QCOM_SSR_BEFORE_POWERUP:
		dev_info(qdev->dev, "%s SSR: BEFORE_POWERUP, genpool state: %u\n",
			 qdev->ss_name, qdev->state);
		break;
	case QCOM_SSR_AFTER_POWERUP:
		cancel_work_sync(&qdev->setup_work);
		qrtr_genpool_start(qdev);
		dev_info(qdev->dev, "%s SSR: AFTER_POWERUP, genpool state: %u\n",
			 qdev->ss_name, qdev->state);
		break;
	}

	return NOTIFY_DONE;
}

/**
 * qrtr_genpool_reboot_cb() - reboot notification callback
 * @nb: notifier block registered with the reboot framework
 * @action: reboot action code, unused
 * @data: unused
 *
 * Stops the transport and frees resources on system reboot.
 *
 * Return: %NOTIFY_DONE
 */
static int qrtr_genpool_reboot_cb(struct notifier_block *nb,
				  unsigned long action, void *data)
{
	struct qrtr_genpool_dev *qdev = container_of(nb, struct qrtr_genpool_dev, reboot_handler);

	mutex_lock(&qdev->setup_lock);
	qdev->rebooting = true;
	mutex_unlock(&qdev->setup_lock);

	cancel_work_sync(&qdev->setup_work);
	qrtr_genpool_stop(qdev, GENPOOL_STOP_SLEEP_WAIT);

	vfree(qdev->ring.buf);
	qdev->ring.buf = NULL;

	return NOTIFY_DONE;
}

#if defined(CONFIG_ARCH_QTI_VM) && IS_ENABLED(CONFIG_GUNYAH_CRASH_CLEANER)
/**
 * qrtr_genpool_vm_crash_cb() - VM crash notification callback
 * @nb: notifier block registered with the Gunyah crash cleaner framework
 * @action: crash event code of type &enum gunyah_crash_event, unused
 * @data: unused
 *
 * Runs in NMI/SDEI context. Signals the CDSP to stop, busy-polls for its
 * acknowledgment, then releases the shared memory back to the PVM so the
 * hypervisor can restart the TVM. Only NMI-safe operations are used.
 *
 * Return: %NOTIFY_DONE
 */
static int qrtr_genpool_vm_crash_cb(struct notifier_block *nb,
				    unsigned long action, void *data)
{
	struct qrtr_genpool_dev *qdev = container_of(nb, struct qrtr_genpool_dev, vm_crash_nb);

	if (qdev->state == GENPOOL_STATE_STOP)
		return NOTIFY_DONE;

	qdev->state = GENPOOL_STATE_STOP;
	qdev->epoch++;
	qrtr_genpool_set_state(qdev);
	qrtr_genpool_signal_setup(qdev);

	/* Busy-poll for CDSP acknowledgment*/
	while (qrtr_genpool_get_device_ack_epoch(qdev) != qdev->epoch ||
	       qrtr_genpool_get_device_state(qdev) != GENPOOL_STATE_STOP)
		cpu_relax();

	/* Release shared memory back to the PVM */
	qrtr_genpool_memory_free(qdev);

	return NOTIFY_DONE;
}

static void qrtr_genpool_register_vm_crash_notifier(struct qrtr_genpool_dev *qdev)
{
	int rc;

	qdev->vm_crash_nb.notifier_call = qrtr_genpool_vm_crash_cb;
	/* Register crash-cleaner notifier to stop genpool transport on VM crash */
	rc = gunyah_crash_cleaner_register(&qdev->vm_crash_nb);
	if (rc)
		pr_err("Failed to register crash cleaner notifier: %d\n", rc);
}

static void qrtr_genpool_unregister_vm_crash_notifier(struct qrtr_genpool_dev *qdev)
{
	gunyah_crash_cleaner_unregister(&qdev->vm_crash_nb);
}
#else
static void qrtr_genpool_register_vm_crash_notifier(struct qrtr_genpool_dev *qdev)
{
}

static void qrtr_genpool_unregister_vm_crash_notifier(struct qrtr_genpool_dev *qdev)
{
}
#endif

/**
 * qrtr_genpool_probe() - Probe a genpool fifo transport
 * @pdev: Platform device corresponding to genpool fifo transport.
 *
 * Return: 0 on success, negative errno on failure.
 */
static int qrtr_genpool_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct qrtr_genpool_dev *qdev;
	int rc;

	qdev = devm_kzalloc(dev, sizeof(*qdev), GFP_KERNEL);
	if (!qdev)
		return -ENOMEM;

	qdev->dev = dev;
	dev_set_drvdata(dev, qdev);

	rc = of_property_read_string(dev->of_node, "label", &qdev->label);
	if (rc < 0)
		qdev->label = dev->of_node->name;

	rc = of_property_read_string(dev->of_node, "ss-name", &qdev->ss_name);
	if (rc < 0) {
		dev_err(dev, "failed to read ss-name property\n");
		return rc;
	}

	qdev->ring.buf = vzalloc(MAX_PKT_SZ);
	if (!qdev->ring.buf)
		return -ENOMEM;

	init_waitqueue_head(&qdev->tx_avail_notify);
	init_waitqueue_head(&qdev->state_wait);
	INIT_WORK(&qdev->setup_work, qrtr_genpool_setup_work);
	mutex_init(&qdev->setup_lock);
	spin_lock_init(&qdev->lock);

	rc = qrtr_genpool_memory_init(qdev);
	if (rc)
		goto err;

	rc = qrtr_genpool_mbox_init(qdev);
	if (rc)
		goto err;

	rc = qrtr_genpool_irq_init(qdev);
	if (rc)
		goto err;

	rc = qrtr_genpool_start(qdev);
	if (rc)
		goto err;

	enable_irq(qdev->irq_setup);

	qdev->reboot_handler.notifier_call = qrtr_genpool_reboot_cb;
	rc = devm_register_reboot_notifier(qdev->dev, &qdev->reboot_handler);
	if (rc) {
		dev_err(qdev->dev, "failed to register reboot notifier rc%d\n", rc);
		goto err;
	}
	dev_info(qdev->dev, "Registered for reboot notifications successfully\n");

	qdev->ssr_handler.notifier_call = qrtr_genpool_ssr_cb;
	qdev->ssr_notifier_handle = qcom_register_ssr_notifier(qdev->ss_name, &qdev->ssr_handler);
	if (IS_ERR(qdev->ssr_notifier_handle)) {
		rc = PTR_ERR(qdev->ssr_notifier_handle);
		dev_err(qdev->dev, "failed to register %s SSR notifier rc%d\n",
			qdev->ss_name, rc);
		qdev->ssr_notifier_handle = NULL;
		goto err;
	}

	dev_info(qdev->dev, "Registered for %s SSR notifications successfully\n",
		 qdev->ss_name);
	dev_info(qdev->dev, "genpool transport probe successful\n");

	qrtr_genpool_register_vm_crash_notifier(qdev);

	return 0;

err:
	qrtr_genpool_stop(qdev, GENPOOL_STOP_NO_WAIT);
	vfree(qdev->ring.buf);

	return rc;
}

static void qrtr_genpool_remove(struct platform_device *pdev)
{
	struct qrtr_genpool_dev *qdev = platform_get_drvdata(pdev);

	if (qdev->ssr_notifier_handle)
		qcom_unregister_ssr_notifier(qdev->ssr_notifier_handle,
					     &qdev->ssr_handler);

	qrtr_genpool_unregister_vm_crash_notifier(qdev);

	cancel_work_sync(&qdev->setup_work);

	qrtr_genpool_stop(qdev, GENPOOL_STOP_NO_WAIT);
	vfree(qdev->ring.buf);
}

static const struct of_device_id qrtr_genpool_match_table[] = {
	{ .compatible = "qcom,qrtr-genpool" },
	{}
};
MODULE_DEVICE_TABLE(of, qrtr_genpool_match_table);

static struct platform_driver qrtr_genpool_driver = {
	.probe = qrtr_genpool_probe,
	.remove = qrtr_genpool_remove,
	.driver = {
		.name = "qcom_genpool_qrtr",
		.of_match_table = qrtr_genpool_match_table,
	 },
};
module_platform_driver(qrtr_genpool_driver);

MODULE_DESCRIPTION("QTI IPC-Router FIFO interface driver");
MODULE_LICENSE("GPL");
