// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#define pr_fmt(fmt) "gh_rm_polling: " fmt

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/bitfield.h>
#include <linux/errno.h>
#include <linux/atomic.h>
#include <linux/types.h>
#include <asm/gunyah.h>
#include <linux/gunyah/gh_rm_polling.h>
#include <linux/gunyah/gh_rm_drv.h>
#include "gh_rm_drv_private.h"

static atomic_t gh_polling_enabled = ATOMIC_INIT(0);

static inline int gunyah_rm_error_remap(enum gunyah_rm_error rm_error)
{
	switch (rm_error) {
	case GUNYAH_RM_ERROR_OK:
		return 0;
	case GUNYAH_RM_ERROR_UNIMPLEMENTED:
		return -EOPNOTSUPP;
	case GUNYAH_RM_ERROR_NOMEM:
		return -ENOMEM;
	case GUNYAH_RM_ERROR_NORESOURCE:
		return -ENODEV;
	case GUNYAH_RM_ERROR_DENIED:
		return -EPERM;
	case GUNYAH_RM_ERROR_BUSY:
		return -EBUSY;
	case GUNYAH_RM_ERROR_INVALID:
	case GUNYAH_RM_ERROR_ARGUMENT_INVALID:
	case GUNYAH_RM_ERROR_HANDLE_INVALID:
	case GUNYAH_RM_ERROR_VALIDATE_FAILED:
	case GUNYAH_RM_ERROR_MAP_FAILED:
	case GUNYAH_RM_ERROR_MEM_INVALID:
	case GUNYAH_RM_ERROR_MEM_INUSE:
	case GUNYAH_RM_ERROR_MEM_RELEASED:
	case GUNYAH_RM_ERROR_VMID_INVALID:
	case GUNYAH_RM_ERROR_LOOKUP_FAILED:
	case GUNYAH_RM_ERROR_IRQ_INVALID:
	case GUNYAH_RM_ERROR_IRQ_INUSE:
	case GUNYAH_RM_ERROR_IRQ_RELEASED:
		return -EINVAL;
	default:
		return -EBADMSG;
	}
}

static int gunyah_rm_init_message_payload(struct gunyah_rm_message *message,
					  const void *msg, size_t hdr_size,
					  size_t msg_size)
{
	const struct gunyah_rm_rpc_hdr *hdr = msg;
	size_t max_buf_size, payload_size;

	if (msg_size < hdr_size)
		return -EINVAL;

	payload_size = msg_size - hdr_size;

	message->num_fragments = FIELD_GET(RM_RPC_FRAGMENTS_MASK, hdr->type);
	message->fragments_received = 0;

	/* There's not going to be any payload, no need to allocate buffer. */
	if (!payload_size && !message->num_fragments)
		return 0;

	if (message->num_fragments > GUNYAH_RM_MAX_NUM_FRAGMENTS)
		return -EINVAL;

	max_buf_size = payload_size +
		       (message->num_fragments * GUNYAH_RM_PAYLOAD_SIZE);

	message->payload = kzalloc(max_buf_size, GFP_ATOMIC);

	if (!message->payload)
		return -ENOMEM;

	memcpy(message->payload, msg + hdr_size, payload_size);
	message->size = payload_size;
	return 0;
}

static void gunyah_rm_abort_message(struct gunyah_rm *rm)
{
	kfree(rm->active_rx_message->payload);

	switch (rm->active_rx_message->type) {
	case RM_RPC_TYPE_REPLY:
		rm->active_rx_message->reply.ret = -EIO;
		break;
	case RM_RPC_TYPE_NOTIF:
		fallthrough;
	default:
		kfree(rm->active_rx_message);
	}

	rm->active_rx_message = NULL;
}

