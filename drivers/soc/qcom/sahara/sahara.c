// SPDX-License-Identifier: GPL-2.0-only

/* Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries. */

#include <linux/devcoredump.h>
#include <linux/firmware.h>
#include <linux/limits.h>
#include <linux/list.h>
#include <linux/mhi.h>
#include <linux/minmax.h>
#include <linux/mod_devicetable.h>
#include <linux/mutex.h>
#include <linux/overflow.h>
#include <linux/sahara_image_table_ops.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/vmalloc.h>
#include <linux/workqueue.h>

#define SAHARA_HELLO_CMD		0x1  /* Min protocol version 1.0 */
#define SAHARA_HELLO_RESP_CMD		0x2  /* Min protocol version 1.0 */
#define SAHARA_READ_DATA_CMD		0x3  /* Min protocol version 1.0 */
#define SAHARA_END_OF_IMAGE_CMD		0x4  /* Min protocol version 1.0 */
#define SAHARA_DONE_CMD			0x5  /* Min protocol version 1.0 */
#define SAHARA_DONE_RESP_CMD		0x6  /* Min protocol version 1.0 */
#define SAHARA_RESET_CMD		0x7  /* Min protocol version 1.0 */
#define SAHARA_RESET_RESP_CMD		0x8  /* Min protocol version 1.0 */
#define SAHARA_MEM_DEBUG_CMD		0x9  /* Min protocol version 2.0 */
#define SAHARA_MEM_READ_CMD		0xa  /* Min protocol version 2.0 */
#define SAHARA_CMD_READY_CMD		0xb  /* Min protocol version 2.1 */
#define SAHARA_SWITCH_MODE_CMD		0xc  /* Min protocol version 2.1 */
#define SAHARA_EXECUTE_CMD		0xd  /* Min protocol version 2.1 */
#define SAHARA_EXECUTE_RESP_CMD		0xe  /* Min protocol version 2.1 */
#define SAHARA_EXECUTE_DATA_CMD		0xf  /* Min protocol version 2.1 */
#define SAHARA_MEM_DEBUG64_CMD		0x10 /* Min protocol version 2.5 */
#define SAHARA_MEM_READ64_CMD		0x11 /* Min protocol version 2.5 */
#define SAHARA_READ_DATA64_CMD		0x12 /* Min protocol version 2.8 */
#define SAHARA_RESET_STATE_CMD		0x13 /* Min protocol version 2.9 */
#define SAHARA_WRITE_DATA_CMD		0x14 /* Min protocol version 3.0 */

#define SAHARA_PACKET_MAX_SIZE		0xffffU /* MHI_MAX_MTU */
#define SAHARA_TRANSFER_MAX_SIZE	0x80000
#define SAHARA_READ_MAX_SIZE		0xfff0U /* Avoid unaligned requests */
#define SAHARA_NUM_TX_BUF		DIV_ROUND_UP(SAHARA_TRANSFER_MAX_SIZE,\
							SAHARA_PACKET_MAX_SIZE)
#define SAHARA_IMAGE_ID_NONE		U32_MAX

#define SAHARA_VERSION			2
#define SAHARA_SUCCESS			0
#define SAHARA_TABLE_ENTRY_STR_LEN	20

#define SAHARA_MODE_IMAGE_TX_PENDING	0x0
#define SAHARA_MODE_IMAGE_TX_COMPLETE	0x1
#define SAHARA_MODE_MEMORY_DEBUG	0x2
#define SAHARA_MODE_COMMAND		0x3

#define SAHARA_HELLO_LENGTH		0x30
#define SAHARA_READ_DATA_LENGTH		0x14
#define SAHARA_END_OF_IMAGE_LENGTH	0x10
#define SAHARA_DONE_LENGTH		0x8
#define SAHARA_RESET_LENGTH		0x8
#define SAHARA_MEM_DEBUG64_LENGTH	0x18
#define SAHARA_MEM_READ64_LENGTH	0x18

#define SAHARA_COREDUMP_DEFAULT_TIMEOUT_SEC 7200 /* 2 hours */

#define SAHARA_IPC_LOG_PAGES 10 /* use the max */

#if IS_ENABLED(CONFIG_IPC_LOGGING)
#include <linux/ipc_logging.h>

/*
 * Log with dev_*() and, when CONFIG_IPC_LOGGING is enabled, also utilize
 * context->ipc_log. context->mhi_dev must not be NULL. context->ipc_log is NULL safe
 */
