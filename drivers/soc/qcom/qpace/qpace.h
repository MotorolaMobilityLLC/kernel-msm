/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

struct qpace_transfer_descriptor {
	uint64_t dst_addr;
	uint64_t src_addr;
	uint64_t size:20;

	uint64_t ed_reserved:44;

	uint32_t crc;
	uint32_t crc_enable:1;
	uint32_t crc_mode:1;
	uint32_t crc_keep:1;

	uint32_t pcm:1;

	uint32_t operation:4;

	uint32_t page_count:6;

	uint32_t sctx:2;
	uint32_t dctx:2;

	uint32_t beosc:1;
	uint32_t bei:1;

	uint32_t rf:1;
	uint32_t wa:1;

	uint32_t event_ring_id:4;

	uint32_t unused_2:4;

	uint32_t pcd:1;

	uint32_t noop:1;
};

struct qpace_event_descriptor {
	uint64_t td_addr;
	uint64_t out_addr;
	uint64_t size:20;

	uint64_t completion_code:4;
	uint64_t tr_ring_id:4;
	uint64_t unused:2;
	uint64_t cycle_bit:1;
	uint64_t replication_found:1;

	uint64_t rep_word:32;

	uint32_t crc;

	uint32_t reserved;
};

enum qpace_llc_state {
	QPACE_LLC_INACTIVE,
	QPACE_LLC_ACTIVE,
};

enum qpace_llc_slice {
	QPACE_LLC_SLICE_COMPRESSION,
	QPACE_LLC_SLICE_DECOMPRESSION,
	QPACE_LLC_NUM_SLICE,
};

struct qpace_llc_handle {
	uint32_t id;
	void *slice;
	enum qpace_llc_state status;
};

struct qpace_llc {
	struct qpace_llc_handle llc_handles[QPACE_LLC_NUM_SLICE];
	bool enable_llc;
};

enum ring_vals {
	COMPRESS_RING,
	COPY_RING,
	NUM_RINGS,
};

struct algorithm {
	char *name;
	uint32_t comp_opcode:4;
	uint32_t decomp_opcode:4;
	uint32_t unused:24;
	int urg_comp_cntxt;
	int urg_decomp_cntxt;
};

enum {
	LZQ_ALGORITHM,
	LZ4_ALGORITHM,
	NUM_ALGORITHMS,
};

extern const struct algorithm algorithms[NUM_ALGORITHMS];

#define RING_SIZE_ORDER 0
#define DESCRIPTOR_SIZE 32
#define DESCRIPTORS_PER_RING ((PAGE_SIZE << RING_SIZE_ORDER) / DESCRIPTOR_SIZE)

typedef void (*process_ed_fn)(struct qpace_event_descriptor *ed, int ed_index);

DECLARE_STATIC_KEY_FALSE(qpace_drv_probed);

#if IS_ENABLED(CONFIG_QTI_PAGE_COMPRESSION_ENGINE)

/**
 * is_valid_qpace_algorithm() - Check if an algorithm is a valid qpace
 * compression algorithm.
 *
 * @algo_name: Algorithm name to check.
 *
 * Returns True if the compression algorithm passed in @algo_name is a
 * valid qpace algorithm. False if it is not.
 */
bool is_valid_qpace_algorithm(const char *algo_name);

/*
 * qpace_urgent_compress() - compress a page
 * @input_addr: Input address of the page to be compressed
 * @output_addr: Address to output the compressed page to
 *
 * Compress a page of PAGE_SIZE bytes and output it to @output_addr.
 *
 * Returns the size of the compressed page in bytes if successful and returns
 * -EINVAL if compression failed.
 */
int qpace_urgent_compress(phys_addr_t input_addr,
			  phys_addr_t output_addr,
			  struct algorithm *algo);


/*
 * qpace_urgent_decompress() - decompress a page that was compressed by QPaCE
 * @input_addr: Input address of the compressed page
 * @output_addr: Address to output the decompressed page to
 * @input_size: size of the compressed input-page
 *
 * Decompressed a compressed page previously compressed by QPaCE. The output is
 * expected to be PAGE_SIZE bytes.
 *
 * Returns the size of the decompressed page in bytes if successful (though the
 * caller should know its page sized), and returns -EINVAL if decompression
 * failed.
 */
int qpace_urgent_decompress(phys_addr_t input_addr,
			    phys_addr_t output_addr,
			    size_t input_size,
			    struct algorithm *algo);

/*
 * qpace_queue_copy() - queue a copy operation
 * @tr_num: The transfer ring to queue the request to
 * @src_addr: Input address of the object to copy
 * @dst_addr: Address to copy the object to
 * @copy_size: Number of bytes to copy
 *
 * Queue a copy request to a chosen transfer ring
 */
int qpace_queue_copy(int tr_num, phys_addr_t src_addr,
		      phys_addr_t dst_addr, size_t copy_size);