static void gunyah_rm_process_cont(struct gunyah_rm *rm,
				   struct gunyah_rm_message *message,
				   const void *msg, size_t msg_size)
{
	const struct gunyah_rm_rpc_hdr *hdr = msg;
	size_t payload_size = msg_size - sizeof(*hdr);

	if (!rm->active_rx_message)
		return;

	/*
	 * hdr->fragments and hdr->msg_id preserves the value from first reply
	 * or notif message. To detect mishandling, check it's still intact.
	 */
	if (message->msg_id != le32_to_cpu(hdr->msg_id) ||
	    message->num_fragments !=
		    FIELD_GET(RM_RPC_FRAGMENTS_MASK, hdr->type)) {
		gunyah_rm_abort_message(rm);
		return;
	}

	memcpy(message->payload + message->size, msg + sizeof(*hdr),
	       payload_size);
	message->size += payload_size;
	message->fragments_received++;

	rm->active_rx_message = NULL;
}
static void gunyah_rm_process_reply(struct gunyah_rm *rm, const void *msg,
				    size_t msg_size)
{
	const struct gunyah_rm_rpc_reply_hdr *reply_hdr = msg;
	struct gunyah_rm_message *message;
	u16 seq_id;

	seq_id = le16_to_cpu(reply_hdr->hdr.seq);
	message = xa_load(&rm->call_xarray, seq_id);

	if (!message || message->msg_id != le32_to_cpu(reply_hdr->hdr.msg_id))
		return;

	if (rm->active_rx_message) {
		pr_err("Unexpected new reply, still processing an active message\n");
		gunyah_rm_abort_message(rm);
	}

	if (gunyah_rm_init_message_payload(message, msg, sizeof(*reply_hdr),
					   msg_size)) {
		pr_err("Failed to alloc message buffer for sequence %d\n",
		       seq_id);
		/* Send message complete and error the client. */
		message->reply.ret = -ENOMEM;
		return;
	}

	message->reply.rm_error = le32_to_cpu(reply_hdr->err_code);
	rm->active_rx_message = message;

	rm->active_rx_message = NULL;
}

static int gunyah_rm_msgq_send(struct gunyah_rm *rm, size_t size, bool push)
{
	const u64 tx_flags = push ? GUNYAH_HYPERCALL_MSGQ_TX_FLAGS_PUSH : 0;
	enum gunyah_error gunyah_error;
	void *data = &rm->send_msg[0];
	bool ready;

again:
	gunyah_error = gunyah_hypercall_msgq_send(rm->tx_ghrsc.capid, size,
						  data, tx_flags, &ready);

	/* Should never happen because Linux properly tracks the ready-state of the msgq */
	if (WARN_ON(gunyah_error == GUNYAH_ERROR_MSGQUEUE_FULL))
		goto again;

	return gunyah_error_remap(gunyah_error);
}

static int gh_rm_polling_rx(struct gunyah_rm *rm)
{
	enum gunyah_error gunyah_error;
	struct gunyah_rm_rpc_hdr *hdr;
	void *msg = &rm->recv_msg[0];
	size_t len;
	bool ready;

	gunyah_error = gunyah_hypercall_msgq_recv(
		rm->rx_ghrsc.capid, msg, sizeof(rm->recv_msg), &len, &ready);
	if (gunyah_error != GUNYAH_ERROR_OK) {
		if (gunyah_error != GUNYAH_ERROR_MSGQUEUE_EMPTY) {
			pr_warn("Failed to receive data: %d\n", gunyah_error);
			return -EINVAL;
		} else
			return -EAGAIN;
	}

	if (len < sizeof(*hdr)) {
		pr_err_ratelimited("Too small message received. size=%ld\n",
				   len);
		return -EAGAIN;
	}

	hdr = msg;
	if (hdr->api != RM_RPC_API) {
		pr_err("Unknown RM RPC API version: %x\n", hdr->api);
		return -EINVAL;
	}

	switch (FIELD_GET(RM_RPC_TYPE_MASK, hdr->type)) {
	case RM_RPC_TYPE_REPLY:
		gunyah_rm_process_reply(rm, msg, len);
		break;
	case RM_RPC_TYPE_NOTIF:
		pr_err("RM notify not support in polling mode\n");
		return -EAGAIN;
	case RM_RPC_TYPE_CONTINUATION:
		pr_err("RM CONTINUATION not support in polling mode\n");
		gunyah_rm_process_cont(rm, rm->active_rx_message, msg, len);
		return -EAGAIN;
	default:
		pr_err("Invalid message type (%lu) received\n",
		       FIELD_GET(RM_RPC_TYPE_MASK, hdr->type));
		return -EINVAL;
	}
	return 0;
}

void gh_rm_polling_enable(void)
{
	atomic_set(&gh_polling_enabled, 1);
}
EXPORT_SYMBOL_GPL(gh_rm_polling_enable);

bool gh_rm_polling_is_enabled(void)
{
	return atomic_read(&gh_polling_enabled);
}
EXPORT_SYMBOL_GPL(gh_rm_polling_is_enabled);

static int gunyah_rm_send_request(struct gunyah_rm *rm, u32 message_id,
				  const void *req_buf, size_t req_buf_size,
				  struct gunyah_rm_message *message)
{
	size_t buf_size_remaining = req_buf_size;
	const void *req_buf_curr = req_buf;
	struct gunyah_rm_rpc_hdr *hdr =
		(struct gunyah_rm_rpc_hdr *)&rm->send_msg[0];
	struct gunyah_rm_rpc_hdr hdr_template;
	void *payload = hdr + 1;
	u32 cont_fragments = 0;
	size_t payload_size;
	bool push;
	int ret;