#define SAHARA_ERR(context, fmt, ...) do { \
		dev_err(&(context)->mhi_dev->dev, fmt, ##__VA_ARGS__); \
		ipc_log_string((context)->ipc_log, "[E] " fmt, ##__VA_ARGS__); \
	} while (0)

#define SAHARA_WARN(context, fmt, ...) do { \
		dev_warn(&(context)->mhi_dev->dev, fmt, ##__VA_ARGS__); \
		ipc_log_string((context)->ipc_log, "[W] " fmt, ##__VA_ARGS__); \
	} while (0)

#define SAHARA_DBG(context, fmt, ...) do { \
		dev_dbg(&(context)->mhi_dev->dev, fmt, ##__VA_ARGS__); \
		ipc_log_string((context)->ipc_log, "[D] " fmt, ##__VA_ARGS__); \
	} while (0)

#else

#define SAHARA_ERR(context, fmt, ...) dev_err(&(context)->mhi_dev->dev, fmt, ##__VA_ARGS__)
#define SAHARA_WARN(context, fmt, ...) dev_warn(&(context)->mhi_dev->dev, fmt, ##__VA_ARGS__)
#define SAHARA_DBG(context, fmt, ...) dev_dbg(&(context)->mhi_dev->dev, fmt, ##__VA_ARGS__)

#endif /* IS_ENABLED(CONFIG_IPC_LOGGING) */

struct sahara_packet {
	__le32 cmd;
	__le32 length;

	union {
		struct {
			__le32 version;
			__le32 version_compat;
			__le32 max_length;
			__le32 mode;
		} hello;
		struct {
			__le32 version;
			__le32 version_compat;
			__le32 status;
			__le32 mode;
		} hello_resp;
		struct {
			__le32 image;
			__le32 offset;
			__le32 length;
		} read_data;
		struct {
			__le32 image;
			__le32 status;
		} end_of_image;
		struct {
			__le64 table_address;
			__le64 table_length;
		} memory_debug64;
		struct {
			__le64 memory_address;
			__le64 memory_length;
		} memory_read64;
	};
};

struct sahara_debug_table_entry64 {
	__le64	type;
	__le64	address;
	__le64	length;
	char	description[SAHARA_TABLE_ENTRY_STR_LEN];
	char	filename[SAHARA_TABLE_ENTRY_STR_LEN];
};

struct sahara_dump_table_entry {
	u64	type;
	u64	address;
	u64	length;
	char	description[SAHARA_TABLE_ENTRY_STR_LEN];
	char	filename[SAHARA_TABLE_ENTRY_STR_LEN];
};

#define SAHARA_DUMP_V1_MAGIC 0x1234567890abcdef
#define SAHARA_DUMP_V1_VER   1
struct sahara_memory_dump_meta_v1 {
	u64	magic;
	u64	version;
	u64	dump_size;
	u64	table_size;
};

/*
 * Layout of crashdump provided to user via devcoredump
 *              +------------------------------------------+
 *              |             Crashdump Layout             |
 *              | type: struct sahara_memory_dump_meta_v1  |
 *              +------------------------------------------+
 *              |             Crashdump Table              |
 *              | type: array of struct                    |
 *              |       sahara_dump_table_entry            |
 *              |                                          |
 *              |                                          |
 *              +------------------------------------------+
 *              |                Crashdump                 |
 *              |                                          |
 *              |                                          |
 *              |                                          |
 *              |                                          |
 *              |                                          |
 *              +------------------------------------------+
 *
 * First is the metadata header. Userspace can use the magic number to verify
 * the content type, and then check the version for the rest of the format.
 * New versions should keep the magic number location/value, and version
 * location, but increment the version value.
 *
 * For v1, the metadata lists the size of the entire dump (header + table +
 * dump) and the size of the table. Then the dump image table, which describes
 * the contents of the dump. Finally all the images are listed in order, with
 * no deadspace in between. Userspace can use the sizes listed in the image
 * table to reconstruct the individual images.
 */

struct sahara_context {
	struct sahara_packet		*tx[SAHARA_NUM_TX_BUF];
	struct sahara_packet		*rx;
	struct work_struct		fw_work;
	struct work_struct		dump_work;
	struct work_struct		read_data_work;
	struct mhi_device		*mhi_dev;
	const char * const		*image_table;
	u32				table_size;
	u32				active_image_id;
	const struct firmware		*firmware;
	u32				read_data_offset;
	u32				read_data_length;
	bool				non_streaming;
	u64				dump_table_address;
	u64				dump_table_length;
	size_t				rx_size;
	size_t				rx_size_requested;
	void				*mem_dump;
	size_t				mem_dump_sz;
	struct sahara_dump_table_entry	*dump_image;
	u64				dump_image_offset;
	void				*mem_dump_freespace;
	u64				dump_images_left;
	bool				is_mem_dump_mode;
	void				*ipc_log;	/* NULL if CONFIG_IPC_LOGGING disabled */
};

static bool is_streaming(struct sahara_context *context)
{
	return !context->non_streaming;
}

static int sahara_find_image(struct sahara_context *context, u32 image_id)
{
	int ret;

	if (image_id == context->active_image_id)
		return 0;

	if (context->active_image_id != SAHARA_IMAGE_ID_NONE) {
		SAHARA_ERR(context, "image id %u is not valid as %u is active\n",
			image_id, context->active_image_id);
		return -EINVAL;
	}

	if (image_id >= context->table_size || !context->image_table[image_id]) {
		SAHARA_ERR(context, "request for unknown image: %u\n", image_id);
		return -EINVAL;
	}

	/*
	 * This image might be optional. The device may continue without it.
	 * Only the device knows. Suppress error messages that could suggest an
	 * a problem when we were actually able to continue.
	 */
	ret = firmware_request_nowarn(&context->firmware,
				      context->image_table[image_id],
				      &context->mhi_dev->dev);
	if (ret) {
		SAHARA_DBG(context, "request for image id %u / file %s failed %d\n",
			image_id, context->image_table[image_id], ret);
		return ret;
	}

	context->active_image_id = image_id;

	return 0;
}

static void sahara_release_image(struct sahara_context *context)
{
	if (context->active_image_id != SAHARA_IMAGE_ID_NONE)
		release_firmware(context->firmware);
	context->active_image_id = SAHARA_IMAGE_ID_NONE;
}

static void sahara_send_reset(struct sahara_context *context)
{
	int ret;

	SAHARA_DBG(context, "Sending reset\n");

	WRITE_ONCE(context->is_mem_dump_mode, false);
	context->tx[0]->cmd = cpu_to_le32(SAHARA_RESET_CMD);
	context->tx[0]->length = cpu_to_le32(SAHARA_RESET_LENGTH);
	context->read_data_offset = 0;
	WRITE_ONCE(context->read_data_length, 0);

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE, context->tx[0],
			    SAHARA_RESET_LENGTH, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to send reset response %d\n", ret);
}

static void sahara_hello(struct sahara_context *context)
{
	int ret;

	SAHARA_DBG(context,
		   "HELLO cmd received. length:%u version:%u version_compat:%u max_length:%u mode:%u\n",
		le32_to_cpu(context->rx->length),
		le32_to_cpu(context->rx->hello.version),
		le32_to_cpu(context->rx->hello.version_compat),
		le32_to_cpu(context->rx->hello.max_length),
		le32_to_cpu(context->rx->hello.mode));

	if (le32_to_cpu(context->rx->length) != SAHARA_HELLO_LENGTH) {
		SAHARA_ERR(context, "Malformed hello packet - length %u (expected %u)\n",
			le32_to_cpu(context->rx->length), SAHARA_HELLO_LENGTH);
		goto reset;
	}
	if (le32_to_cpu(context->rx->hello.version) != SAHARA_VERSION) {
		SAHARA_ERR(context, "Unsupported hello packet - version %u (expected %u)\n",
			le32_to_cpu(context->rx->hello.version), SAHARA_VERSION);
		goto reset;
	}

	if (le32_to_cpu(context->rx->hello.mode) != SAHARA_MODE_IMAGE_TX_PENDING &&
	    le32_to_cpu(context->rx->hello.mode) != SAHARA_MODE_IMAGE_TX_COMPLETE &&
	    le32_to_cpu(context->rx->hello.mode) != SAHARA_MODE_MEMORY_DEBUG) {
		SAHARA_ERR(context, "Unsupported hello packet - mode %u (expected %u, %u, or %u)\n",
			le32_to_cpu(context->rx->hello.mode), SAHARA_MODE_IMAGE_TX_PENDING,
			SAHARA_MODE_IMAGE_TX_COMPLETE, SAHARA_MODE_MEMORY_DEBUG);
		goto reset;
	}

	context->tx[0]->cmd = cpu_to_le32(SAHARA_HELLO_RESP_CMD);
	context->tx[0]->length = cpu_to_le32(SAHARA_HELLO_LENGTH);
	context->tx[0]->hello_resp.version = cpu_to_le32(SAHARA_VERSION);
	context->tx[0]->hello_resp.version_compat = cpu_to_le32(SAHARA_VERSION);
	context->tx[0]->hello_resp.status = cpu_to_le32(SAHARA_SUCCESS);
	context->tx[0]->hello_resp.mode = context->rx->hello.mode;

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE, context->tx[0],
			    SAHARA_HELLO_LENGTH, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to send hello response %d\n", ret);
	return;

reset:
	sahara_send_reset(context);
}

static int read_data_helper(struct sahara_context *context, int buf_index)
{
	enum mhi_flags mhi_flag;
	u32 pkt_data_len;
	int ret;

	pkt_data_len = min(READ_ONCE(context->read_data_length), SAHARA_PACKET_MAX_SIZE);

	memcpy(context->tx[buf_index],
	       &context->firmware->data[context->read_data_offset],
	       pkt_data_len);

	context->read_data_offset += pkt_data_len;
	WRITE_ONCE(context->read_data_length, READ_ONCE(context->read_data_length) - pkt_data_len);

	if (is_streaming(context) || !READ_ONCE(context->read_data_length))
		mhi_flag = MHI_EOT;
	else
		mhi_flag = MHI_CHAIN;

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE,
			    context->tx[buf_index], pkt_data_len, mhi_flag);
	if (ret) {
		SAHARA_ERR(context, "Unable to send read_data response %d\n", ret);
		return ret;
	}

	return 0;
}

static void sahara_read_data(struct sahara_context *context)
{
	u32 image_id, data_offset, data_len;
	int ret;
	int i;

	SAHARA_DBG(context,
		   "READ_DATA cmd received. length:%u image:%u offset:%u data_length:%u\n",
		le32_to_cpu(context->rx->length),
		le32_to_cpu(context->rx->read_data.image),
		le32_to_cpu(context->rx->read_data.offset),
		le32_to_cpu(context->rx->read_data.length));

	if (le32_to_cpu(context->rx->length) != SAHARA_READ_DATA_LENGTH) {
		SAHARA_ERR(context, "Malformed read_data packet - length %u (expected %u)\n",
			le32_to_cpu(context->rx->length), SAHARA_READ_DATA_LENGTH);
		goto reset;
	}

	image_id = le32_to_cpu(context->rx->read_data.image);
	data_offset = le32_to_cpu(context->rx->read_data.offset);
	data_len = le32_to_cpu(context->rx->read_data.length);

	ret = sahara_find_image(context, image_id);
	if (ret)
		goto reset;

	/*
	 * Image is released when the device is done with it via
	 * SAHARA_END_OF_IMAGE_CMD. sahara_send_reset() will either cause the
	 * device to retry the operation with a modification, or decide to be
	 * done with the image and trigger SAHARA_END_OF_IMAGE_CMD.
	 * release_image() is called from SAHARA_END_OF_IMAGE_CMD. processing
	 * and is not needed here on error.
	 */

	if (!is_streaming(context) && data_len > SAHARA_TRANSFER_MAX_SIZE) {
		SAHARA_ERR(context,
			   "Malformed read_data packet - data len %u exceeds max xfer size %u\n",
			data_len, SAHARA_TRANSFER_MAX_SIZE);
		goto reset;
	}

	if (data_offset >= context->firmware->size) {
		SAHARA_ERR(context,
			   "Malformed read_data packet - data offset %u exceeds file size %zu\n",
			data_offset, context->firmware->size);
		goto reset;
	}

	if (size_add(data_offset, data_len) > context->firmware->size) {
		SAHARA_ERR(context,
			   "Malformed read_data packet - data offset %u and length %u exceeds file size %zu\n",
			data_offset, data_len, context->firmware->size);
		goto reset;
	}

	context->read_data_offset = data_offset;
	WRITE_ONCE(context->read_data_length, data_len);

	if (is_streaming(context)) {
		schedule_work(&context->read_data_work);
		return;
	}

	for (i = 0; i < SAHARA_NUM_TX_BUF && READ_ONCE(context->read_data_length); ++i) {
		ret = read_data_helper(context, i);
		if (ret)
			break;
	}
	return;

reset:
	sahara_send_reset(context);
}

static void sahara_end_of_image(struct sahara_context *context)
{
	int ret;

	SAHARA_DBG(context,
		   "END_OF_IMAGE cmd received. length:%u image:%u status:%u\n",
		le32_to_cpu(context->rx->length),
		le32_to_cpu(context->rx->end_of_image.image),
		le32_to_cpu(context->rx->end_of_image.status));

	if (le32_to_cpu(context->rx->length) != SAHARA_END_OF_IMAGE_LENGTH) {
		SAHARA_ERR(context, "Malformed end_of_image packet - length %u (expected %u)\n",
			le32_to_cpu(context->rx->length), SAHARA_END_OF_IMAGE_LENGTH);
		goto reset;
	}

	if (context->active_image_id != SAHARA_IMAGE_ID_NONE &&
	    le32_to_cpu(context->rx->end_of_image.image) != context->active_image_id) {
		SAHARA_ERR(context,
			   "Malformed end_of_image packet - image %u is not the active image %u\n",
			le32_to_cpu(context->rx->end_of_image.image), context->active_image_id);
		goto reset;
	}

	sahara_release_image(context);

	if (le32_to_cpu(context->rx->end_of_image.status)) {
		SAHARA_ERR(context, "End_of_image error status %u for image %u\n",
			le32_to_cpu(context->rx->end_of_image.status),
			le32_to_cpu(context->rx->end_of_image.image));
		goto reset;
	}

	context->tx[0]->cmd = cpu_to_le32(SAHARA_DONE_CMD);
	context->tx[0]->length = cpu_to_le32(SAHARA_DONE_LENGTH);

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE, context->tx[0],
			    SAHARA_DONE_LENGTH, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to send done response %d\n", ret);
	return;

reset:
	sahara_send_reset(context);
}

static void sahara_memory_debug64(struct sahara_context *context)
{
	int ret;

	SAHARA_DBG(context,
		   "MEMORY DEBUG64 cmd received. length:%u table_address:%#llx table_length:%#llx\n",
		le32_to_cpu(context->rx->length),
		le64_to_cpu(context->rx->memory_debug64.table_address),
		le64_to_cpu(context->rx->memory_debug64.table_length));

	if (le32_to_cpu(context->rx->length) != SAHARA_MEM_DEBUG64_LENGTH) {
		SAHARA_ERR(context, "Malformed memory debug64 packet - length %u (expected %u)\n",
			le32_to_cpu(context->rx->length), SAHARA_MEM_DEBUG64_LENGTH);
		goto reset;
	}

	context->dump_table_address = le64_to_cpu(context->rx->memory_debug64.table_address);
	context->dump_table_length = le64_to_cpu(context->rx->memory_debug64.table_length);

	if (context->dump_table_length % sizeof(struct sahara_debug_table_entry64) != 0 ||
	    !context->dump_table_length) {
		SAHARA_ERR(context,
			   "Malformed memory debug64 packet - table length %llu (must be a non-zero multiple of %zu)\n",
			context->dump_table_length, sizeof(struct sahara_debug_table_entry64));
		goto reset;
	}

	/*
	 * From this point, the protocol flips. We make memory_read requests to
	 * the device, and the device responds with the raw data. If the device
	 * has an error, it will send an End of Image command. First we need to
	 * request the memory dump table so that we know where all the pieces
	 * of the dump are that we can consume.
	 */

	WRITE_ONCE(context->is_mem_dump_mode, true);

	/*
	 * Assume that the table is smaller than our MTU so that we can read it
	 * in one shot. The spec does not put an upper limit on the table, but
	 * no known device will exceed this.
	 */
	if (context->dump_table_length > SAHARA_PACKET_MAX_SIZE) {
		SAHARA_ERR(context,
			   "Memory dump table length %llu exceeds supported size. Discarding dump\n",
			context->dump_table_length);
		goto reset;
	}

	context->tx[0]->cmd = cpu_to_le32(SAHARA_MEM_READ64_CMD);
	context->tx[0]->length = cpu_to_le32(SAHARA_MEM_READ64_LENGTH);
	context->tx[0]->memory_read64.memory_address = cpu_to_le64(context->dump_table_address);
	context->tx[0]->memory_read64.memory_length = cpu_to_le64(context->dump_table_length);

	context->rx_size_requested = context->dump_table_length;

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE, context->tx[0],
			    SAHARA_MEM_READ64_LENGTH, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to send read for dump table %d\n", ret);
	return;

reset:
	sahara_send_reset(context);
}

static void sahara_processing(struct work_struct *work)
{
	struct sahara_context *context = container_of(work, struct sahara_context, fw_work);
	int ret;

	switch (le32_to_cpu(context->rx->cmd)) {
	case SAHARA_HELLO_CMD:
		sahara_hello(context);
		break;
	case SAHARA_READ_DATA_CMD:
		sahara_read_data(context);
		break;
	case SAHARA_END_OF_IMAGE_CMD:
		sahara_end_of_image(context);
		break;
	case SAHARA_DONE_RESP_CMD:
		/* Intentional do nothing as we don't need to exit an app */
		break;
	case SAHARA_RESET_RESP_CMD:
		/* Intentional do nothing as we don't need to exit an app */
		break;
	case SAHARA_MEM_DEBUG64_CMD:
		sahara_memory_debug64(context);
		break;
	default:
		SAHARA_ERR(context, "Unknown command %u\n",
			le32_to_cpu(context->rx->cmd));
		sahara_send_reset(context);
		break;
	}

	ret = mhi_queue_buf(context->mhi_dev, DMA_FROM_DEVICE, context->rx,
			    SAHARA_PACKET_MAX_SIZE, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to requeue rx buf %d\n", ret);
}

static void sahara_discard_reset(struct sahara_context *context)
{
	SAHARA_WARN(context, "Canceling sahara coredump collection and issuing reset on device\n");
	vfree(context->mem_dump);
	context->mem_dump = NULL;
	context->mem_dump_sz = 0;
	context->dump_image = NULL;
	context->mem_dump_freespace = NULL;
	sahara_send_reset(context);
}

static void sahara_parse_dump_table(struct sahara_context *context)
{
	struct sahara_dump_table_entry *image_out_table;
	struct sahara_debug_table_entry64 *dev_table;
	struct sahara_memory_dump_meta_v1 *dump_meta;
	u64 table_nents;
	u64 dump_length;
	u64 mul_bytes;
	int ret;
	u64 i;

	table_nents = context->dump_table_length / sizeof(*dev_table);
	context->dump_images_left = table_nents;
	dump_length = 0;

	dev_table = (struct sahara_debug_table_entry64 *)(context->rx);
	for (i = 0; i < table_nents; ++i) {
		/* Do not trust the device, ensure the strings are terminated */
		dev_table[i].description[SAHARA_TABLE_ENTRY_STR_LEN - 1] = 0;
		dev_table[i].filename[SAHARA_TABLE_ENTRY_STR_LEN - 1] = 0;

		if (check_add_overflow(dump_length,
				       le64_to_cpu(dev_table[i].length),
				       &dump_length)) {
			SAHARA_ERR(context,
				"Dump length overflow at entry %llu, discarding\n", i);
			goto discard_reset;
		}

		SAHARA_DBG(context,
			   "Memory dump table entry %llu type: %llu address: %#llx length: %#llx description: \"%s\" filename \"%s\"\n",
			i,
			le64_to_cpu(dev_table[i].type),
			le64_to_cpu(dev_table[i].address),
			le64_to_cpu(dev_table[i].length),
			dev_table[i].description,
			dev_table[i].filename);
	}

	if (check_add_overflow(dump_length, (u64)sizeof(*dump_meta), &dump_length)) {
		SAHARA_ERR(context,
			"Dump metadata overhead overflow (table_nents=%llu), discarding\n",
			table_nents);
		goto discard_reset;
	}
	if (check_mul_overflow((u64)sizeof(*image_out_table), table_nents, &mul_bytes)) {
		SAHARA_ERR(context,
			"Dump image table size overflow (table_nents=%llu), discarding\n",
			table_nents);
		goto discard_reset;
	}
	if (check_add_overflow(dump_length, mul_bytes, &dump_length)) {
		SAHARA_ERR(context,
			"Dump total length overflow (table_nents=%llu), discarding\n",
			table_nents);
		goto discard_reset;
	}

	/*
	 * Reject a u64 length that would truncate when passed to vzalloc().
	 * This is a no-op on 64-bit builds where size_t is as wide as u64. It
	 * guards 32-bit builds where a u64 length can exceed size_t.
	 */
	if (dump_length > SIZE_MAX) {
		SAHARA_ERR(context,
			"Dump length %llu exceeds SIZE_MAX, discarding\n", dump_length);
		goto discard_reset;
	}

	context->mem_dump_sz = dump_length;
	context->mem_dump = vzalloc(dump_length);
	if (!context->mem_dump) {
		/* vzalloc() already warns, so just note the discarded dump */
		SAHARA_WARN(context,
			 "Discarding coredump of %llu bytes, out of memory\n", dump_length);
		goto discard_reset;
	}

	/* Populate the dump metadata and table for userspace */
	dump_meta = context->mem_dump;
	dump_meta->magic = SAHARA_DUMP_V1_MAGIC;
	dump_meta->version = SAHARA_DUMP_V1_VER;
	dump_meta->dump_size = dump_length;
	dump_meta->table_size = context->dump_table_length;

	image_out_table = context->mem_dump + sizeof(*dump_meta);
	for (i = 0; i < table_nents; ++i) {
		image_out_table[i].type = le64_to_cpu(dev_table[i].type);
		image_out_table[i].address = le64_to_cpu(dev_table[i].address);
		image_out_table[i].length = le64_to_cpu(dev_table[i].length);
		strscpy(image_out_table[i].description, dev_table[i].description,
			SAHARA_TABLE_ENTRY_STR_LEN);
		strscpy(image_out_table[i].filename,
			dev_table[i].filename,
			SAHARA_TABLE_ENTRY_STR_LEN);
	}

	context->mem_dump_freespace = &image_out_table[i];

	/* Done parsing the table, switch to image dump mode */
	context->dump_table_length = 0;

	/* Request the first chunk of the first image */
	context->dump_image = &image_out_table[0];
	dump_length = min_t(u64, context->dump_image->length, SAHARA_READ_MAX_SIZE);
	/* Avoid requesting EOI sized data so that we can identify errors */
	if (dump_length == SAHARA_END_OF_IMAGE_LENGTH)
		dump_length = SAHARA_END_OF_IMAGE_LENGTH / 2;

	context->dump_image_offset = dump_length;

	context->tx[0]->cmd = cpu_to_le32(SAHARA_MEM_READ64_CMD);
	context->tx[0]->length = cpu_to_le32(SAHARA_MEM_READ64_LENGTH);
	context->tx[0]->memory_read64.memory_address = cpu_to_le64(context->dump_image->address);
	context->tx[0]->memory_read64.memory_length = cpu_to_le64(dump_length);

	context->rx_size_requested = dump_length;

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE, context->tx[0],
			    SAHARA_MEM_READ64_LENGTH, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to send read for dump content %d\n", ret);
	return;

discard_reset:
	sahara_discard_reset(context);
}

static ssize_t sahara_coredump_read(char *buffer, loff_t offset, size_t count, void *data,
		size_t datalen)
{
	return memory_read_from_buffer(buffer, count, &offset, data, datalen);
}

static void sahara_coredump_free(void *data)
{
	vfree(data);
}

static void sahara_dump_core(struct sahara_context *context)
{
	void *buf;
	size_t size;

	if (!context->mem_dump || !context->mem_dump_sz) {
		SAHARA_ERR(context, "Invalid coredump\n");
		return;
	}

	/*
	 * Take ownership of the coredump buffer for use with the dev_coredump
	 * subsystem
	 */
	buf = context->mem_dump;
	size = context->mem_dump_sz;
	context->mem_dump = NULL;
	context->mem_dump_sz = 0;

	dev_coredumpm_timeout(context->mhi_dev->mhi_cntrl->cntrl_dev,
			THIS_MODULE,
			buf,
			size,
			GFP_KERNEL,
			sahara_coredump_read,
			sahara_coredump_free,
			secs_to_jiffies(SAHARA_COREDUMP_DEFAULT_TIMEOUT_SEC));
}

static void sahara_parse_dump_image(struct sahara_context *context)
{
	u64 dump_length;
	int ret;

	memcpy(context->mem_dump_freespace, context->rx, context->rx_size);
	context->mem_dump_freespace += context->rx_size;

	if (context->dump_image_offset >= context->dump_image->length) {
		/* Need to move to next image */
		context->dump_image++;
		context->dump_images_left--;
		context->dump_image_offset = 0;

		if (!context->dump_images_left) {
			/* Dump done */
			sahara_dump_core(context);
			sahara_send_reset(context);
			return;
		}
	}

	/* Get next image chunk */
	dump_length = context->dump_image->length - context->dump_image_offset;
	dump_length = min_t(u64, dump_length, SAHARA_READ_MAX_SIZE);
	/* Avoid requesting EOI sized data so that we can identify errors */
	if (dump_length == SAHARA_END_OF_IMAGE_LENGTH)
		dump_length = SAHARA_END_OF_IMAGE_LENGTH / 2;

	context->tx[0]->cmd = cpu_to_le32(SAHARA_MEM_READ64_CMD);
	context->tx[0]->length = cpu_to_le32(SAHARA_MEM_READ64_LENGTH);
	context->tx[0]->memory_read64.memory_address =
		cpu_to_le64(context->dump_image->address + context->dump_image_offset);
	context->tx[0]->memory_read64.memory_length = cpu_to_le64(dump_length);

	context->dump_image_offset += dump_length;
	context->rx_size_requested = dump_length;

	ret = mhi_queue_buf(context->mhi_dev, DMA_TO_DEVICE, context->tx[0],
			    SAHARA_MEM_READ64_LENGTH, MHI_EOT);
	if (ret)
		SAHARA_ERR(context,
			"Unable to send read for dump content %d\n", ret);
}

static void sahara_dump_processing(struct work_struct *work)
{
	struct sahara_context *context = container_of(work, struct sahara_context, dump_work);
	int ret;

	/*
	 * We should get the expected raw data, but if the device has an error
	 * it is supposed to send EOI with an error code.
	 */
	if (context->rx_size != context->rx_size_requested &&
	    context->rx_size != SAHARA_END_OF_IMAGE_LENGTH) {
		SAHARA_ERR(context,
			"Unexpected response to read_data. Expected size: %#zx got: %#zx\n",
			context->rx_size_requested,
			context->rx_size);
		goto discard_reset;
	}

	if (context->rx_size == SAHARA_END_OF_IMAGE_LENGTH &&
	    le32_to_cpu(context->rx->cmd) == SAHARA_END_OF_IMAGE_CMD) {
		SAHARA_ERR(context,
			   "Unexpected EOI response to read_data. Status: %u\n",
			le32_to_cpu(context->rx->end_of_image.status));
		goto discard_reset;
	}

	if (context->rx_size == SAHARA_END_OF_IMAGE_LENGTH &&
	    le32_to_cpu(context->rx->cmd) != SAHARA_END_OF_IMAGE_CMD) {
		SAHARA_ERR(context,
			   "Invalid EOI response to read_data. CMD: %u\n",
			le32_to_cpu(context->rx->cmd));
		goto discard_reset;
	}

	/*
	 * Need to know if we received the dump table, or part of a dump image.
	 * Since we get raw data, we cannot tell from the data itself. Instead,
	 * we use the stored dump_table_length, which we zero after we read and
	 * process the entire table.
	 */
	if (context->dump_table_length)
		sahara_parse_dump_table(context);
	else
		sahara_parse_dump_image(context);

	ret = mhi_queue_buf(context->mhi_dev, DMA_FROM_DEVICE, context->rx,
			    SAHARA_PACKET_MAX_SIZE, MHI_EOT);
	if (ret)
		SAHARA_ERR(context, "Unable to requeue rx buf %d\n", ret);

	return;

discard_reset:
	sahara_discard_reset(context);
}


static void sahara_read_data_processing(struct work_struct *work)
{
	struct sahara_context *context = container_of(work, struct sahara_context, read_data_work);

	read_data_helper(context, 0);
}

#if IS_ENABLED(CONFIG_IPC_LOGGING)

/*
 * Track IPC logs at the driver level, then clean up their context on driver exit. This will keep
 * the logs persistent after the sahara channel has been destroyed. In addition, this avoids any
 * blocking that occurs on ipc log context destroy during device removal when a userspace process
 * is actively reading the file. IPC log creation will always de-duplicate context on the same
 * channel, so the number of elements will be bounded reasonably.
 */
struct sahara_ipc_log_entry {
	void			*ipc_log;
	struct list_head	list;
};

static LIST_HEAD(sahara_ipc_log_list);
static DEFINE_MUTEX(sahara_ipc_log_list_lock);

static int sahara_ipc_log_add(void *ipc_log)
{
	int ret = 0;
	struct sahara_ipc_log_entry *entry;

	mutex_lock(&sahara_ipc_log_list_lock);
	list_for_each_entry(entry, &sahara_ipc_log_list, list) {
		if (entry->ipc_log == ipc_log)
			goto out_unlock;
	}

	entry = kzalloc(sizeof(*entry), GFP_KERNEL);
	if (!entry) {
		ret = -ENOMEM;
		goto out_unlock;
	}

	entry->ipc_log = ipc_log;
	list_add(&entry->list, &sahara_ipc_log_list);

out_unlock:
	mutex_unlock(&sahara_ipc_log_list_lock);
	return ret;
}

static void sahara_ipc_log_destroy_all(void)
{
	struct sahara_ipc_log_entry *entry, *tmp;

	mutex_lock(&sahara_ipc_log_list_lock);
	list_for_each_entry_safe(entry, tmp, &sahara_ipc_log_list, list) {
		list_del(&entry->list);
		ipc_log_context_destroy(entry->ipc_log);
		kfree(entry);
	}
	mutex_unlock(&sahara_ipc_log_list_lock);
}

static void sahara_ipc_log_init(struct sahara_context *context, struct mhi_device *mhi_dev)
{
	int ret;
	void *ipc_log = NULL;

	ipc_log = ipc_log_context_create(SAHARA_IPC_LOG_PAGES, dev_name(&mhi_dev->dev), 0);
	if (!ipc_log) {
		/* This is a non-fatal error. The IPC log API handles NULL context safely */
		dev_warn(&mhi_dev->dev, "Unable to create the IPC log context\n");
		return;
	}

	ret = sahara_ipc_log_add(ipc_log);
	if (ret) {
		/* This is a non-fatal error. The IPC log API handles NULL context safely */
		dev_warn(&mhi_dev->dev, "Unable to track the IPC log context %d\n", ret);
		ipc_log_context_destroy(ipc_log);
		return;
	}

	context->ipc_log = ipc_log;
}

#else

static void sahara_ipc_log_init(struct sahara_context *context, struct mhi_device *mhi_dev)
{
}

static void sahara_ipc_log_destroy_all(void)
{
}

#endif /* IS_ENABLED(CONFIG_IPC_LOGGING) */

static int sahara_mhi_probe(struct mhi_device *mhi_dev, const struct mhi_device_id *id)
{
	const struct sahara_image_table_provider *table_provider = NULL;
	struct sahara_context *context;
	int ret;
	int i;

	context = devm_kzalloc(&mhi_dev->dev, sizeof(*context), GFP_KERNEL);
	if (!context)
		return -ENOMEM;

	context->rx = devm_kzalloc(&mhi_dev->dev, SAHARA_PACKET_MAX_SIZE, GFP_KERNEL);
	if (!context->rx)
		return -ENOMEM;

	context->mhi_dev = mhi_dev;
	sahara_ipc_log_init(context, mhi_dev);

	table_provider = sahara_get_image_table_provider(mhi_dev->mhi_cntrl->name);
	if (table_provider == NULL) {
		SAHARA_ERR(context,
			   "Image table not found for device: %s\n", mhi_dev->mhi_cntrl->name);
		return -EINVAL;
	}

	if (!table_provider->image_table_size || !table_provider->image_table)
		return -EINVAL;

	context->image_table = table_provider->image_table;
	context->table_size = table_provider->image_table_size;
	context->non_streaming = table_provider->non_streaming;

	/*
	 * There are two firmware implementations for READ_DATA handling.
	 * The older "SBL" implementation defines a Sahara transfer size, and
	 * expects that the response is a single transport transfer. If the
	 * FW wants to transfer a file that is larger than the transfer size,
	 * the FW will issue multiple READ_DATA commands. For this
	 * implementation, we need to allocate enough buffers to contain the
	 * entire Sahara transfer size.
	 *
	 * The newer "XBL" implementation does not define a maximum transfer
	 * size and instead expects the data to be streamed over using the
	 * transport level MTU. The FW will issue a single READ_DATA command
	 * of whatever size, and consume multiple transport level transfers
	 * until the expected amount of data is consumed. For this
	 * implementation we only need a single buffer of the transport MTU
	 * but we'll need to be able to use it multiple times for a single
	 * READ_DATA request.
	 *
	 * AIC100 is the SBL implementation and defines SAHARA_TRANSFER_MAX_SIZE
	 * and we need 9x SAHARA_PACKET_MAX_SIZE to cover that. We can use
	 * MHI_CHAIN to link multiple buffers into a single transfer but the
	 * remote side will not consume the buffers until it sees an EOT, thus
	 * we need to allocate enough buffers to put in the tx fifo to cover an
	 * entire READ_DATA request of the max size.
	 *
	 */
	for (i = 0; i < SAHARA_NUM_TX_BUF; ++i) {
		context->tx[i] = devm_kzalloc(&mhi_dev->dev,
					      SAHARA_PACKET_MAX_SIZE,
					      GFP_KERNEL);
		if (!context->tx[i])
			return -ENOMEM;
		if (is_streaming(context))
			break;
	}

	INIT_WORK(&context->fw_work, sahara_processing);
	INIT_WORK(&context->dump_work, sahara_dump_processing);
	INIT_WORK(&context->read_data_work, sahara_read_data_processing);

	context->active_image_id = SAHARA_IMAGE_ID_NONE;
	dev_set_drvdata(&mhi_dev->dev, context);

	ret = mhi_prepare_for_transfer(mhi_dev);
	if (ret)
		return ret;

	ret = mhi_queue_buf(mhi_dev, DMA_FROM_DEVICE, context->rx, SAHARA_PACKET_MAX_SIZE, MHI_EOT);
	if (ret) {
		/*
		 * Cancel any work that may have been scheduled by callbacks during
		 * mhi_prepare_for_transfer
		 */
		cancel_work_sync(&context->fw_work);
		cancel_work_sync(&context->read_data_work);
		cancel_work_sync(&context->dump_work);
		mhi_unprepare_from_transfer(mhi_dev);
		return ret;
	}

	SAHARA_DBG(context, "Probed\n");

	return 0;
}

static void sahara_mhi_remove(struct mhi_device *mhi_dev)
{
	struct sahara_context *context = dev_get_drvdata(&mhi_dev->dev);

	SAHARA_DBG(context, "Removing\n");

	cancel_work_sync(&context->fw_work);
	cancel_work_sync(&context->read_data_work);
	cancel_work_sync(&context->dump_work);
	vfree(context->mem_dump);

	sahara_release_image(context);
	mhi_unprepare_from_transfer(mhi_dev);
}

static void sahara_mhi_ul_xfer_cb(struct mhi_device *mhi_dev, struct mhi_result *mhi_result)
{
	struct sahara_context *context = dev_get_drvdata(&mhi_dev->dev);

	if (!mhi_result->transaction_status && READ_ONCE(context->read_data_length) &&
	    is_streaming(context))
		schedule_work(&context->read_data_work);
}

static void sahara_mhi_dl_xfer_cb(struct mhi_device *mhi_dev, struct mhi_result *mhi_result)
{
	struct sahara_context *context = dev_get_drvdata(&mhi_dev->dev);

	if (!mhi_result->transaction_status) {
		context->rx_size = mhi_result->bytes_xferd;
		if (READ_ONCE(context->is_mem_dump_mode))
			schedule_work(&context->dump_work);
		else
			schedule_work(&context->fw_work);
	}

}

static const struct mhi_device_id sahara_mhi_match_table[] = {
	{ .chan = "SAHARA", },
	{},
};

static struct mhi_driver sahara_mhi_driver = {
	.id_table = sahara_mhi_match_table,
	.remove = sahara_mhi_remove,
	.probe = sahara_mhi_probe,
	.ul_xfer_cb = sahara_mhi_ul_xfer_cb,
	.dl_xfer_cb = sahara_mhi_dl_xfer_cb,
	.driver = {
		.name = "sahara",
	},
};

static int sahara_register(void)
{
	return mhi_driver_register(&sahara_mhi_driver);
}
module_init(sahara_register);

static void sahara_unregister(void)
{
	mhi_driver_unregister(&sahara_mhi_driver);
	sahara_ipc_log_destroy_all();
}
module_exit(sahara_unregister);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Sahara driver");