/*
 * qpace_queue_compress() - queue a compression operation
 * @tr_num: The transfer ring to queue the request to
 * @src_addr: Input address of the object to copy
 * @dst_addr: Address to copy the object to
 *
 * Queue a compression request to a chosen transfer ring
 */
int qpace_queue_compress(int tr_num, phys_addr_t src_addr,
			 phys_addr_t dst_addr, struct algorithm *algo);

/*
 * qpace_check_compress_err() - check a compression result
 * @ed: The event descriptor of the compression request
 *
 * Return: true if there is error, false otherwise.
 */
bool qpace_check_compress_err(struct qpace_event_descriptor *ed);

/*
 * qpace_trigger_tr() - Have QPaCE process outstanding TD in the transfer ring
 * @tr_num: Transfer ring to have qpace take submissions from for processing
 *
 * Have QPaCE process outstanding transfer descriptors / TDs in the transfer ring,
 * i.e. QPaCE will process the requests submitted from the qpace_queue_* operations.
 * This boils down to updating a HW register that points to the end of the valid
 * in the ring buffer.
 *
 * Return: true if the ring had items to submit / submission was done, false if
 * the ring had no items to submit.
 */
bool qpace_trigger_tr(int tr_num);

/*
 * qpace_wait_for_tr_consumption() - Wait for event completion interrupt for @tr_num
 * @tr_num: Transfer ring to have qpace take submissions from for processing
 *
 * Wait for there to be a completion event for the event ring corresponding to the
 * transfer ring @tr_num.
 */
void qpace_wait_for_tr_consumption(int tr_num);

/*
 * qpace_consume_er() - process completed event descriptors in the event ring @er_num
 * @er_num: Event ring for which we want process completed event descriptors
 * @success_handler: Callback for processing a successful event
 * @fail_handler: Callback for processing a failed event
 *
 * Process the completed events in the event ring corresponding to @er_num
 *
 * Return: the number of consumed entries in the ring correspond to @er_num
 */
int qpace_consume_er(int er_num,
		     process_ed_fn success_handler,
		     process_ed_fn fail_handler);

/*
 *  is_qpace_enabled() - return true if qpace is enabled
 */
bool is_qpace_dev_available(void);

/*
 * get_qpace() - grab an additional reference to QPaCE
 *
 * Grabs an additional reference to QPaCE to stop it from entering
 * power collapse, even if all of its rings are emptied. This can be used
 * to prevent uncessarily re-initialization of QPaCE rings, and to avoid
 * the overhead of turning on the clocks again.
 */
void get_qpace(void);

/*
 * put_qpace() - Drop the reference obtained by get_qpace().
 */
void put_qpace(void);

/*
 * put_ring() - Reduce the number of items tracked by a ring
 */
void put_ring(int ring_num, int n_consumed_entries);

/*
 * Manually wake up zram_comp threads
 */
void qpace_complete_events(int er_num);

/**
 * qpace_free_tr_er_entries - Free transfer and event ring entries
 * @ring_pair_num: The ring pair number to free entries from
 * @n_entries: The number of entries to free
 *
 * This function frees the specified number of transfer and event ring entries
 * for the given ring pair. It is a convenience wrapper around the individual
 * functions for freeing transfer and event ring entries.
 */
void qpace_free_tr_er_entries(int ring_pair_num, int n_entries);

#else /* CONFIG_QTI_PAGE_COMPRESSION_ENGINE */

static inline bool is_valid_qpace_algorithm(const char *algo_name)
{
	return false;
}

static inline bool is_qpace_dev_available(void)
{
	return false;
}

static inline int qpace_urgent_compress(phys_addr_t input_addr,
					phys_addr_t output_addr,
					struct algorithm *algo)
{
	return -EINVAL;
}

static inline int qpace_urgent_decompress(phys_addr_t input_addr,
					  phys_addr_t output_addr,
					  size_t input_size,
					  struct algorithm *algo)
{
	return -EINVAL;
}

static inline int qpace_queue_copy(int tr_num, phys_addr_t src_addr,
				    phys_addr_t dst_addr, size_t copy_size)
{
	return -EINVAL;
}

static inline int qpace_queue_compress(int tr_num, phys_addr_t src_addr,
					phys_addr_t dst_addr, struct algorithm *algo)
{
	return -EINVAL;
}

static inline bool qpace_check_compress_err(struct qpace_event_descriptor *ed)
{
	return false;
}

static inline bool qpace_trigger_tr(int tr_num)
{
	return false;
}

static inline void qpace_wait_for_tr_consumption(int tr_num)
{

}

static inline int qpace_consume_er(int er_num,
				   process_ed_fn success_handler,
				   process_ed_fn fail_handler)
{
	return 0;
}

static inline void get_qpace(void)
{

}

static inline void put_qpace(void)
{

}

static inline void put_ring(int ring_num, int n_consumed_entries)
{

}

static inline void qpace_complete_events(int er_num)
{

}

static inline void qpace_free_tr_er_entries(int ring_pair_num, int n_entries)
{

}

#endif