	if (req_buf_size >
	    GUNYAH_RM_MAX_NUM_FRAGMENTS * GUNYAH_RM_PAYLOAD_SIZE) {
		pr_warn("Limit (%lu bytes) exceeded for the maximum message size: %lu\n",
			GUNYAH_RM_MAX_NUM_FRAGMENTS * GUNYAH_RM_PAYLOAD_SIZE,
			req_buf_size);
		dump_stack();
		return -E2BIG;
	}

	if (req_buf_size)
		cont_fragments = (req_buf_size - 1) / GUNYAH_RM_PAYLOAD_SIZE;

	hdr_template.api = RM_RPC_API;
	hdr_template.type = FIELD_PREP(RM_RPC_TYPE_MASK, RM_RPC_TYPE_REQUEST) |
			    FIELD_PREP(RM_RPC_FRAGMENTS_MASK, cont_fragments);
	hdr_template.seq = cpu_to_le16(message->reply.seq);
	hdr_template.msg_id = cpu_to_le32(message_id);

	do {
		*hdr = hdr_template;

		/* Copy payload */
		payload_size = min(buf_size_remaining, GUNYAH_RM_PAYLOAD_SIZE);
		if (req_buf_curr && payload_size) {
			memcpy(payload, req_buf_curr, payload_size);
			req_buf_curr += payload_size;
		}
		buf_size_remaining -= payload_size;

		/* Only the last message should have push flag set */
		push = !buf_size_remaining;
		ret = gunyah_rm_msgq_send(rm, sizeof(*hdr) + payload_size,
					  push);
		if (ret)
			break;

		hdr_template.type =
			FIELD_PREP(RM_RPC_TYPE_MASK, RM_RPC_TYPE_CONTINUATION) |
			FIELD_PREP(RM_RPC_FRAGMENTS_MASK, cont_fragments);
	} while (buf_size_remaining);

	return ret;
}

int gh_rm_polling_call(struct gunyah_rm *rm, u32 message_id,
		       const void *req_buf, size_t req_buf_size,
		       void **resp_buf, size_t *resp_buf_size)
{
	struct gunyah_rm_message message = { 0 };
	u32 seq_id;
	int ret;
	unsigned long flags;

	/* message_id 0 is reserved. req_buf_size implies req_buf is not NULL */
	if (!rm || !message_id || (!req_buf && req_buf_size))
		return -EINVAL;

	message.type = RM_RPC_TYPE_REPLY;
	message.msg_id = message_id;

	/* Allocate a new seq number for this message (atomic) */
	xa_lock_irqsave(&rm->call_xarray, flags);
	ret = __xa_alloc_cyclic(&rm->call_xarray, &seq_id, &message,
				xa_limit_16b, &rm->next_seq, GFP_ATOMIC);
	xa_unlock_irqrestore(&rm->call_xarray, flags);
	if (ret < 0)
		return ret;
	message.reply.seq = lower_16_bits(seq_id);

	/* Send the request to the Resource Manager */
	ret = gunyah_rm_send_request(rm, message_id, req_buf, req_buf_size,
				     &message);
	if (ret < 0) {
		pr_warn("Failed to send request. Error: %d\n", ret);
		goto out;
	}

	/* Poll for response */
	do {
		ret = gh_rm_polling_rx(rm);
	} while (ret == -EAGAIN);

	/* Check for internal (kernel) error waiting for the response */
	if (message.reply.ret) {
		ret = message.reply.ret;
		goto out;
	}

	/* Got a response, did resource manager give us an error? */
	if (message.reply.rm_error != GUNYAH_RM_ERROR_OK) {
		pr_warn("RM rejected message %08x. Error: %d\n", message_id,
			message.reply.rm_error);
		ret = gunyah_rm_error_remap(message.reply.rm_error);
		kfree(message.payload);
		goto out;
	}

	/* Everything looks good, return the payload */
	if (resp_buf_size)
		*resp_buf_size = message.size;

	if (message.size && resp_buf) {
		*resp_buf = message.payload;
	} else {
		/* kfree in case RM sent us multiple fragments but never any data in
		 * those fragments. We would've allocated memory for it, but message.size == 0
		 */
		kfree(message.payload);
	}

out:
	xa_lock_irqsave(&rm->call_xarray, flags);
	(void)__xa_erase(&rm->call_xarray, message.reply.seq);
	xa_unlock_irqrestore(&rm->call_xarray, flags);
	return ret;
}
