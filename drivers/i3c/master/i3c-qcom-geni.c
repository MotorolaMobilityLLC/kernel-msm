// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * Author: Mukesh Kumar Savaliya <quic_msavaliy@quicinc.com>
 */

#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dmaengine.h>
#include <linux/dma-mapping.h>
#include <linux/dma/qcom-gpi-dma.h>
#include <linux/err.h>
#include <linux/msm_gpi.h>
#include <linux/i3c/master.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pinctrl/qcom-pinctrl.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/qcom-geni-se-common.h>
#include <linux/sched/clock.h>
#include <linux/slab.h>
#include <linux/soc/qcom/geni-se.h>
#include <linux/units.h>

#define CREATE_TRACE_POINTS
#include <trace/events/qup_buses_trace.h>

static void i3c_trace_log(struct device *dev, const char *fmt, ...)
{
	struct va_format vaf = {
		.fmt = fmt,
	};
	va_list args;

	va_start(args, fmt);
	vaf.va = &args;
	trace_buses_log_info(dev_name(dev), &vaf);
	va_end(args);
}

#define SE_I3C_SCL_HIGH                 0x268
#define SE_I3C_TX_TRANS_LEN             0x26c
#define SE_I3C_RX_TRANS_LEN             0x270
#define SE_I3C_DELAY_COUNTER            0x274
#define SE_I2C_SCL_COUNTERS             0x278
#define SE_I3C_SCL_CYCLE                0x27c
#define SE_GENI_HW_IRQ_EN               0x920
#define SE_GENI_HW_IRQ_IGNORE_ON_ACTIVE 0x924
#define SE_GENI_HW_IRQ_CMD_PARAM_0      0x930

/* HW I3C IBI interrupt enable */
#define M_IBI_IRQ_EN			BIT(0)

/* M_IBI_IRQ_IGNORE */
#define M_IBI_IRQ_IGNORE		BIT(0)

/* IBI_C registers */
#define IBI_GEN_CONFIG			0x0000
#define IBI_SCL_OD_TYPE			0x0004
#define IBI_SCL_PP_TIMING_CONFIG	0x0008
#define IBI_GPII_IBI_EN			0x000c
#define IBI_GEN_IRQ_STATUS		0x0010
#define IBI_GEN_IRQ_EN			0x0014
#define IBI_GEN_IRQ_CLR			0x0018
#define IBI_HW_PARAM			0x001c
#define IBI_HW_VERSION			0x0020
#define IBI_RX_DATA_DELAY		0x0024
#define IBI_UNEXPECT_IBI_INFO		0x0028
#define IBI_LEGACY_MODE			0x002c
#define IBI_SW_RESET			0x0030
#define IBI_TEST_BUS_SEL		0x0100
#define IBI_TEST_BUS_EN			0x0104
#define IBI_TEST_BUS_REG		0x0108
#define IBI_HW_EVENTS_MUX_CFG		0x010c
#define IBI_CHAR_CFG			0x0180
#define IBI_CHAR_DATA			0x0184
#define IBI_CHAR_OE			0x0188
#define IBI_CMD(n)			(0x1000 + (0x1000 * (n)))
#define IBI_IRQ_STATUS(n)		(0x1004 + (0x1000 * (n)))
#define IBI_IRQ_EN(n)			(0x1008 + (0x1000 * (n)))
#define IBI_IRQ_CLR(n)			(0x100C + (0x1000 * (n)))
#define IBI_RCVD_IBI_STATUS(n)		(0x1010 + (0x1000 * (n)))
#define IBI_RCVD_IBI_CLR(n)		(0x1014 + (0x1000 * (n)))
#define IBI_ALLOCATED_ENTRIES_GPII(n)	(0x1018 + (0x1000 * (n)))
#define IBI_CONFIG_ENTRY(n, k)		(0x1800 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_INFO_ENTRY(n, k)	(0x1804 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG0(n, k)	(0x1808 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG1(n, k)	(0x180C + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG2(n, k)	(0x1810 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG3(n, k)	(0x1814 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG4(n, k)	(0x1818 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG5(n, k)	(0x181C + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG6(n, k)	(0x1820 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_DATA_ENTRY_REG7(n, k)	(0x1828 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_TS_LSB_ENTRY(n, k)	(0x1828 + (0x1000 * (n)) + (0x80 * (k)))
#define IBI_RCVD_IBI_TS_MSB_ENTRY(n, k)	(0x182C + (0x1000 * (n)) + (0x80 * (k)))

#define IBI_SCL_OD_FAST_PLUS		0x5fd74322
#define IBI_SCL_PP_TIMING_T_HIGH	GENMASK(2, 0)
#define IBI_SCL_PP_TIMING_T_LOW		GENMASK(7, 3)
#define IBI_SCL_PP_TIMING_DEFAULT	(FIELD_PREP(IBI_SCL_PP_TIMING_T_HIGH, 2) | \
					FIELD_PREP(IBI_SCL_PP_TIMING_T_LOW, 2))

#define HOTJOIN_TIMEOUT_MS	100
/* SE_GENI_M_CLK_CFG field shifts */
#define	CLK_DIV_VALUE_MASK		GENMASK(23, 4)
#define SER_CLK_EN			BIT(0)

/* SE_GENI_HW_IRQ_CMD_PARAM_0 field bits */
#define M_IBI_IRQ_PARAM_7E		BIT(0)
#define M_IBI_IRQ_PARAM_STOP_STALL	BIT(1)
#define GEN_I3C_IBI_CTRL    (BIT(7))

/* SE_I2C_SCL_COUNTERS field shifts */
#define I2C_SCL_HIGH_COUNTER_MASK	GENMASK(29, 20)
#define I2C_SCL_LOW_COUNTER_MASK	GENMASK(19, 10)
#define I2C_SCL_CYCLE_COUNTER_MASK	GENMASK(9, 0)

#define SE_I3C_ERR  (M_CMD_OVERRUN_EN | M_ILLEGAL_CMD_EN | M_CMD_FAILURE_EN |\
	M_CMD_ABORT_EN | M_GP_IRQ_0_EN | M_GP_IRQ_1_EN | M_GP_IRQ_2_EN | \
	M_GP_IRQ_3_EN | M_GP_IRQ_4_EN)

/* M_CMD OP codes for I3C [31:27] */
#define I3C_READ_IBI_HW			0
#define I3C_I2C_WRITE			1
#define I3C_I2C_READ			2
#define I2C_WRITE_READ			3
#define I2C_ADDR_ONLY			4
#define I3C_INBAND_RESET		5
#define I2C_BUS_CLEAR			6
#define I2C_STOP_ON_BUS			7
#define I3C_HDR_DDR_EXIT		8
#define I3C_PRIVATE_WRITE		9
#define I3C_PRIVATE_READ		10
#define I3C_HDR_DDR_WRITE		11
#define I3C_HDR_DDR_READ		12
#define I3C_DIRECT_CCC_ADDR_ONLY	13
#define I3C_BCAST_CCC_ADDR_ONLY		14
#define I3C_READ_IBI			15
#define I3C_BCAST_CCC_WRITE		16
#define I3C_DIRECT_CCC_WRITE		17
#define I3C_DIRECT_CCC_READ		18

/* M_CMD params for I3C */
#define PRE_CMD_DELAY			BIT(0)
#define TIMESTAMP_BEFORE		BIT(1)
#define STOP_STRETCH			BIT(2)
#define TIMESTAMP_AFTER			BIT(3)
#define POST_COMMAND_DELAY		BIT(4)
#define IGNORE_ADD_NACK			BIT(6)
#define READ_FINISHED_WITH_ACK		BIT(7)
#define CONTINUOUS_MODE_DAA		BIT(8)

#define SLAVE_ADDR_MASK			GENMASK(15, 9)

#define CCC_HDR_CMD_MSK			GENMASK(23, 16)
#define IBI_NACK_TBL_CTRL		BIT(24)
#define USE_7E				BIT(25)
#define BYPASS_ADDR_PHASE		BIT(26)

/* IBI_HW_PARAM fields */
#define I3C_IBI_NUM_GPII_MSK		(GENMASK(11, 8))
#define I3C_IBI_NUM_GPII_SHFT		(8)
#define I3C_IBI_TABLE_DEPTH_MSK		(GENMASK(4, 0))

/* IBI_IRQ_STATUS(n) fields */
#define COMMAND_DONE			BIT(0)
#define CFG_TABLE_FULL			BIT(2)
#define IBI_RECEIVED			BIT(8)
#define ADDR_ASSOCIATED_W_OTHER_GPII	BIT(21)

/* IBI_RCVD_IBI_STATUS(n) fields */
#define IBI_RCVD_SLOT_VALID		BIT(0)

/* IBI_GEN_IRQ_EN fields */
#define ENABLE_CHANGE_IRQ_EN		BIT(0)
#define UNEXPECT_IBI_ADDR_IRQ_EN	BIT(1)
#define HOT_JOIN_IRQ_EN			BIT(2)
#define SW_RESET_DONE_EN		BIT(3)
#define BUS_ERROR_EN			BIT(4)

/* IBI_IRQ_EN fields */
#define COMMAND_DONE_IRQ_EN		BIT(0)
#define INVALID_I3C_SLAVE_ADDR_IRQ_EN	BIT(1)
#define CFG_TABLE_FULL_IRQ_EN		BIT(2)
#define CFG_FAIL_IRQ_EN			BIT(3)
#define CFG_W_IBI_DIS_IRQ_EN		BIT(4)
#define IBI_RECEIVED_IRQ_EN		BIT(8)
#define CFG_FAIL_ZERO_NUM_MDB_EN	BIT(16)
#define CFG_FAIL_MASK_EN_DIFF_EN	BIT(17)
#define CFG_FAIL_NUM_MDB_DIFF_EN	BIT(18)
#define CFG_FAIL_NACK_DIFF_EN		BIT(19)
#define CFG_FAIL_STALL_DIFF_EN		BIT(20)
#define ADDR_ASSOCIATED_W_OTHER_GPII_EN	BIT(21)

/* Enable bits for GPIIn,  n:[0-11] */
#define GPIIn_IBI_EN(n)			BIT(n)

/* IBI_CMD fields */
#define IBI_CMD_OPCODE			BIT(0)
#define I3C_SLAVE_RW			BIT(12)
#define STALL				BIT(21)
#define I3C_SLAVE_ADDR_SHIFT		5
#define I3C_SLAVE_MASK			0x7f
#define NUM_OF_MDB_SHIFT		13
#define IBI_NUM_OF_MDB_MSK		GENMASK(18, 13)

#define I3C_PACK_EN			(BIT(0) | BIT(1))

/* IBI_GEN_CONFIG fields */
#define IBI_C_ENABLE			BIT(0)

/* IBI_CONFIG_ENTRY fields */
#define IBI_VALID			BIT(0)

#define SE_I3C_IBI_ERR  (INVALID_I3C_SLAVE_ADDR_IRQ_EN |\
			CFG_TABLE_FULL_IRQ_EN | CFG_FAIL_IRQ_EN |\
			CFG_W_IBI_DIS_IRQ_EN | CFG_FAIL_ZERO_NUM_MDB_EN |\
			CFG_FAIL_MASK_EN_DIFF_EN | CFG_FAIL_NUM_MDB_DIFF_EN |\
			CFG_FAIL_NACK_DIFF_EN | CFG_FAIL_STALL_DIFF_EN |\
			ADDR_ASSOCIATED_W_OTHER_GPII_EN)

#define I3C_MAX_GPII_NUM		12
#define DAA_PID_LEN			8
#define	FIFO_SIZE			64

/* I3C TLMM MODE SETINGS */
#define TLMM_I3C_MODE	0x3f

/* GSI callback error fields - DMA_TX_IRQ_STAT */
#define GP_IRQ0			BIT(5)
#define GP_IRQ1			BIT(6)
#define GP_IRQ2			BIT(7)
#define GP_IRQ3			BIT(8)
#define GP_IRQ4			BIT(9)
#define GP_IRQ5			BIT(10)
#define DM_I3C_CB_ERR		GENMASK(10, 5)

#define I3C_AUTO_SUSPEND_DELAY	250
#define PACKING_BYTES_PER_WORD	4
#define XFER_TIMEOUT		msecs_to_jiffies(2500)
#define DFS_INDEX_MAX		7

#define I3C_ADDR_MASK		I2C_MAX_ADDR

#define I3C_PACK_TX		BIT(0)
#define I3C_PACK_RX		BIT(1)

#define I3C_START_ADDR		8

/* Constants for skip_entdaa_mask */
#define LOW_STATIC_ADDR_MASK	GENMASK(7, 0)
#define HIGH_DYN_ADDR_MASK	GENMASK(15, 8)
#define NON_MANAGER_EE_SET	BIT(16)

enum geni_i3c_err_code {
	RD_TERM,
	NACK,
	CRC_ERR,
	BUS_PROTO,
	NACK_7E,
	NACK_IBI,
	GENI_OVERRUN,
	GENI_ILLEGAL_CMD,
	GENI_ABORT_DONE,
	GENI_TIMEOUT,
};

enum i3c_bus_phase {
	OPEN_DRAIN_MODE  = 0,
	PUSH_PULL_MODE   = 1
};

enum type_cmd_xfer {
	I2C_XFER = 1,
	I3C_XFER,
	CCC_CMD,
	DAA_OPS,
};

struct rcvd_ibi_data {
	union {
		struct {
			u32 slave_add   : 7;
			u32 rw          : 1;
			u32 num_bytes   : 3;
			u32 resvd1      : 1;
			u32 nack        : 1;
			u32 resvd2      : 18;
			u32 valid       : 1;
		} fields;
		u32 info;
	} info;
	u32 ts;
	u32 payload;
};

struct geni_ibi {
	bool hw_support;
	bool is_init;
	void __iomem *ibi_base;
	u32 num_slots;
	u32 num_gpi;
	struct i3c_dev_desc **slots;
	/* Protect from multiple back to back IBI IRQ */
	spinlock_t ibi_lock;
	int mngr_irq;
	struct completion done;
	int gpii_irq[I3C_MAX_GPII_NUM];
	int err;
	u32 ctrl_id;
	struct rcvd_ibi_data data;
};

struct geni_i3c_xfer_params {
	enum geni_se_xfer_mode mode;
	u32 m_cmd;
	u32 m_param;
};

#define QCOM_I3C_GPI_MAX_NUM_MSGS		16
#define QCOM_I3C_GPI_NUM_MSGS_PER_IRQ		8
#define QCOM_I3C_MIN_NUM_OF_MSGS_MULTI_DESC	2

/**
 * struct geni_i3c_gpi_multi_desc_xfer - Structure for multi transfer support
 *
 * @msg_idx_cnt: Current message index being processed in the transfer
 * @unmap_msg_cnt: Number of messages that have been unmapped
 * @irq_cnt: Number of transfer completion interrupts received
 * @dma_buf: Array of virtual addresses for DMA-safe buffers
 * @dma_addr: Array of DMA addresses corresponding to the buffers
 */
struct geni_i3c_gpi_multi_desc_xfer {
	u32 msg_idx_cnt;
	u32 buf_idx;
	u32 unmap_msg_cnt;
	u32 freed_msg_cnt;
	u32 irq_cnt;
	u32 irq_msg_cnt;
	void *dma_buf[QCOM_I3C_GPI_MAX_NUM_MSGS];
	u32 dma_len[QCOM_I3C_GPI_MAX_NUM_MSGS];
	dma_addr_t dma_addr[QCOM_I3C_GPI_MAX_NUM_MSGS];
};

struct geni_i3c_dev {
	struct geni_se se;
	unsigned int tx_wm;
	int irq;
	int err;
	struct i3c_master_controller ctrlr;
	struct completion done;
	struct completion wait_for_hj_done;
	/* Protects per device CCC command or transfer from get_mutex_lock()/unlock() wrapper */
	struct mutex lock;
	/* Per device protection between process and IRQ context */
	spinlock_t irq_lock;
	u32 clk_src_freq;
	u32 dfs_idx;
	u8 *cur_buf;
	bool cur_is_write;
	u32 cur_len;
	u32 cur_idx;
	u32 read_len;
	DECLARE_BITMAP(newaddrslots, (I3C_ADDR_MASK + 1));
	const struct geni_i3c_clk_settings *clk_cfg;
	const struct geni_i3c_clk_settings *clk_od_cfg;
	struct geni_ibi ibi;
	struct workqueue_struct *hj_wq;
	struct work_struct hj_wd;
	struct wakeup_source *hj_wl;
	struct dma_chan *tx_c;
	struct dma_chan *rx_c;
	bool gpi_mode;
	struct i3c_priv_xfer *cur_i3c_xfer;
	struct i2c_msg *cur_i2c_msg;
	struct i3c_ccc_cmd *cur_ccc_cmd;
	struct geni_i3c_xfer_params *xfer;
	bool is_tx_multi_desc_xfer;
	bool is_hj_in_progress; /* hotjoin in progress flag */
	u32 num_msgs;
	u32 tx_irq_cnt;
	struct geni_i3c_gpi_multi_desc_xfer i3c_multi_desc_config;
	enum i3c_op op;
	bool is_le_vm;
	bool is_shared;
	u32 skip_entdaa_mask; /* skip entdaa mask flag for secure slaves */
	bool pm_ctrl_client;  /* set from DTSI by client for AON case */
	bool is_aon_client_probe_done; /* client probe done flag */
	struct pinctrl *i3c_pinctrl;
	struct pinctrl_state *i3c_gpio_sleep;
};

struct geni_i3c_i2c_dev_data {
	u16 id;
	s16 ibi;
	struct i3c_generic_ibi_pool *ibi_pool;
};

struct geni_i3c_xfer_ccc_params {
	enum type_cmd_xfer is_cmd_xfer;
	struct i3c_priv_xfer *priv_xfers;
	struct i2c_msg *i2c_msgs;
	struct i3c_ccc_cmd *ccc_cmds;
};

struct i3c_dev_data {
	bool is_le_vm;
};

static int setup_gpi_dma(struct geni_i3c_dev *gi3c);
static int geni_i3c_gpi_exec_cmd(struct geni_i3c_dev *gi3c, struct geni_i3c_xfer_ccc_params *xfers,
				 void *xfer, struct dma_slave_config *config,
				 dma_addr_t *dma_addr_p, void **buf, unsigned int op,
				 struct dma_chan *dma_chan, enum dma_transfer_direction dma_dirn);

static void i3c_log_fn(struct device *dev, const char *fmt, ...)
{
	struct va_format vaf;
	va_list args;

	va_start(args, fmt);
	vaf.fmt = fmt;
	vaf.va = &args;
	i3c_trace_log(dev, "%pV", &vaf);
	va_end(args);
}

/* SE_DMA_GENERAL_CFG */
#define DMA_IF_EN_RO			(0xe20)
#define SE_GSI_EVENT_EN			(0xe18)
#define SE_IRQ_EN			(0xe1c)
#define DMA_GENERAL_CFG			(0xe30)
#define SE_DMA_DEBUG_REG0		(0xE40)
#define SE_DMA_TX_PTR_L			(0xC30)
#define SE_DMA_TX_PTR_H			(0xC34)
#define SE_DMA_TX_ATTR			(0xC38)
#define SE_DMA_TX_LEN			(0xC3C)
#define SE_DMA_TX_IRQ_EN		(0xC48)
#define SE_DMA_TX_LEN_IN		(0xC54)

#define SE_DMA_RX_PTR_L			(0xD30)
#define SE_DMA_RX_PTR_H			(0xD34)
#define SE_DMA_RX_ATTR			(0xD38)
#define SE_DMA_RX_LEN			(0xD3C)
#define SE_DMA_RX_IRQ_EN		(0xD48)

static void qcom_geni_i3c_ibi_conf(struct geni_i3c_dev *gi3c);
static void geni_i3c_handle_err(struct geni_i3c_dev *gi3c, u32 status);
static int geni_i3c_wait_for_hotjoin(struct geni_i3c_dev *gi3c);

static void geni_i3c_dump_dbg_regs(struct geni_i3c_dev *gi3c, void __iomem *base)
{
	geni_common_dump_dbg_regs(base, gi3c->se.dev, i3c_log_fn);

	/* I3C-specific: Read and log additional TX pointer registers */
	i3c_trace_log(gi3c->se.dev,
		      "geni_dma_tx_ptr_l:0x%x, geni_dma_tx_ptr_h:0x%x\n",
		      readl_relaxed(base + SE_DMA_TX_PTR_L),
		      readl_relaxed(base + SE_DMA_TX_PTR_H));
}

static void i3c_gpi_cb_result(void *cb, const struct dmaengine_result *result)
{
	struct geni_i3c_dev *gi3c = cb;
	struct geni_i3c_gpi_multi_desc_xfer *tx_multi_xfer;
	unsigned long flags;

	spin_lock_irqsave(&gi3c->irq_lock, flags);

	i3c_trace_log(gi3c->se.dev, "GSI DMA callback result:0x%x residue:0x%x\n",
		      result->result, result->residue);

	if (result->result != DMA_TRANS_NOERROR) {
		struct dmaengine_result local_result = *result;
		u16 status;

		status = FIELD_GET(GPI_RESULT_STATUS, local_result.residue) << GPI_GP_IRQ_BIT;
		local_result.residue = FIELD_GET(GPI_RESULT_RESIDUE, local_result.residue);
		gi3c->read_len = gi3c->cur_len - local_result.residue;
		geni_i3c_handle_err(gi3c, status);
		if (!gi3c->err)
			gi3c->err = -EIO;
		i3c_trace_log(gi3c->se.dev, "DMA txn failed:0x%x gi3c->err:%d read_len:%d\n",
			      result->result, gi3c->err, gi3c->read_len);
	} else if (result->residue) {
		i3c_trace_log(gi3c->se.dev, "DMA xfer has pending: 0x%x\n", result->residue);
	}

	if (!gi3c->is_tx_multi_desc_xfer) {
		i3c_trace_log(gi3c->se.dev, "GSI DMA transfer complete\n");
		complete(&gi3c->done);
	} else {
		tx_multi_xfer = &gi3c->i3c_multi_desc_config;
		tx_multi_xfer->irq_msg_cnt++;
		/*
		 * A failed transfer halts the channel, so no further messages
		 * are retired and the batch condition below can never be
		 * satisfied. Wake the waiter now, otherwise it sleeps for the
		 * full transfer timeout and reports a timeout instead of the
		 * error that actually occurred.
		 */
		if (gi3c->err) {
			i3c_trace_log(gi3c->se.dev,
				      "xfer failed err:%d irq_msg_cnt:%d, signalling waiter\n",
				      gi3c->err, tx_multi_xfer->irq_msg_cnt);
			complete(&gi3c->done);
			goto unlock;
		}
		/*
		 * Send Completion for last message or multiple of
		 * QCOM_I3C_GPI_NUM_MSGS_PER_IRQ.
		 */
		if ((tx_multi_xfer->irq_msg_cnt == gi3c->num_msgs) ||
		    (!(tx_multi_xfer->irq_msg_cnt % QCOM_I3C_GPI_NUM_MSGS_PER_IRQ))) {
			tx_multi_xfer->irq_cnt++;
			i3c_trace_log(gi3c->se.dev,
				      "irq_cnt:%d, irq_msg_cnt:%d, gi3c->num_msgs:%d\n",
				      tx_multi_xfer->irq_cnt, tx_multi_xfer->irq_msg_cnt,
				      gi3c->num_msgs);
			complete(&gi3c->done);
		}
	}

unlock:
	/*
	 * Ensure complete() above is visible to all CPUs before the
	 * unlock, so that a rendezvous on gi3c->irq_lock in i3c transfer
	 * cannot observe reinit_completion() as having happened before
	 * this completion.
	 */
	smp_mb();
	spin_unlock_irqrestore(&gi3c->irq_lock, flags);
}

static void geni_i3c_gpi_unmap(struct geni_i3c_dev *gi3c, int len,
			       void *tx_buf, dma_addr_t tx_addr,
			       void *rx_buf, dma_addr_t rx_addr)
{
	if (tx_buf && tx_addr)
		dma_unmap_single(gi3c->se.dev->parent, tx_addr, len, DMA_TO_DEVICE);

	if (rx_buf && rx_addr)
		dma_unmap_single(gi3c->se.dev->parent, rx_addr, len, DMA_FROM_DEVICE);
}

static inline struct geni_i3c_dev *to_geni_i3c_master(struct i3c_master_controller
							*master)
{
	return container_of(master, struct geni_i3c_dev, ctrlr);
}

struct geni_i3c_clk_settings {
	u32 clk_freq_out;
	u32 clk_src_freq;
	u8  clk_div;
	u8  i2c_t_high_cnt;
	u8  i2c_t_low_cnt;
	u8  i3c_t_high_cnt;
	u8  i3c_t_cycle_cnt;
	u8  i2c_t_cycle_cnt;
};

/*
 * Hardware uses the underlying formula to calculate time periods of
 * SCL clock cycle. Firmware uses some additional cycles excluded from the
 * below formula and it is confirmed that the time periods are within
 * specification limits.
 *
 * time of high period of I2C SCL:
 *         i2c_t_high = (i2c_t_high_cnt * clk_div) / source_clock
 * time of low period of I2C SCL:
 *         i2c_t_low = (i2c_t_low_cnt * clk_div) / source_clock
 * time of full period of I2C SCL:
 *         i2c_t_cycle = (i2c_t_cycle_cnt * clk_div) / source_clock
 * time of high period of I3C SCL:
 *         i3c_t_high = (i3c_t_high_cnt * clk_div) / source_clock
 * time of full period of I3C SCL:
 *         i3c_t_cycle = (i3c_t_cycle_cnt * clk_div) / source_clock
 * clk_freq_out = t / t_cycle
 */
static const struct geni_i3c_clk_settings geni_i3c_clk_map[] = {
	{
		.clk_freq_out = 100 * HZ_PER_KHZ,
		.clk_src_freq = 19200 * HZ_PER_KHZ,
		.clk_div = 1,
		.i2c_t_high_cnt = 76,
		.i2c_t_low_cnt = 90,
		.i3c_t_high_cnt = 7,
		.i3c_t_cycle_cnt = 8,
		.i2c_t_cycle_cnt = 192,
	},
	{
		.clk_freq_out = 400 * HZ_PER_KHZ,
		.clk_src_freq = 19200 * HZ_PER_KHZ,
		.clk_div = 1,
		.i2c_t_high_cnt = 12,
		.i2c_t_low_cnt = 24,
		.i3c_t_high_cnt = 7,
		.i3c_t_cycle_cnt = 8,
		.i2c_t_cycle_cnt = 48
	},
	{
		.clk_freq_out = 1000 * HZ_PER_KHZ,
		.clk_src_freq = 19200 * HZ_PER_KHZ,
		.clk_div = 1,
		.i2c_t_high_cnt = 4,
		.i2c_t_low_cnt = 9,
		.i3c_t_high_cnt = 7,
		.i3c_t_cycle_cnt = 8,
		.i2c_t_cycle_cnt = 19
	},
	{
		.clk_freq_out = 12500 * HZ_PER_KHZ,
		.clk_src_freq = 100000 * HZ_PER_KHZ,
		.clk_div = 1,
		.i2c_t_high_cnt = 45,
		.i2c_t_low_cnt = 63,
		.i3c_t_high_cnt = 6,
		.i3c_t_cycle_cnt = 7,
		.i2c_t_cycle_cnt = 110
	},
	{
		.clk_freq_out = 5300 * HZ_PER_KHZ,
		.clk_src_freq = 48000 * HZ_PER_KHZ,
		.clk_div = 1,
		.i2c_t_high_cnt = 13,
		.i2c_t_low_cnt = 24,
		.i3c_t_high_cnt = 3,
		.i3c_t_cycle_cnt = 7,
		.i2c_t_cycle_cnt = 48
	},
	{
		.clk_freq_out = 8300 * HZ_PER_KHZ,
		.clk_src_freq = 66666666,
		.clk_div = 1,
		.i2c_t_high_cnt = 36,
		.i2c_t_low_cnt = 46,
		.i3c_t_high_cnt = 4,
		.i3c_t_cycle_cnt = 7,
		.i2c_t_cycle_cnt = 78
	}
};

static int geni_i3c_clk_map_idx(struct geni_i3c_dev *gi3c)
{
	const struct geni_i3c_clk_settings *clk_idx = geni_i3c_clk_map;
	struct i3c_master_controller *m = &gi3c->ctrlr;
	struct i3c_bus *bus = i3c_master_get_bus(m);
	int i;

	for (i = 0; i < ARRAY_SIZE(geni_i3c_clk_map); i++, clk_idx++) {
		if (clk_idx->clk_freq_out == bus->scl_rate.i3c)
			gi3c->clk_cfg = clk_idx;

		if (clk_idx->clk_freq_out == bus->scl_rate.i2c)
			gi3c->clk_od_cfg = clk_idx;
	}

	if (!gi3c->clk_cfg || !gi3c->clk_od_cfg)
		return -EINVAL;

	return 0;
}

static inline void set_new_addr_slot(unsigned long *addrslot, u8 addr)
{
	if (addr > I3C_ADDR_MASK)
		return;

	set_bit(addr, addrslot);
}

static inline void clear_new_addr_slot(unsigned long *addrslot, u8 addr)
{
	if (addr > I3C_ADDR_MASK)
		return;

	clear_bit(addr, addrslot);
}

static inline bool is_new_addr_slot_set(unsigned long *addrslot, u8 addr)
{
	return test_bit(addr, addrslot);
}

static void qcom_geni_i3c_conf(struct geni_i3c_dev *gi3c, enum i3c_bus_phase bus_phase)
{
	const struct geni_i3c_clk_settings *clk_idx = gi3c->clk_cfg;
	unsigned long freq;
	u32 val, dfs_idx;
	int ret;

	if (gi3c->is_le_vm)
		return;

	if (bus_phase == OPEN_DRAIN_MODE)
		clk_idx = gi3c->clk_od_cfg;

	ret = geni_se_clk_freq_match(&gi3c->se, clk_idx->clk_src_freq,
				     &dfs_idx, &freq, false);
	if (ret)
		dfs_idx = 0;

	gi3c->dfs_idx = dfs_idx;
	i3c_trace_log(gi3c->se.dev, "geni i3c: dfs_idx:%d req_src:%u avail_src:%ld\n",
		      dfs_idx, clk_idx->clk_src_freq, freq);
	if (gi3c->gpi_mode)
		return;

	writel_relaxed(gi3c->dfs_idx, gi3c->se.base + SE_GENI_CLK_SEL);

	val = FIELD_PREP(CLK_DIV_VALUE_MASK, clk_idx->clk_div);
	val |= SER_CLK_EN;
	writel_relaxed(val, gi3c->se.base + GENI_SER_M_CLK_CFG);

	val = FIELD_PREP(I2C_SCL_HIGH_COUNTER_MASK, clk_idx->i2c_t_high_cnt);
	val |= FIELD_PREP(I2C_SCL_LOW_COUNTER_MASK, clk_idx->i2c_t_low_cnt);
	val |= FIELD_PREP(I2C_SCL_CYCLE_COUNTER_MASK, clk_idx->i2c_t_cycle_cnt);
	writel_relaxed(val, gi3c->se.base + SE_I2C_SCL_COUNTERS);

	writel_relaxed(clk_idx->i3c_t_cycle_cnt, gi3c->se.base + SE_I3C_SCL_CYCLE);
	writel_relaxed(clk_idx->i3c_t_high_cnt, gi3c->se.base + SE_I3C_SCL_HIGH);

	writel_relaxed(M_IBI_IRQ_IGNORE, gi3c->se.base + SE_GENI_HW_IRQ_IGNORE_ON_ACTIVE);

	val = M_IBI_IRQ_PARAM_STOP_STALL | M_IBI_IRQ_PARAM_7E;
	writel_relaxed(val, gi3c->se.base + SE_GENI_HW_IRQ_CMD_PARAM_0);

	writel_relaxed(M_IBI_IRQ_EN, gi3c->se.base + SE_GENI_HW_IRQ_EN);
}

static void geni_i3c_handle_err(struct geni_i3c_dev *gi3c, u32 status)
{
	const char *reason = NULL;

	dev_dbg(gi3c->se.dev, "len:%d, %s\n",
		gi3c->cur_len, gi3c->cur_is_write ? "write" : "read");

	if (status & M_GP_IRQ_0_EN) {
		gi3c->err = -ENODATA;
		reason = "slave early read termination";
		dev_dbg(gi3c->se.dev, "I3C slave early read termination\n");
	}

	if (status & M_GP_IRQ_1_EN) {
		gi3c->err = -ENOTCONN;
		reason = "NACK: slave unresponsive";
		dev_dbg(gi3c->se.dev, "NACK: slave unresponsive, check power/reset\n");
	}

	if (status & M_GP_IRQ_2_EN) {
		gi3c->err = -EINVAL;
		reason = "CRC or parity error";
		dev_dbg(gi3c->se.dev, "CRC or parity error\n");
	}

	if (status & M_GP_IRQ_3_EN) {
		gi3c->err = -EPROTO;
		reason = "bus proto error, noisy/unexpected start/stop";
		dev_dbg(gi3c->se.dev, "Bus proto Error, noisy/unexpected start/stop\n");
	}

	if (status & M_GP_IRQ_4_EN) {
		gi3c->err = -EBUSY;
		reason = "NACK on 7E";
		dev_dbg(gi3c->se.dev, "NACK on 7E, unexpected protocol error\n");
	}

	if (status & M_GP_IRQ_5_EN) {
		gi3c->err = -EINVAL;
		reason = "NACK on IBI";
		dev_dbg(gi3c->se.dev, "NACK on IBI\n");
	}

	if (status & M_CMD_OVERRUN_EN) {
		gi3c->err = -EIO;
		reason = "cmd overrun";
		dev_dbg(gi3c->se.dev, "Cmd overrun, check GENI cmd-state machine\n");
	}

	if (status & M_ILLEGAL_CMD_EN) {
		gi3c->err = -EILSEQ;
		reason = "illegal cmd";
		dev_dbg(gi3c->se.dev, "Illegal cmd, check GENI cmd-state machine\n");
	}

	if (status & M_CMD_ABORT_EN) {
		gi3c->err = -ETIMEDOUT;
		reason = "cmd abort after timeout";
		dev_dbg(gi3c->se.dev, "Abort after timeout successful\n");
	}

	if (status == GENI_TIMEOUT) {
		gi3c->err = -ETIMEDOUT;
		reason = "transaction timeout";
		dev_dbg(gi3c->se.dev, "I3C transaction timed out\n");
	}
	/*
	 * The checks above are not mutually exclusive, so reason names the
	 * condition that decided gi3c->err. When more than one bit is set the
	 * raw status still carries the rest.
	 */
	if (reason)
		i3c_trace_log(gi3c->se.dev, "status:0x%x gi3c_>err:%d reason:%s\n",
			      status, gi3c->err, reason);
	else
		i3c_trace_log(gi3c->se.dev, "status:0x%x gi3c_>err:%d\n",
			      status, gi3c->err);
}

static void geni_i3c_disable_free_running_clock(struct geni_i3c_dev *gi3c)
{
	/*
	 * Currently implemented as SWA.
	 * Fix is present from qup-core version 4.0.0 onwards[major = 4, minor = 0].
	 * So below SWA is not applicable from qup-core version 4.0.0 onwards.
	 */
	writel_relaxed(FORCE_DEFAULT, gi3c->se.base + GENI_FORCE_DEFAULT_REG);
	writel_relaxed(0x7f, gi3c->se.base + GENI_OUTPUT_CTRL);
	/* Added 100 us delay to settle the write of the register as per h/w spec */
	usleep_range(100, 110);
}

static void geni_i3c_hotjoin(struct work_struct *work)
{
	int ret;
	struct geni_i3c_dev *gi3c = container_of(work, struct geni_i3c_dev, hj_wd);

	pm_stay_awake(gi3c->se.dev);
	i3c_trace_log(gi3c->se.dev, "Hotjoin requested\n");
	ret = i3c_master_do_daa(&gi3c->ctrlr);
	if (ret)
		i3c_trace_log(gi3c->se.dev, "Hotjoin DAA failed: %d\n", ret);
	i3c_trace_log(gi3c->se.dev, "Hotjoin request end\n");

	if (gi3c->pm_ctrl_client) {
		gi3c->is_hj_in_progress = false;
		complete(&gi3c->wait_for_hj_done);
	}

	pm_relax(gi3c->se.dev);

	if (gi3c->pm_ctrl_client && gi3c->is_aon_client_probe_done) {
		dev_err(gi3c->se.dev, "Client must vote, debug from client\n");
		return;
	}

	if (gi3c->pm_ctrl_client && !gi3c->is_aon_client_probe_done) {
		/* For AON case where client controls the PM, set autosuspend
		 * timer to minimal just to give settling time to client to probe.
		 * Here onwards, client keeps/removes the vote not the driver.
		 */
		pm_runtime_set_autosuspend_delay(gi3c->se.dev, 0);
		pm_runtime_use_autosuspend(gi3c->se.dev);
		dev_dbg(gi3c->se.dev,
			"autosuspend timer only once for client, suspend done by i3c\n");
		gi3c->is_aon_client_probe_done = true;
	}
}

static void geni_i3c_handle_received_ibi(struct geni_i3c_dev *gi3c, u8 slot_index)
{
	struct i3c_dev_desc *dev = gi3c->ibi.slots[slot_index];
	struct geni_i3c_i2c_dev_data *data;
	struct i3c_ibi_slot *slot;

	if (!dev || !dev->ibi) {
		dev_err(gi3c->se.dev, "Invalid IBI device or IBI interrupt\n");
		return;
	}

	data = i3c_dev_get_master_data(dev);
	slot = i3c_generic_ibi_get_free_slot(data->ibi_pool);
	if (!slot) {
		dev_err(gi3c->se.dev, "no free slot\n");
		return;
	}

	gi3c->ibi.data.info.info =
		readl_relaxed(gi3c->ibi.ibi_base + IBI_RCVD_IBI_INFO_ENTRY(0, slot_index));
	gi3c->ibi.data.ts =
		readl_relaxed(gi3c->ibi.ibi_base + IBI_RCVD_IBI_TS_LSB_ENTRY(0, slot_index));
	gi3c->ibi.data.payload =
		readl_relaxed(gi3c->ibi.ibi_base + IBI_RCVD_IBI_DATA_ENTRY_REG0(0, slot_index));

	if (slot->data)
		memcpy(slot->data, &gi3c->ibi.data.payload, dev->ibi->max_payload_len);

	slot->len = min_t(unsigned int, gi3c->ibi.data.info.fields.num_bytes,
			  dev->ibi->max_payload_len);

	i3c_trace_log(gi3c->se.dev, "IBI: info: 0x%x, ts: 0x%x, Data: 0x%x\n",
		gi3c->ibi.data.info.info, gi3c->ibi.data.ts, gi3c->ibi.data.payload);

	i3c_master_queue_ibi(dev, slot);
}

static irqreturn_t geni_i3c_ibi_irq(int irq, void *dev)
{
	struct geni_i3c_dev *gi3c = dev;
	u32 m_stat = 0, m_stat_mask = 0, rcvd_ibi_status = 0;
	bool cmd_done = false;
	unsigned long flags;
	u8 slot_index = 0;

	spin_lock_irqsave(&gi3c->ibi.ibi_lock, flags);

	if (irq == gi3c->ibi.mngr_irq) {
		m_stat_mask = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);
		m_stat = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_IRQ_STATUS) & m_stat_mask;
		dev_dbg(gi3c->se.dev, "IBI MGR IRQ IBI_GEN_IRQ_STATUS:0x%x\n", m_stat);
		i3c_trace_log(gi3c->se.dev, "IBI MGR IRQ IBI_GEN_IRQ_STATUS:0x%x\n", m_stat);

		if ((m_stat & UNEXPECT_IBI_ADDR_IRQ_EN) || (m_stat & BUS_ERROR_EN))
			gi3c->ibi.err = m_stat;

		if ((m_stat & ENABLE_CHANGE_IRQ_EN) || (m_stat & SW_RESET_DONE_EN))
			cmd_done = true;

		if (m_stat & HOT_JOIN_IRQ_EN) {
			if (gi3c->pm_ctrl_client)
				gi3c->is_hj_in_progress = true;
			/* Queue worker to service hot-join request*/
			queue_work(gi3c->hj_wq, &gi3c->hj_wd);
		}

		/* clear interrupts */
		if (m_stat)
			writel_relaxed(m_stat, gi3c->ibi.ibi_base + IBI_GEN_IRQ_CLR);
	} else if (irq == gi3c->ibi.gpii_irq[0]) {
		m_stat = readl_relaxed(gi3c->ibi.ibi_base + IBI_IRQ_STATUS(0));
		dev_dbg(gi3c->se.dev, "IBI GPII IRQ, IBI_IRQ_STATUS:0x%x\n", m_stat);

		if (m_stat & SE_I3C_IBI_ERR)
			gi3c->ibi.err = m_stat;

		if (m_stat & IBI_RECEIVED) {
			rcvd_ibi_status = readl_relaxed(gi3c->ibi.ibi_base
							+ IBI_RCVD_IBI_STATUS(0));
			writel_relaxed(rcvd_ibi_status, gi3c->ibi.ibi_base + IBI_RCVD_IBI_CLR(0));
			/* Handle multiple IBI interrupts/entries if any */
			while (rcvd_ibi_status && slot_index < gi3c->ibi.num_slots) {
				if (rcvd_ibi_status & IBI_RCVD_SLOT_VALID)
					geni_i3c_handle_received_ibi(gi3c, slot_index);
				slot_index++;
				rcvd_ibi_status >>= 1;
			}
			if (rcvd_ibi_status)
				dev_err(gi3c->se.dev, "Available slots:%d, IBI request came for:0x%x\n",
					gi3c->ibi.num_slots, rcvd_ibi_status);
		}

		if (m_stat & COMMAND_DONE)
			cmd_done = true;

		/* clear interrupts */
		if (m_stat)
			writel_relaxed(m_stat, gi3c->ibi.ibi_base + IBI_IRQ_CLR(0));
	}

	if (cmd_done)
		complete(&gi3c->ibi.done);

	spin_unlock_irqrestore(&gi3c->ibi.ibi_lock, flags);

	return IRQ_HANDLED;
}

static irqreturn_t geni_i3c_irq(int irq, void *dev)
{
	u32 m_stat_mask, dm_tx_st, dm_rx_st, m_stat, rx_st, dma;
	struct geni_i3c_dev *gi3c = dev;
	bool fifo_read_status;
	unsigned long flags;
	int j;

	m_stat = readl_relaxed(gi3c->se.base + SE_GENI_M_IRQ_STATUS);
	m_stat_mask = readl_relaxed(gi3c->se.base + SE_GENI_M_IRQ_EN);
	rx_st = readl_relaxed(gi3c->se.base + SE_GENI_RX_FIFO_STATUS);
	dm_tx_st = readl_relaxed(gi3c->se.base + SE_DMA_TX_IRQ_STAT);
	dm_rx_st = readl_relaxed(gi3c->se.base + SE_DMA_RX_IRQ_STAT);
	dma = readl_relaxed(gi3c->se.base + SE_GENI_DMA_MODE_EN);

	spin_lock_irqsave(&gi3c->irq_lock, flags);
	if (m_stat & SE_I3C_ERR || dm_rx_st & DM_I3C_CB_ERR) {
		geni_i3c_handle_err(gi3c, m_stat);
		/* Disable the TX Watermark interrupt to stop TX */
		if (!dma)
			writel_relaxed(0, gi3c->se.base + SE_GENI_TX_WATERMARK_REG);
		goto irqret;
	}

	if (dma) {
		dev_dbg(gi3c->se.dev, "i3c dma tx:0x%x, dma rx:0x%x\n", dm_tx_st, dm_rx_st);
		goto irqret;
	}

	fifo_read_status = m_stat & (M_RX_FIFO_WATERMARK_EN | M_RX_FIFO_LAST_EN);
	if (fifo_read_status && !gi3c->cur_is_write && gi3c->cur_buf) {
		u32 rxcnt = rx_st & RX_FIFO_WC_MSK;

		for (j = 0; j < rxcnt; j++) {
			u32 val;
			int p = 0;

			val = readl_relaxed(gi3c->se.base + SE_GENI_RX_FIFOn);
			while (gi3c->cur_idx < gi3c->cur_len && p < 4) {
				gi3c->cur_buf[gi3c->cur_idx++] = val & 0xff;
				val >>= 8;
				p++;
			}
			if (gi3c->cur_idx == gi3c->cur_len)
				break;
		}
	} else if (m_stat & M_TX_FIFO_WATERMARK_EN &&
		gi3c->cur_is_write && gi3c->cur_buf) {
		for (j = 0; j < gi3c->tx_wm; j++) {
			u32 temp;
			u32 val = 0;
			int p = 0;

			while (gi3c->cur_idx < gi3c->cur_len && p < 4) {
				temp = gi3c->cur_buf[gi3c->cur_idx++];
				val |= temp << (p * 8);
				p++;
			}

			writel_relaxed(val, gi3c->se.base + SE_GENI_TX_FIFOn);
			if (gi3c->cur_idx == gi3c->cur_len) {
				writel_relaxed(0, gi3c->se.base + SE_GENI_TX_WATERMARK_REG);
				break;
			}
		}
	}

irqret:
	if (m_stat)
		writel_relaxed(m_stat, gi3c->se.base + SE_GENI_M_IRQ_CLEAR);

	if (dma) {
		if (dm_tx_st)
			writel_relaxed(dm_tx_st, gi3c->se.base + SE_DMA_TX_IRQ_CLR);
		if (dm_rx_st)
			writel_relaxed(dm_rx_st, gi3c->se.base + SE_DMA_RX_IRQ_CLR);
	}

	/* if this is err with done-bit not set, handle that through timeout. */
	if (m_stat & M_CMD_DONE_EN || m_stat & M_CMD_ABORT_EN) {
		writel_relaxed(0, gi3c->se.base + SE_GENI_TX_WATERMARK_REG);
		complete(&gi3c->done);
	} else if (dm_tx_st & TX_DMA_DONE || dm_rx_st & RX_DMA_DONE || dm_rx_st & RX_RESET_DONE) {
		complete(&gi3c->done);
	}

	spin_unlock_irqrestore(&gi3c->irq_lock, flags);

	return IRQ_HANDLED;
}

static int i3c_geni_runtime_get_mutex_lock(struct geni_i3c_dev *gi3c, u16 addr)
	__acquires(&gi3c->lock)
{
	int ret;

	mutex_lock(&gi3c->lock);

	if (gi3c->is_le_vm)
		return 0;

	if (gi3c->is_aon_client_probe_done && gi3c->pm_ctrl_client) {
		/*
		 * The AON client owns the runtime PM vote in this mode, so do
		 * not take one of our own.
		 *
		 * Any caller that is not the vote owner - an i2c-over-i3c user of this bus, or a
		 * second kernel client -  reaches here with no vote of its own, and returning 0
		 * would let it drive an SE whose clocks, interconnect votes and GPI channels have
		 * all been gated by runtime suspend. The transfer is then armed against hardware
		 * that cannot run it resulting transfer timeout.
		 *
		 * Proceed only while the SE is already resident, and hold a reference for the
		 * duration so the owner cannot suspend it underneath the transfer.
		 * get_if_active() rather than get_if_in_use() so a transfer is still allowed
		 * in the window where the owner has dropped its reference.
		 */
		if (pm_runtime_get_if_active(gi3c->se.dev) <= 0) {
			dev_err(gi3c->se.dev,
				"PM vote missing from Client, addr:0x%02x\n", addr);
			i3c_trace_log(gi3c->se.dev,
				      "PM vote missing from Client, addr:0x%02x\n", addr);
			mutex_unlock(&gi3c->lock);
			return -EBUSY;
		}

		dev_dbg(gi3c->se.dev, "client controls the PM, lock return\n");
		return 0;
	}

	ret = pm_runtime_get_sync(gi3c->se.dev);
	if (ret < 0) {
		dev_err(gi3c->se.dev, "error turning on SE resources:%d\n", ret);
		pm_runtime_put_noidle(gi3c->se.dev);
		/* Set device in suspended since resume failed */
		pm_runtime_set_suspended(gi3c->se.dev);
		mutex_unlock(&gi3c->lock);
		return ret;
	}

	return 0;
}

static void i3c_geni_runtime_put_mutex_unlock(struct geni_i3c_dev *gi3c)
	__releases(&gi3c->lock)
{
	if (gi3c->is_aon_client_probe_done && gi3c->pm_ctrl_client) {
		/*
		 * Drop the reference taken by i3c_geni_runtime_get_mutex_lock(). put_noidle()
		 * so the vote owner's power policy is left exactly as it was.
		 */
		pm_runtime_put_noidle(gi3c->se.dev);
		dev_dbg(gi3c->se.dev, "client controls the PM, unlock return\n");
		mutex_unlock(&gi3c->lock);
		return;
	}

	if (!gi3c->is_le_vm) {
		pm_runtime_mark_last_busy(gi3c->se.dev);
		pm_runtime_put_autosuspend(gi3c->se.dev);
	}

	mutex_unlock(&gi3c->lock);
}

/**
 * geni_i3c_gpi_multi_desc_unmap() - Unmaps DMA buffers post multi message TX transfers
 * @gi3c: I3C dev handle
 * @ops_xfers: Array of I3C/I2C messages
 * @peripheral: Pointer to gpi_i3c_config
 */
static void geni_i3c_gpi_multi_desc_unmap(struct geni_i3c_dev *gi3c,
					  struct geni_i3c_xfer_ccc_params *ops_xfers,
					  struct gpi_i3c_config *peripheral)
{
	u32 msg_xfer_cnt, wr_idx = 0;
	struct geni_i3c_gpi_multi_desc_xfer *tx_multi_xfer = &gi3c->i3c_multi_desc_config;

	/*
	 * In error case, need to unmap all messages based on the msg_idx_cnt.
	 * Non-error case unmap all the processed messages.
	 */
	msg_xfer_cnt = gi3c->err ? tx_multi_xfer->msg_idx_cnt :
			tx_multi_xfer->irq_cnt * QCOM_I3C_GPI_NUM_MSGS_PER_IRQ;

	/* Unmap the processed DMA buffers based on the received interrupt count */
	for (; tx_multi_xfer->unmap_msg_cnt < msg_xfer_cnt; tx_multi_xfer->unmap_msg_cnt++) {
		if (tx_multi_xfer->unmap_msg_cnt == gi3c->num_msgs)
			break;
		wr_idx = tx_multi_xfer->unmap_msg_cnt % QCOM_I3C_GPI_MAX_NUM_MSGS;
		geni_i3c_gpi_unmap(gi3c, tx_multi_xfer->dma_len[wr_idx],
				   tx_multi_xfer->dma_buf[wr_idx], tx_multi_xfer->dma_addr[wr_idx],
				   NULL, (dma_addr_t)NULL);
		tx_multi_xfer->freed_msg_cnt++;
		i3c_trace_log(gi3c->se.dev, "free_cnt:%d unmap_cnt:%d\n",
			      tx_multi_xfer->freed_msg_cnt, tx_multi_xfer->unmap_msg_cnt);
	}
}

/**
 * geni_i3c_gpi_multi_xfer_timeout_handler() - Handles multi message transfer timeout
 * @gi3c: gi3c handle
 * @multi_xfer: Pointer to the geni_i3c_gpi_multi_desc_xfer
 * @transfer_timeout_msecs: Timeout value in milliseconds
 * @transfer_comp: Completion object of the transfer
 *
 * This function waits for the completion of each processed transfer messages
 * based on the interrupts generated upon transfer completion.
 *
 * Return: On success returns 0, -ETIMEDOUT on timeout.
 */
static int geni_i3c_gpi_multi_xfer_timeout_handler(struct geni_i3c_dev *gi3c,
						   struct geni_i3c_gpi_multi_desc_xfer *multi_xfer,
						   u32 transfer_timeout_msecs,
						   struct completion *transfer_comp)
{
	int i;
	u32 max_irq_cnt, time_left;

	max_irq_cnt = gi3c->num_msgs / QCOM_I3C_GPI_NUM_MSGS_PER_IRQ;
	if (gi3c->num_msgs % QCOM_I3C_GPI_NUM_MSGS_PER_IRQ)
		max_irq_cnt++;

	i3c_trace_log(gi3c->se.dev, "Total irq count expected:%d\n", max_irq_cnt);
	for (i = 0; i < max_irq_cnt; i++) {
		if (max_irq_cnt != multi_xfer->irq_cnt) {
			time_left = wait_for_completion_timeout(transfer_comp,
								transfer_timeout_msecs);
			i3c_trace_log(gi3c->se.dev, "%s: irq recvd multi_xfer_irq_cnt:%d\n",
				      __func__, multi_xfer->irq_cnt);
			if (!time_left) {
				dev_err(gi3c->se.dev, "Multi Transfer timeout\n");
				i3c_trace_log(gi3c->se.dev, "Multi Transfer timeout\n");
				geni_i3c_dump_dbg_regs(gi3c, gi3c->se.base);
				return -ETIMEDOUT;
			}
			/*
			 * Woken by a failed transfer. Return the error the
			 * callback recorded instead of waiting for batches
			 * that the halted channel will never complete.
			 */
			if (gi3c->err)
				return gi3c->err;
		}
		if (gi3c->num_msgs > multi_xfer->msg_idx_cnt)
			return 0;
	}

	return 0;
}

static void geni_i3c_abort_xfer(struct geni_i3c_dev *gi3c)
{
	unsigned long time_remaining;
	unsigned long flags;

	reinit_completion(&gi3c->done);
	spin_lock_irqsave(&gi3c->irq_lock, flags);
	geni_i3c_handle_err(gi3c, GENI_TIMEOUT);
	geni_se_abort_m_cmd(&gi3c->se);
	spin_unlock_irqrestore(&gi3c->irq_lock, flags);
	time_remaining = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
	if (!time_remaining) {
		dev_err(gi3c->se.dev, "Timeout abort_m_cmd\n");
		geni_i3c_dump_dbg_regs(gi3c, gi3c->se.base);
	}
}

static int geni_i3c_prep_multi_desc_buf_and_submit(struct geni_i3c_dev *gi3c, void *dma_buf,
						   dma_addr_t addr, int len)
{
	struct geni_i3c_gpi_multi_desc_xfer *gi3c_gpi_xfer = NULL;
	int ret;
	u32 msg_idx;

	gi3c_gpi_xfer = &gi3c->i3c_multi_desc_config;
	msg_idx = gi3c_gpi_xfer->msg_idx_cnt;
	i3c_trace_log(gi3c->se.dev, "buf_idx:%d cnt:%d\n", gi3c_gpi_xfer->buf_idx,
		      gi3c_gpi_xfer->msg_idx_cnt);
	gi3c_gpi_xfer->dma_buf[gi3c_gpi_xfer->buf_idx] = dma_buf;
	gi3c_gpi_xfer->dma_addr[gi3c_gpi_xfer->buf_idx] = addr;
	gi3c_gpi_xfer->dma_len[gi3c_gpi_xfer->buf_idx] = len;
	gi3c_gpi_xfer->msg_idx_cnt++;
	gi3c_gpi_xfer->buf_idx = (msg_idx + 1) % QCOM_I3C_GPI_MAX_NUM_MSGS;

	if ((msg_idx == (gi3c->num_msgs - 1)) ||
	    (msg_idx && (((msg_idx + 1) % QCOM_I3C_GPI_NUM_MSGS_PER_IRQ) == 0))) {
		reinit_completion(&gi3c->done);
		/*
		 * Ensure done->done = 0 is visible to all CPUs before
		 * wait_for_completion_timeout() reads it.
		 */
		smp_mb();
	}

	dma_async_issue_pending(gi3c->tx_c);
	if ((msg_idx == (gi3c->num_msgs - 1)) || (gi3c_gpi_xfer->msg_idx_cnt >=
	     QCOM_I3C_GPI_MAX_NUM_MSGS + gi3c_gpi_xfer->freed_msg_cnt)) {
		ret = geni_i3c_gpi_multi_xfer_timeout_handler(gi3c, gi3c_gpi_xfer, XFER_TIMEOUT,
							      &gi3c->done);
		if (ret) {
			/*
			 * Keep the error recorded by the callback. Overwriting
			 * it here hides the bus error behind the timeout code.
			 */
			if (!gi3c->err)
				gi3c->err = ret;
			dev_err(gi3c->se.dev,
				"I3C multi write msg transfer failed: %d\n", gi3c->err);
			i3c_trace_log(gi3c->se.dev, "Error:%d ret:%d msg_idx_cnt:%d\n",
				      gi3c->err, ret, gi3c_gpi_xfer->msg_idx_cnt);
			return gi3c->err;
		}
	}

	return 0;
}

static int geni_i3c_gpi_get_xfer_params(struct geni_i3c_dev *gi3c,
					 struct geni_i3c_xfer_ccc_params *xfers,
					 void *xfer, struct gpi_i3c_config *peripheral,
					 unsigned int *op, u16 *len, void **dma_buf,
					 enum dma_data_direction *map_dirn,
					 enum dma_transfer_direction *dma_dirn)
{
	switch (xfers->is_cmd_xfer) {
	case I3C_XFER: {
		struct i3c_priv_xfer *pxfer = xfer;

		if (!pxfer)
			return -EINVAL;
		*len = pxfer->len;
		*dma_buf = (*op == I3C_PRIVATE_WRITE) ?
			   (u8 *)pxfer->data.out : (u8 *)pxfer->data.in;
		*map_dirn = (*op == I3C_PRIVATE_WRITE) ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
		*dma_dirn = (*op == I3C_PRIVATE_WRITE) ? DMA_MEM_TO_DEV : DMA_DEV_TO_MEM;
		break;
	}
	case I2C_XFER: {
		struct i2c_msg *msg = xfer;

		if (!msg)
			return -EINVAL;
		*len = msg->len;
		*dma_buf = msg->buf;
		*map_dirn = (*op == I3C_I2C_WRITE) ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
		*dma_dirn = (*op == I3C_I2C_WRITE) ? DMA_MEM_TO_DEV : DMA_DEV_TO_MEM;
		break;
	}
	case CCC_CMD: {
		struct i3c_ccc_cmd *cmd = xfer;

		*len = cmd->dests->payload.len;
		*dma_buf = cmd->dests->payload.data;
		*map_dirn = gi3c->cur_is_write ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
		*dma_dirn = gi3c->cur_is_write ? DMA_MEM_TO_DEV : DMA_DEV_TO_MEM;
		break;
	}
	case DAA_OPS:
		if (gi3c->cur_len == DAA_PID_LEN)
			gi3c->cur_is_write = false;
		else
			gi3c->cur_is_write = true;

		*dma_buf = gi3c->cur_buf;
		*map_dirn = gi3c->cur_is_write ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
		*dma_dirn = gi3c->cur_is_write ? DMA_MEM_TO_DEV : DMA_DEV_TO_MEM;
		*len = gi3c->cur_len;
		break;

	default:
		if (gi3c->cur_len == DAA_PID_LEN) {
			*len = DAA_PID_LEN;
			peripheral->is_write = 0;
			gi3c->cur_is_write = false;
			*op = I3C_I2C_READ;
		} else {
			gi3c->cur_is_write = true;
			*op = I3C_I2C_WRITE;
			*len = gi3c->cur_len;
			peripheral->is_write = 1;

			peripheral->chain_bit = (*len > 0);
			peripheral->ieot = (*len == 0);
			peripheral->ieob = 0;
			if (*len)
				peripheral->set_dma_tre = 1;

			peripheral->i3c_nack_ibi = 1;
			peripheral->i2c_bypass_addr_phase = 1;
			peripheral->stop_stretch = 1;

			peripheral->i3c_cont_mode = 0;
			peripheral->use_7e = 0;
		}

		*dma_buf = gi3c->cur_buf;
		*map_dirn = gi3c->cur_is_write ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
		*dma_dirn = gi3c->cur_is_write ? DMA_MEM_TO_DEV : DMA_DEV_TO_MEM;
		break;
	}

	return 0;
}

static int geni_i3c_gpi_exec_xfer(struct geni_i3c_dev *gi3c, struct geni_i3c_xfer_ccc_params *xfers,
				  void *xfer, struct dma_slave_config *config,
				  dma_addr_t *dma_addr_p, void **buf, unsigned int op,
				  struct dma_chan *dma_chan)
{
	struct geni_i3c_gpi_multi_desc_xfer *gi3c_gpi_xfer = NULL;
	struct gpi_i3c_config *peripheral;
	void *dma_buf;
	dma_addr_t addr = 0;
	enum dma_data_direction map_dirn;
	enum dma_transfer_direction dma_dirn;
	struct dma_async_tx_descriptor *desc;
	dma_cookie_t cookie;
	u32 msg_idx;
	bool tracked = false;
	int ret;
	u16 len;

	peripheral = config->peripheral_config;

	ret = geni_i3c_gpi_get_xfer_params(gi3c, xfers, xfer, peripheral, &op, &len,
					   &dma_buf, &map_dirn, &dma_dirn);
	if (ret)
		return ret;

	if (!dma_buf)
		return -ENOMEM;

	if (len) {
		addr = dma_map_single(gi3c->se.dev->parent, dma_buf, len, map_dirn);
		if (dma_mapping_error(gi3c->se.dev->parent, addr)) {
			dev_err(gi3c->se.dev, "dma_map_single() failed before preparing TREs\n");
			return -ENOMEM;
		}
	}

	if (gi3c->is_tx_multi_desc_xfer) {
		gi3c_gpi_xfer = &gi3c->i3c_multi_desc_config;
		msg_idx = gi3c_gpi_xfer->msg_idx_cnt;
		i3c_trace_log(gi3c->se.dev, "msg_idx:%d\n", msg_idx);

		if (((msg_idx + 1) % QCOM_I3C_GPI_NUM_MSGS_PER_IRQ))
			peripheral->dma_flags = DMA_CTRL_ACK;
		else
			peripheral->dma_flags = DMA_PREP_INTERRUPT | DMA_CTRL_ACK;

		/* BEI bit to be cleared for last TRE */
		if (msg_idx == gi3c->num_msgs - 1)
			peripheral->dma_flags = DMA_PREP_INTERRUPT | DMA_CTRL_ACK;
	} else {
		peripheral->dma_flags = DMA_PREP_INTERRUPT | DMA_CTRL_ACK;
	}

	peripheral->op = op;

	ret = dmaengine_slave_config(dma_chan, config);
	if (ret) {
		dev_err(gi3c->se.dev, "dma config error: %d for op:%d\n", ret, op);
		goto err_unmap;
	}

	desc = dmaengine_prep_slave_single(dma_chan, addr, len, dma_dirn, peripheral->dma_flags);
	if (!desc && !(peripheral->dma_flags & DMA_PREP_INTERRUPT)) {
		dev_dbg(gi3c->se.dev, "prep_slave_single failed: addr=%pad len=%u dir=%d",
			&addr, len, dma_dirn);

		peripheral->dma_flags |= DMA_PREP_INTERRUPT;
		desc = dmaengine_prep_slave_single(dma_chan, addr, len, dma_dirn,
						   peripheral->dma_flags);
	}

	if (!desc) {
		ret = -EIO;
		i3c_trace_log(gi3c->se.dev, "dmaengine_prep_slave_single() failed: %d\n", ret);
		goto err_unmap;
	}

	desc->callback_result = i3c_gpi_cb_result;
	desc->callback_param = gi3c;

	cookie = dmaengine_submit(desc);
	if (dma_submit_error(cookie)) {
		dev_err(gi3c->se.dev,
			"%s: dmaengine_submit failed (%d)\n", __func__, cookie);
		ret = -EINVAL;
		goto err_unmap;
	}

	if (gi3c->is_tx_multi_desc_xfer) {
		/*
		 * The buffer is recorded in the tracking array as soon as
		 * this is entered, so ownership passes to the caller's
		 * cleanup even when the call below fails.
		 */
		tracked = true;
		ret = geni_i3c_prep_multi_desc_buf_and_submit(gi3c, dma_buf, addr, len);
		if (ret)
			goto err_unmap;
	} else {
		/* Non multi descriptor message transfer */
		*buf = dma_buf;
		*dma_addr_p = addr;
	}

	return 0;

err_unmap:
	i3c_trace_log(gi3c->se.dev, "Error:%d, jumped to err_unmap\n", gi3c->err);
	/*
	 * Once recorded, the buffer is owned by
	 * geni_i3c_gpi_multi_desc_unmap(), which the caller runs on the error
	 * path, and releasing it here as well would free the same mapping
	 * twice. Before that it is still ours, so release it.
	 */
	if (len && !tracked)
		dma_unmap_single(gi3c->se.dev->parent, addr, len, map_dirn);

	if (gi3c->err)
		ret = (gi3c->err == -EBUSY) ? I3C_ERROR_M2 : gi3c->err;

	return ret;
}

static void geni_i3c_prepare_peripheral(struct geni_i3c_dev *gi3c,
					struct gpi_i3c_config *peripheral, bool is_write, u32 len,
					unsigned int op)
{
	const struct geni_i3c_clk_settings *cfg = gi3c->clk_cfg;

	peripheral->i2c_t_low_cnt = cfg->i2c_t_low_cnt;
	peripheral->i2c_t_high_cnt = cfg->i2c_t_high_cnt;
	peripheral->i2c_t_cycle_cnt = cfg->i2c_t_cycle_cnt;
	peripheral->i3c_t_high_cnt = cfg->i3c_t_high_cnt;
	peripheral->i3c_t_cycle_cnt = cfg->i3c_t_cycle_cnt;
	peripheral->clk_div = cfg->clk_div;
	peripheral->clk_dfs = 0;
	peripheral->i2c_speed_scale = 0;
	peripheral->pack_enable = I3C_PACK_TX | I3C_PACK_RX;
	peripheral->clk_dfs = gi3c->dfs_idx;
	gi3c->cur_len = len;
	peripheral->len = len;
	gi3c->cur_is_write = is_write;
	peripheral->is_write = is_write;

	if (!is_write) {
		if (op) {
			peripheral->set_config_tre = 1;
			peripheral->set_go_tre = 1;
			peripheral->set_dma_tre = 0;
			peripheral->link_rx = 1;
			peripheral->ieob = 0;
			peripheral->ieot = 0;
		} else {
			peripheral->set_config_tre = 0;
			peripheral->set_go_tre = 0;
			peripheral->set_dma_tre = 1;
			peripheral->link_rx = 0;
			peripheral->ieot = 1;
			peripheral->ieob = 0;
		}

		peripheral->chain_bit = 0;
		peripheral->stop_stretch = 0;

		/* is_write = 1 for DAA read with GO TRE link_rx = 1 */
		if (op == I3C_I2C_READ) {
			gi3c->cur_is_write = false;
			peripheral->use_7e = 0;
			peripheral->link_rx = 1;
			peripheral->chain_bit = 0;
			peripheral->i3c_nack_ibi = 0;
			peripheral->i3c_cont_mode = 0;
			peripheral->stop_stretch = 1;
		}
	} else {
		peripheral->set_go_tre = 1;
		/*
		 * For multi descriptor sending config TRE only for first message.
		 * For rest all messages do not send config TRE.
		 */
		if (gi3c->is_tx_multi_desc_xfer && gi3c->i3c_multi_desc_config.msg_idx_cnt)
			peripheral->set_config_tre = 0;
		else
			peripheral->set_config_tre = 1;

		if (len)
			peripheral->set_dma_tre = 1;

		if (peripheral->len) {
			peripheral->chain_bit = 1;
		} else {
			peripheral->chain_bit = 0;
			peripheral->ieot = 1;
		}

		if (op != I3C_I2C_READ) {
			peripheral->chain_bit = (len > 0);
			peripheral->ieot = (len == 0);
		}
	}

	if (gi3c->is_le_vm)
		peripheral->set_config_tre = 0;
}

/**
 * geni_i3c_check_multi_desc_mode() - Determine if multi-descriptor BEI mode applies
 * @gi3c: I3C device handle
 * @ops_xfers: Transfer parameters containing transfer type and message array
 * @num_xfers: Number of transfers in the batch
 *
 * Sets gi3c->is_tx_multi_desc_xfer to true only when all transfers in the
 * batch are writes and the count meets the minimum threshold. Read transfers
 * disable the BEI optimization.
 */
static void geni_i3c_check_multi_desc_mode(struct geni_i3c_dev *gi3c,
					   struct geni_i3c_xfer_ccc_params *ops_xfers,
					   int num_xfers)
{
	bool is_write;
	int i;

	if (num_xfers < QCOM_I3C_MIN_NUM_OF_MSGS_MULTI_DESC)
		return;

	gi3c->is_tx_multi_desc_xfer = true;
	for (i = 0; i < num_xfers; i++) {
		if (ops_xfers->is_cmd_xfer == I3C_XFER)
			is_write = !ops_xfers->priv_xfers[i].rnw;
		else if (ops_xfers->is_cmd_xfer == I2C_XFER)
			is_write = !(ops_xfers->i2c_msgs[i].flags & I2C_M_RD);
		else
			break;

		if (!is_write) {
			/*
			 * Multi descriptor transfer with BEI support is enabled
			 * for write transfers only.
			 * TODO: Add BEI optimization support for read transfers.
			 */
			gi3c->is_tx_multi_desc_xfer = false;
			break;
		}
	}
}

static int geni_i3c_levm_setup_gpi(struct geni_i3c_dev *gi3c)
{
	int ret;

	if (!gi3c->is_le_vm)
		return 0;

	if (!gi3c->tx_c) {
		ret = setup_gpi_dma(gi3c);
		if (ret) {
			dev_err(gi3c->se.dev, "setup gpi dma failed, ret:%d\n", ret);
			return -EINVAL;
		}
	}

	return 0;
}

static int geni_i3c_gpi_prep_xfer(struct geni_i3c_dev *gi3c,
				  struct geni_i3c_xfer_ccc_params *ops_xfers, u8 dyn_addr,
				  int num_xfers)
{
	struct geni_i3c_gpi_multi_desc_xfer *tx_multi_xfer;
	struct dma_slave_config config = {};
	struct gpi_i3c_config peripheral = {};
	dma_addr_t tx_addr = 0, rx_addr = 0;
	void *tx_buf = NULL, *rx_buf = NULL;
	bool is_write = false;
	unsigned long time_left;
	unsigned int op = 0;
	int i, ret = 0;
	void *buf;
	u32 len = 0;

	geni_i3c_levm_setup_gpi(gi3c);
	config.peripheral_config = &peripheral;
	config.peripheral_size = sizeof(peripheral);

	gi3c->num_msgs = num_xfers;
	gi3c->is_tx_multi_desc_xfer = false;
	gi3c->tx_irq_cnt = 0;

	tx_multi_xfer = &gi3c->i3c_multi_desc_config;
	memset(tx_multi_xfer, 0, sizeof(*tx_multi_xfer));

	/*
	 * Determine whether multi-descriptor BEI mode can be used for this
	 * batch (all-write transfers with count >= minimum threshold).
	 */
	geni_i3c_check_multi_desc_mode(gi3c, ops_xfers, num_xfers);

	gi3c->num_msgs = num_xfers;
	i3c_trace_log(gi3c->se.dev, "Preparing for xfer, num_xfers:%d\n", num_xfers);

	for (i = 0; i < num_xfers; i++) {
		void *cur_xfer = NULL;

		gi3c->err = 0;
		peripheral.stop_stretch = (i < num_xfers - 1);

		switch (ops_xfers->is_cmd_xfer) {
		case I3C_XFER: {
			struct i3c_priv_xfer *pxfer = &ops_xfers->priv_xfers[i];

			is_write = !pxfer->rnw;
			len = pxfer->len;
			buf = is_write ? (u8 *)pxfer->data.out : (u8 *)pxfer->data.in;
			op = is_write ? I3C_PRIVATE_WRITE : I3C_PRIVATE_READ;
			cur_xfer = pxfer;
			peripheral.addr_slave = dyn_addr;
			break;
		}
		case I2C_XFER: {
			struct i2c_msg *msg = &ops_xfers->i2c_msgs[i];

			is_write = !(msg->flags & I2C_M_RD);
			len = msg->len;
			buf = msg->buf;
			op = is_write ? I3C_I2C_WRITE : I3C_I2C_READ;
			cur_xfer = msg;
			peripheral.addr_slave = msg->addr;
			break;
		}
		case DAA_OPS:
			if (op == I3C_I2C_READ && gi3c->cur_len == DAA_PID_LEN) {
				is_write = false;
				len = DAA_PID_LEN;
				buf = gi3c->cur_buf;
				cur_xfer = NULL;
			} else {
				is_write = true;
				len = 1;
				buf = gi3c->cur_buf;
				op = I3C_I2C_WRITE;
				cur_xfer = NULL;
			}
			break;

		default:
			return -EINVAL;
		}

		i3c_trace_log(gi3c->se.dev, "msg[%d].len:%d op:%d addr:0x%02x\n",
			      i, len, op, peripheral.addr_slave);

		reinit_completion(&gi3c->done);
		/*
		 * Ensure done->done = 0 is visible to all CPUs before
		 * wait_for_completion_timeout() reads it.
		 */
		smp_mb();


		/* Set LOCK and UNLOCK flags for shared SE */
		if (gi3c->is_shared || gi3c->is_le_vm) {
			peripheral.set_lock_tre = (i == 0);
			peripheral.set_unlock_tre = (i == num_xfers - 1);
		}

		if (is_write) {
			geni_i3c_prepare_peripheral(gi3c, &peripheral, is_write, len, op);
			tx_buf = buf;
			ret = geni_i3c_gpi_exec_xfer(gi3c, ops_xfers, cur_xfer, &config,
						     &tx_addr, &tx_buf, op, gi3c->tx_c);
			if (ret)
				goto err;
			i3c_trace_log(gi3c->se.dev, "WRITE operation: ret:%d\n", ret);
		} else {
			geni_i3c_prepare_peripheral(gi3c, &peripheral, is_write, len, op);
			peripheral.stop_stretch = (i < (num_xfers - 1));
			tx_buf = buf;
			ret = geni_i3c_gpi_exec_xfer(gi3c, ops_xfers, cur_xfer, &config,
						     &tx_addr, &tx_buf, op, gi3c->tx_c);
			if (ret)
				goto err;

			/* Handle I3C_I2C_READ exception between DAA and mixed bus read */
			rx_buf = buf;
			op = 0;

			/*
			 * Clearing lock/unlock TRE'S for rx_c, lock/unlock
			 * tre submitted through tx_c.
			 */
			if (gi3c->is_shared) {
				peripheral.set_lock_tre = 0;
				peripheral.set_unlock_tre = 0;
			}

			geni_i3c_prepare_peripheral(gi3c, &peripheral, is_write, len, op);
			ret = geni_i3c_gpi_exec_xfer(gi3c, ops_xfers, cur_xfer, &config,
						     &rx_addr, &rx_buf, op, gi3c->rx_c);
			if (ret)
				goto err;
			i3c_trace_log(gi3c->se.dev, "READ operation Queued, ret:%d\n", ret);
			dma_async_issue_pending(gi3c->rx_c);
		}

		if (!gi3c->is_tx_multi_desc_xfer) {
			dma_async_issue_pending(gi3c->tx_c);
			time_left = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
			if (!time_left) {
				i3c_trace_log(gi3c->se.dev, "Timeout: time_left:%d\n", time_left);
				gi3c->err = -ETIMEDOUT;
			}
		}

		if (gi3c->err) {
			ret = gi3c->err;
			if (ops_xfers->is_cmd_xfer == I3C_XFER && !is_write) {
				struct i3c_priv_xfer *pxfer = &ops_xfers->priv_xfers[i];

				pxfer->actual_len = gi3c->read_len ?
						    gi3c->read_len : pxfer->len;
				i3c_trace_log(gi3c->se.dev, "act_len:%d len:%d read_len:%d\n",
					      pxfer->actual_len, pxfer->len, gi3c->read_len);
			}
			goto err;
		}

		i3c_trace_log(gi3c->se.dev, "Before unmap :%d tx_irq_cnt:%d irq_cnt:%d\n",
			      i, tx_multi_xfer->irq_cnt, gi3c->tx_irq_cnt);

		if (!gi3c->is_tx_multi_desc_xfer) {
			geni_i3c_gpi_unmap(gi3c, len, tx_buf, tx_addr, rx_buf, rx_addr);
		} else if (gi3c->tx_irq_cnt != tx_multi_xfer->irq_cnt) {
			i3c_trace_log(gi3c->se.dev, "%s unmap start:%d\n", __func__, i);
			gi3c->tx_irq_cnt = tx_multi_xfer->irq_cnt;
			geni_i3c_gpi_multi_desc_unmap(gi3c, ops_xfers, &peripheral);
				i3c_trace_log(gi3c->se.dev, "unmap end:%d\n", i);
		}
	}

	return 0;
err:
	/*
	 * -ENODATA set for early read termination (T-bit)
	 * FW treat this as success hence SW should not perform GPI cleanup here.
	 */
	if (ret != -ENODATA) {
		dev_err(gi3c->se.dev, "GPI data transfer failed: %d\n", ret);
		gpi_dump_for_geni(gi3c->tx_c);
		i3c_trace_log(gi3c->se.dev, "GPI data transfer failed, ret:%d\n", ret);
		geni_i3c_dump_dbg_regs(gi3c, gi3c->se.base);
		dmaengine_terminate_sync(gi3c->rx_c);
		dmaengine_terminate_sync(gi3c->tx_c);
	}
	if (gi3c->is_tx_multi_desc_xfer)
		geni_i3c_gpi_multi_desc_unmap(gi3c, ops_xfers, &peripheral);
	else
		geni_i3c_gpi_unmap(gi3c, len, tx_buf, tx_addr, rx_buf, rx_addr);

	/*
	 * -ENODATA set for early read termination (T-bit)
	 * treat as success and keep read_len.
	 */
	if (ret == -ENODATA) {
		i3c_trace_log(gi3c->se.dev, "GPI data transfer failed early read: %d\n", ret);
		gi3c->err = 0;
		ret = 0;
	} else if (ret || gi3c->err) {
		/* NACK is referred as -EBUSY as per geni_i3c_handle_err */
		ret = (ret == -EBUSY) ? I3C_ERROR_M2 : gi3c->err;
		i3c_trace_log(gi3c->se.dev, "Error: %d\n", ret);
	}

	return ret;
}

static int geni_i3c_fifo_dma_exec_xfer(struct geni_i3c_dev *gi3c, struct geni_i3c_xfer_params *xfer)
{
	bool is_write = gi3c->cur_is_write;
	dma_addr_t tx_dma = 0, rx_dma = 0;
	unsigned long time_remaining;
	u32 len = gi3c->cur_len;
	int ret;

	reinit_completion(&gi3c->done);
	geni_se_select_mode(&gi3c->se, xfer->mode);

	gi3c->err = 0;
	gi3c->cur_idx = 0;

	if (is_write) {
		dev_dbg(gi3c->se.dev, "I3C cmd:0x%x param:0x%x WRITE len:%d\n",
			xfer->m_cmd, xfer->m_param, len);

		writel_relaxed(len, gi3c->se.base + SE_I3C_TX_TRANS_LEN);
		geni_se_setup_m_cmd(&gi3c->se, xfer->m_cmd, xfer->m_param);

		if (xfer->mode == GENI_SE_DMA) {
			ret = geni_se_tx_dma_prep(&gi3c->se, gi3c->cur_buf, len, &tx_dma);
			if (ret) {
				xfer->mode = GENI_SE_FIFO;
				geni_se_select_mode(&gi3c->se, xfer->mode);
			}
		}

		if (xfer->mode == GENI_SE_FIFO && len > 0) /* Get FIFO IRQ */
			writel_relaxed(1, gi3c->se.base + SE_GENI_TX_WATERMARK_REG);
	} else {
		dev_dbg(gi3c->se.dev, "I3C cmd:0x%x param:0x%x READ len:%d\n",
			xfer->m_cmd, xfer->m_param, len);
		writel_relaxed(len, gi3c->se.base + SE_I3C_RX_TRANS_LEN);
		geni_se_setup_m_cmd(&gi3c->se, xfer->m_cmd, xfer->m_param);
		if (xfer->mode == GENI_SE_DMA) {
			ret = geni_se_rx_dma_prep(&gi3c->se, gi3c->cur_buf, len, &rx_dma);
			if (ret) {
				xfer->mode = GENI_SE_FIFO;
				geni_se_select_mode(&gi3c->se, xfer->mode);
			}
		}
	}

	time_remaining = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
	if (!time_remaining) {
		unsigned long flags;

		dev_dbg(gi3c->se.dev, "Timeout completing transfer\n");
		spin_lock_irqsave(&gi3c->irq_lock, flags);
		geni_i3c_handle_err(gi3c, GENI_TIMEOUT);
		gi3c->cur_buf = NULL;
		spin_unlock_irqrestore(&gi3c->irq_lock, flags);
		geni_i3c_abort_xfer(gi3c);
	}

	if (xfer->mode == GENI_SE_DMA) {
		reinit_completion(&gi3c->done);
		if (gi3c->err) {
			if (is_write)
				writel_relaxed(1, gi3c->se.base + SE_DMA_TX_FSM_RST);
			else
				writel_relaxed(1, gi3c->se.base + SE_DMA_RX_FSM_RST);

			time_remaining = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
			dev_dbg(gi3c->se.dev, "Timeout completing DMA transfer\n");
		}

		if (is_write)
			geni_se_tx_dma_unprep(&gi3c->se, tx_dma, len);
		else
			geni_se_rx_dma_unprep(&gi3c->se, rx_dma, len);
	}

	ret = gi3c->err;
	if (gi3c->err)
		dev_err(gi3c->se.dev, "I3C transaction error :%d\n", gi3c->err);

	gi3c->cur_len = 0;
	gi3c->cur_idx = 0;
	if (gi3c->err)
		ret = (ret == -EBUSY) ? I3C_ERROR_M2 : gi3c->err;

	return ret;
}

static int geni_i3c_fifo_dma_prep_xfer(struct geni_i3c_dev *gi3c,
				       struct geni_i3c_xfer_ccc_params *ops_xfers,
				       u8 dyn_addr, int num_xfers)
{
	int i, ret = 0;
	bool use_7e = false;

	for (i = 0; i < num_xfers; i++) {
		bool is_write = true;
		u8 *buf = NULL;
		u32 len = 0;

		if (ops_xfers->is_cmd_xfer == I3C_XFER) {
			gi3c->cur_i3c_xfer = &ops_xfers->priv_xfers[i];
			is_write = !gi3c->cur_i3c_xfer->rnw;
			buf = is_write ? (u8 *)gi3c->cur_i3c_xfer->data.out :
					(u8 *)gi3c->cur_i3c_xfer->data.in;
			len = gi3c->cur_i3c_xfer->len;

			gi3c->xfer->m_cmd = is_write ? I3C_PRIVATE_WRITE : I3C_PRIVATE_READ;
			gi3c->xfer->m_param = (i < (num_xfers - 1)) ? STOP_STRETCH : 0;
			gi3c->xfer->m_param |= FIELD_PREP(SLAVE_ADDR_MASK, dyn_addr);
			gi3c->xfer->m_param |= (use_7e ? USE_7E : 0);
			gi3c->xfer->mode = len > FIFO_SIZE ? GENI_SE_DMA : GENI_SE_FIFO;
			use_7e = (i == num_xfers - 1);
		} else if (ops_xfers->is_cmd_xfer == I2C_XFER) {
			gi3c->cur_i2c_msg = &ops_xfers->i2c_msgs[i];
			is_write = (gi3c->cur_i2c_msg->flags & I2C_M_RD) ? false : true;
			buf = gi3c->cur_i2c_msg->buf;
			len = gi3c->cur_i2c_msg->len;

			gi3c->xfer->m_cmd = is_write ? I3C_I2C_WRITE : I3C_I2C_READ;
			gi3c->xfer->m_param = (i < (num_xfers - 1)) ? STOP_STRETCH : 0;
			gi3c->xfer->m_param |= FIELD_PREP(SLAVE_ADDR_MASK, gi3c->cur_i2c_msg->addr);
			gi3c->xfer->mode = len > FIFO_SIZE ? GENI_SE_DMA : GENI_SE_FIFO;
		} else if (ops_xfers->is_cmd_xfer == DAA_OPS) {
			if (!gi3c->cur_is_write) {
				is_write = false;
				gi3c->xfer->m_cmd = I3C_I2C_READ;
				gi3c->xfer->m_param = 0;
				gi3c->xfer->m_param |= STOP_STRETCH | CONTINUOUS_MODE_DAA | USE_7E;
				len = DAA_PID_LEN;
				gi3c->xfer->mode = len > FIFO_SIZE ? GENI_SE_DMA : GENI_SE_FIFO;
			} else {
				is_write = true;
				gi3c->xfer->m_cmd = I3C_I2C_WRITE;
				gi3c->xfer->m_param = 0;
				gi3c->xfer->m_param = STOP_STRETCH | BYPASS_ADDR_PHASE |
							IBI_NACK_TBL_CTRL;
				len = 1;
				gi3c->xfer->mode = len > FIFO_SIZE ? GENI_SE_DMA : GENI_SE_FIFO;
			}
		}

		gi3c->cur_is_write = is_write;
		if (buf)
			gi3c->cur_buf = buf;

		gi3c->cur_len = len;
		ret = geni_i3c_fifo_dma_exec_xfer(gi3c, gi3c->xfer);
		if (ret)
			break;
	}

	if (ret)
		ret = (ret == -EBUSY) ? I3C_ERROR_M2 : gi3c->err;

	return ret;
}

static int geni_i3c_get_dynamic_addr(struct geni_i3c_dev *gi3c, struct i3c_master_controller *m,
				     u64 pid)
{
	u8 addr = I3C_START_ADDR;
	bool enum_slv = false;
	int ret;
	struct i3c_dev_boardinfo *i3cboardinfo = NULL, *boardinfo = NULL;
	struct i3c_dev_desc *i3cdev;
	bool found = false;

	list_for_each_entry(boardinfo, &m->boardinfo.i3c, node) {
		if (pid == boardinfo->pid) {
			i3c_trace_log(gi3c->se.dev, "PID 0x:%llx matched with boardinfo\n", pid);
			i3cboardinfo = boardinfo;
			found = true;
			break;
		}
	}

	if (found && i3cboardinfo->init_dyn_addr > I3C_START_ADDR &&
	    i3cboardinfo->init_dyn_addr < I3C_MAX_ADDR)
		addr = i3cboardinfo->init_dyn_addr;

	ret = i3c_master_get_free_addr(m, addr);
	if (ret < 0) {
		dev_err(gi3c->se.dev,
			"error:%d get_free_addr(), pid:0x%llx\n", ret, pid);
		return ret;
	}

	addr = (u8)ret;
	if (found && i3cboardinfo->init_dyn_addr) {
		i3c_bus_for_each_i3cdev(&m->bus, i3cdev) {
			if (i3cdev->info.pid == pid) {
				enum_slv = true;
				break;
			}
		}

		if (enum_slv) {
			addr = i3cdev->info.dyn_addr;
			i3c_trace_log(gi3c->se.dev,
				"assigning enumrated dev addr:0x%x for pid:%llx\n",
				addr, pid);
		} else {
			i3c_trace_log(gi3c->se.dev, "new dev: assigning addr:0x%x for pid:0x%llx\n",
				ret, pid);
		}
	} else {
		i3c_trace_log(gi3c->se.dev, "assigning addr:0x%x for pid:0x%llx\n", ret, pid);
	}

	if (!enum_slv)
		set_new_addr_slot(gi3c->newaddrslots, addr);

	return addr;
}

static void geni_i3c_perform_daa(struct geni_i3c_dev *gi3c)
{
	int ret;
	u8 *rx_buf, *tx_buf;
	bool is_write;
	u32 op;
	struct i3c_master_controller *m = &gi3c->ctrlr;
	struct dma_slave_config config = {};
	struct gpi_i3c_config peripheral = {};
	dma_addr_t tx_addr = 0, rx_addr = 0;
	unsigned long time_left;

	/* Ensure its not a multi descriptor transfer for DAA path */
	gi3c->is_tx_multi_desc_xfer = false;

	config.peripheral_config = &peripheral;
	config.peripheral_size = sizeof(peripheral);

	/* Use kzalloc instead of devm_kzalloc to avoid issues with device lifecycle */
	rx_buf = kzalloc(DAA_PID_LEN, GFP_KERNEL);
	if (!rx_buf)
		return;

	tx_buf = kzalloc(DAA_PID_LEN, GFP_KERNEL);
	if (!tx_buf) {
		kfree(rx_buf);
		return;
	}

	i3c_trace_log(gi3c->se.dev, "DAA operation started\n");
	while (1) {
		u8 len = DAA_PID_LEN;
		u64 pid;
		u16 mid;
		u8 bcr, dcr, addr = 0;
		struct geni_i3c_xfer_ccc_params ops_xfers;

		/* Phase 1: Read PID from device */
		is_write = false;
		if (gi3c->gpi_mode) {
			reinit_completion(&gi3c->done);
			op = I3C_I2C_READ;
			gi3c->op = I3C_I2C_READ;
			gi3c->cur_buf = tx_buf;
			gi3c->cur_is_write = false;
			gi3c->cur_len = len;

			peripheral.is_write = false;
			peripheral.ieob = 0;
			peripheral.ieot = 0;
			peripheral.link_rx = 1;
			peripheral.len = DAA_PID_LEN;
			peripheral.chain_bit = 0;
			peripheral.i3c_nack_ibi = 1;
			peripheral.i3c_cont_mode = 1;
			peripheral.stop_stretch = 1;
			peripheral.use_7e = 1;
			peripheral.set_config_tre = 0;
			peripheral.set_go_tre = 1;
			peripheral.set_dma_tre = 0;

			i3c_trace_log(gi3c->se.dev, "DAA: Starting PID read operation\n");
			ret = geni_i3c_gpi_exec_xfer(gi3c, &ops_xfers, NULL, &config,
						     &tx_addr, (void *)&tx_buf, op, gi3c->tx_c);
			if (ret)
				i3c_trace_log(gi3c->se.dev, "PID read TX failed, ret:%d\n", ret);

			gi3c->cur_len = len;
			gi3c->cur_buf = rx_buf;

			peripheral.set_go_tre = 0;
			peripheral.set_config_tre = 0;
			peripheral.set_dma_tre = 1;
			peripheral.ieob = 0;
			peripheral.ieot = 1;
			peripheral.link_rx = 0;
			peripheral.is_write = 0;

			ret = geni_i3c_gpi_exec_xfer(gi3c, &ops_xfers, NULL, &config,
						     &rx_addr, (void *)&rx_buf, op, gi3c->rx_c);
			if (ret)
				i3c_trace_log(gi3c->se.dev, "PID Read RX failed, ret:%d\n", ret);
			dma_async_issue_pending(gi3c->rx_c);
			dma_async_issue_pending(gi3c->tx_c);
			time_left = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
			if (!time_left)
				gi3c->err = -ETIMEDOUT;

			if (gi3c->err) {
				ret = gi3c->err;
				/* Bypass Nack Error */
				if (gi3c->err != -EIO) {
					i3c_trace_log(gi3c->se.dev,
						      "PID read operation failed:%d\n", gi3c->err);
					dev_dbg(gi3c->se.dev,
						"PID read operation failed:%d\n", ret);
				}
				goto daa_err;
			}
		} else {
			gi3c->xfer->m_cmd = I3C_I2C_READ;
			gi3c->xfer->m_param = STOP_STRETCH | CONTINUOUS_MODE_DAA |
					USE_7E | IBI_NACK_TBL_CTRL;
			gi3c->xfer->mode = len > FIFO_SIZE ? GENI_SE_DMA : GENI_SE_FIFO;
			gi3c->cur_is_write = false;
			gi3c->cur_buf = rx_buf;
			gi3c->cur_len = len;
			ret = geni_i3c_fifo_dma_prep_xfer(gi3c, &ops_xfers, 0, 1);
			if (ret) {
				dev_err(gi3c->se.dev, "FIFO DAA read failed: %d\n", ret);
				break;
			}
		}

		if (ret) {
			dev_err(gi3c->se.dev, "DAA get_pid failed\n");
			break;
		}

		/* Parse device information */
		dcr = FIELD_PREP(GENMASK(7, 0), gi3c->cur_buf[7]);
		bcr = FIELD_PREP(GENMASK(7, 0), gi3c->cur_buf[6]);
		pid = FIELD_PREP(GENMASK(47, 40), (u64)gi3c->cur_buf[0]) |
			FIELD_PREP(GENMASK(39, 32), (u64)gi3c->cur_buf[1]) |
			FIELD_PREP(GENMASK(31, 24), (u64)gi3c->cur_buf[2]) |
			FIELD_PREP(GENMASK(23, 16), (u64)gi3c->cur_buf[3]) |
			FIELD_PREP(GENMASK(15, 8), (u64)gi3c->cur_buf[4]) |
			FIELD_PREP(GENMASK(7, 0), (u64)gi3c->cur_buf[5]);
		mid = FIELD_PREP(GENMASK(47, 40), (u16)gi3c->cur_buf[0]) | ((u16)gi3c->cur_buf[1]);

		i3c_trace_log(gi3c->se.dev, "DAA time PID:0x%llx mid:0x%x\n", pid, mid);
		ret = geni_i3c_get_dynamic_addr(gi3c, m, pid);
		if (ret < 0)
			goto daa_err;

		addr = ret;
		/* Encode address with parity */
		tx_buf[0] = (addr & I3C_ADDR_MASK) << 1;
		tx_buf[0] |= ~(hweight8(addr & I3C_ADDR_MASK) & 1);

		/* Calculate CRC */
		if (tx_buf[0]) {
			u32 slaveid = addr;
			u32 ret = slaveid & 1u;
			u32 final = 0;

			while (slaveid) {
				slaveid >>= 1;
				ret = ret ^ (slaveid & 1u);
			}

			ret = ret ^ 1u;
			final = (addr << 1) | ret;
			tx_buf[0] = final;
		}

		i3c_trace_log(gi3c->se.dev,
			      "DAA: Assigning dynamic address: 0x%02x to device\n", tx_buf[0]);

		if (gi3c->gpi_mode) {
			len = 1;
			op = I3C_I2C_WRITE;
			gi3c->op = I3C_I2C_WRITE;
			gi3c->cur_buf = tx_buf;
			gi3c->cur_is_write = true;
			gi3c->cur_len = len;
			peripheral.len = len;

			peripheral.is_write = true;
			peripheral.ieot = 1;
			peripheral.link_rx = 0;
			peripheral.chain_bit = 0;
			peripheral.i3c_nack_ibi = 1;
			peripheral.i2c_bypass_addr_phase = 1;
			peripheral.stop_stretch = 1;
			peripheral.set_go_tre = 1;
			peripheral.set_dma_tre = 1;
			peripheral.set_config_tre = 0;

			reinit_completion(&gi3c->done);
			ret = geni_i3c_gpi_exec_xfer(gi3c, &ops_xfers, NULL, &config, &tx_addr,
						     (void *)&gi3c->cur_buf, op, gi3c->tx_c);
			if (ret) {
				i3c_trace_log(gi3c->se.dev,
					      "Error seting up DAA write, ret:%d\n", ret);
				goto daa_err;
			}

			dma_async_issue_pending(gi3c->tx_c);
			time_left = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
			if (!time_left) {
				gi3c->err = -ETIMEDOUT;
				i3c_trace_log(gi3c->se.dev,
					      "Timeout Error writing DAA assigned address\n");
			}

			if (gi3c->err) {
				ret = gi3c->err;
				geni_i3c_dump_dbg_regs(gi3c, gi3c->se.base);
				i3c_trace_log(gi3c->se.dev, "DAA write failed: %d\n", ret);
				goto daa_err;
			}

			peripheral.i2c_bypass_addr_phase = 0;
		} else {
			gi3c->xfer->m_cmd = I3C_I2C_WRITE;
			gi3c->xfer->m_param = STOP_STRETCH | BYPASS_ADDR_PHASE | IBI_NACK_TBL_CTRL;
			gi3c->xfer->mode = len > FIFO_SIZE ? GENI_SE_DMA : GENI_SE_FIFO;
			ops_xfers.is_cmd_xfer = DAA_OPS;

			gi3c->cur_is_write = true;
			gi3c->cur_buf = tx_buf;
			gi3c->cur_len = 1;
			ret = geni_i3c_fifo_dma_prep_xfer(gi3c, &ops_xfers, 0, 1);
			if (ret) {
				dev_err(gi3c->se.dev, "FIFO DAA write failed: %d\n", ret);
				break;
			}
		}

		if (ret)
			break;
	}

daa_err:
	gi3c->cur_buf = NULL;
	/* Clean up allocated buffers */
	kfree(rx_buf);
	kfree(tx_buf);
}

static int geni_i3c_fifo_dma_send_prep_cmd(struct geni_i3c_dev *gi3c,
					   struct geni_i3c_xfer_ccc_params *ops_xfers,
					   u8 dyn_addr, int num_xfers)
{
	struct i3c_ccc_cmd *cmd;
	int i, ret = 0;
	int len, stall;

	if (ops_xfers->is_cmd_xfer != CCC_CMD)
		return -EINVAL;

	for (i = 0; i < num_xfers; i++) {
		cmd = &ops_xfers->ccc_cmds[i];
		gi3c->cur_ccc_cmd = cmd;

		if (i >= cmd->ndests) {
			dev_err(gi3c->se.dev, "Invalid dest index %d for ndests %d\n",
				i, cmd->ndests);
			return -EINVAL;
		}

		len = cmd->dests[i].payload.len;
		stall = (i < (cmd->ndests - 1)) || (cmd->id == I3C_CCC_ENTDAA);
		gi3c->xfer->mode = (len > FIFO_SIZE) ?	GENI_SE_DMA : GENI_SE_FIFO;
		gi3c->xfer->m_param = (stall ? STOP_STRETCH : 0);
		gi3c->xfer->m_param |= FIELD_PREP(CCC_HDR_CMD_MSK, cmd->id);
		gi3c->xfer->m_param |= IBI_NACK_TBL_CTRL;

		if (cmd->id & I3C_CCC_DIRECT) {
			gi3c->xfer->m_param |= FIELD_PREP(SLAVE_ADDR_MASK, cmd->dests[i].addr);

			if (cmd->rnw) {
				gi3c->xfer->m_cmd = (i == 0) ? I3C_DIRECT_CCC_READ :
								I3C_PRIVATE_READ;
			} else {
				if (i == 0)
					gi3c->xfer->m_cmd = (len > 0) ? I3C_DIRECT_CCC_WRITE :
									I3C_DIRECT_CCC_ADDR_ONLY;
				else
					gi3c->xfer->m_cmd = I3C_PRIVATE_WRITE;
			}
		} else {
			gi3c->xfer->m_cmd = (len > 0) ? I3C_BCAST_CCC_WRITE :
							I3C_BCAST_CCC_ADDR_ONLY;
		}

		if (i == 0)
			gi3c->xfer->m_param |= USE_7E;
		gi3c->cur_is_write = !cmd->rnw;
		gi3c->cur_buf = (u8 *)cmd->dests[i].payload.data;
		gi3c->cur_len = len;

		if (len && !gi3c->cur_buf)
			return -EINVAL;

		ret = geni_i3c_fifo_dma_exec_xfer(gi3c, gi3c->xfer);
		if (ret)
			break;

		if (cmd->id == I3C_CCC_ENTDAA)
			geni_i3c_perform_daa(gi3c);
	}

	if (ret)
		ret = (ret == -EBUSY) ? I3C_ERROR_M2 : gi3c->err;

	return ret;
}

static int geni_i3c_gpi_exec_cmd(struct geni_i3c_dev *gi3c, struct geni_i3c_xfer_ccc_params *xfers,
				 void *xfer, struct dma_slave_config *config,
				 dma_addr_t *dma_addr_p, void **buf, unsigned int op,
				 struct dma_chan *dma_chan, enum dma_transfer_direction dma_dirn)
{
	struct gpi_i3c_config *peripheral = config->peripheral_config;
	struct dma_async_tx_descriptor *desc;
	enum dma_data_direction map_dirn;
	struct i3c_ccc_cmd *cmd;
	u8 *dma_buf = NULL;
	dma_cookie_t cookie;
	dma_addr_t addr = 0;
	u16 len = 0;
	int ret;

	cmd = (struct i3c_ccc_cmd *)xfers->ccc_cmds;
	len = cmd->dests->payload.len;
	gi3c->cur_is_write = !cmd->rnw;
	dma_buf = (u8 *)cmd->dests->payload.data;

	if (len) {
		if (!dma_buf)
			return -ENOMEM;

		map_dirn = gi3c->cur_is_write ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
		addr = dma_map_single(gi3c->se.dev->parent, dma_buf, len, map_dirn);
		if (dma_mapping_error(gi3c->se.dev->parent, addr)) {
			dev_err(gi3c->se.dev, "DMA mapping error\n");
			return -ENOMEM;
		}
	}

	peripheral->dma_flags = DMA_PREP_INTERRUPT | DMA_CTRL_ACK;
	peripheral->len = len;
	peripheral->op = op;

	ret = dmaengine_slave_config(dma_chan, config);
	if (ret) {
		dev_err(gi3c->se.dev, "DMA config error: %d for op:%d\n", ret, op);
		goto err_unmap;
	}

	desc = dmaengine_prep_slave_single(dma_chan, addr, len, dma_dirn, peripheral->dma_flags);
	if (!desc) {
		dev_err(gi3c->se.dev, "prep_slave_single failed\n");
		ret = -EIO;
		goto err_unmap;
	}

	desc->callback_result = i3c_gpi_cb_result;
	desc->callback_param = gi3c;
	cookie = dmaengine_submit(desc);
	if (dma_submit_error(cookie)) {
		dev_err(gi3c->se.dev, "dmaengine_submit failed (%d)\n", cookie);
		ret = -EINVAL;
		goto err_unmap;
	}

	*dma_addr_p = addr;
	*buf = dma_buf;

	return 0;

err_unmap:
	if (len)
		dma_unmap_single(gi3c->se.dev->parent, addr, len, map_dirn);

	if (ret || gi3c->err)
		ret = (ret == -EIO) ? I3C_ERROR_M2 : gi3c->err;

	return ret;
}

static int geni_i3c_check_cmd_wait_completion(struct geni_i3c_dev *gi3c, u8 cmd_id)
{
	unsigned long time_left;
	int ret;

	time_left = wait_for_completion_timeout(&gi3c->done, XFER_TIMEOUT);
	if (!time_left)
		gi3c->err = -ETIMEDOUT;

	if (gi3c->err) {
		ret = gi3c->err;
		geni_i3c_dump_dbg_regs(gi3c, gi3c->se.base);
		return ret;
	}

	if (cmd_id == I3C_CCC_ENTDAA)
		geni_i3c_perform_daa(gi3c);

	return 0;
}

static int geni_i3c_gpi_send_prep_cmd(struct geni_i3c_dev *gi3c,
				      struct geni_i3c_xfer_ccc_params *ops_xfers,
				      u8 dyn_addr, int num_xfers)
{
	const struct geni_i3c_clk_settings *cfg = gi3c->clk_cfg;
	struct geni_i3c_gpi_multi_desc_xfer *tx_multi_xfer;
	struct gpi_i3c_config peripheral = {};
	struct dma_slave_config config = {};
	dma_addr_t tx_addr = 0, rx_addr = 0;
	void *tx_buf = NULL, *rx_buf = NULL;
	struct i3c_ccc_cmd *cmd;
	unsigned int op = 0;
	int i, ret = 0;
	bool is_write;
	int stall;
	void *buf;
	u32 len;

	if (ops_xfers->is_cmd_xfer != CCC_CMD)
		return -EINVAL;

	tx_multi_xfer = &gi3c->i3c_multi_desc_config;
	memset(tx_multi_xfer, 0, sizeof(*tx_multi_xfer));
	gi3c->is_tx_multi_desc_xfer = false;

	/* Reinitialize peripheral structure to avoid stale values */
	memset(&peripheral, 0, sizeof(peripheral));
	config.peripheral_config = &peripheral;
	config.peripheral_size = sizeof(peripheral);

	/* CONFIG TRE setup */
	peripheral.i2c_t_low_cnt = cfg->i2c_t_low_cnt;
	peripheral.i2c_t_high_cnt = cfg->i2c_t_high_cnt;
	peripheral.i2c_t_cycle_cnt = cfg->i2c_t_cycle_cnt;
	peripheral.i3c_t_high_cnt = cfg->i3c_t_high_cnt;
	peripheral.i3c_t_cycle_cnt = cfg->i3c_t_cycle_cnt;

	peripheral.i2c_speed_scale = 0;
	peripheral.i3c_t_inter_xfer_delay = 0;
	peripheral.pack_enable = I3C_PACK_TX | I3C_PACK_RX;

	peripheral.clk_div = cfg->clk_div;
	peripheral.clk_dfs = gi3c->dfs_idx;
	peripheral.set_config_tre = 1;

	/* GO TRE */
	peripheral.pre_xfer_delay = 0;
	peripheral.post_xfer_delay = 0;
	peripheral.pre_xfer_timestamp = 0;
	peripheral.post_xfer_timestamp = 0;

	peripheral.i2c_ignore_fail_nack = 0;
	peripheral.i2c_rx_finish_ack = 0;
	peripheral.i2c_bypass_addr_phase = 0;

	/* No ack between data bytes on read during DAA */
	peripheral.i3c_cont_mode = 0;
	peripheral.i3c_nack_ibi = IBI_NACK_TBL_CTRL;
	peripheral.set_go_tre = 1;

	gi3c->err = 0;

	for (i = 0; i < num_xfers; i++) {
		cmd = &ops_xfers->ccc_cmds[i];
		stall = (cmd->id == I3C_CCC_ENTDAA) || (i < (cmd->ndests - 1));
		if (cmd->id == I3C_CCC_ENTDAA) {
			peripheral.i2c_t_low_cnt = 44;
			peripheral.i2c_t_high_cnt = 3;
		}

		is_write = !cmd->rnw;
		len = cmd->dests[i].payload.len;
		buf = (u8 *)cmd->dests[i].payload.data;

		if (len && !buf)
			return -EINVAL;

		/* Determine operation type */
		if (cmd->id & I3C_CCC_DIRECT) {
			peripheral.addr_slave = cmd->dests[i].addr;

			if (is_write) {
				if (i == 0)
					op = (len > 0) ? I3C_DIRECT_CCC_WRITE :
							I3C_DIRECT_CCC_ADDR_ONLY;
				else
					op = I3C_PRIVATE_WRITE;
			} else {
				op = (i == 0) ? I3C_DIRECT_CCC_READ : I3C_PRIVATE_READ;
			}
		} else {
			op = (len > 0) ? I3C_BCAST_CCC_WRITE : I3C_BCAST_CCC_ADDR_ONLY;
		}

		/* Common peripheral settings */
		reinit_completion(&gi3c->done);
		peripheral.stop_stretch = stall ? 1 : 0;
		peripheral.ccc_hdr = cmd->id;
		peripheral.use_7e = (i == 0) ? 1 : 0;
		peripheral.op = op;
		peripheral.len = len;

		/* set what all TREs are required */
		peripheral.set_config_tre = 1;
		peripheral.set_go_tre = 1;
		peripheral.set_dma_tre = 0;

		if (is_write) {
			peripheral.chain_bit = (len > 0);
			peripheral.ieot = (len == 0);
			if (len)
				peripheral.set_dma_tre = 1;

			peripheral.is_write = 1;
			peripheral.stop_stretch = 0;
			if (i < num_xfers - 1)
				peripheral.stop_stretch = 1;

			if (cmd->id == I3C_CCC_ENTDAA)
				peripheral.stop_stretch = 1;

			ret = geni_i3c_gpi_exec_cmd(gi3c, ops_xfers, NULL, &config, &tx_addr,
						    &tx_buf, op, gi3c->tx_c, DMA_MEM_TO_DEV);
			if (ret)
				goto err;
			dma_async_issue_pending(gi3c->tx_c);
		} else {
			peripheral.is_write = 0;
			peripheral.set_dma_tre = 0;
			peripheral.chain_bit = 0;
			peripheral.link_rx = 1;
			peripheral.ieot = (len == 0);
			peripheral.stop_stretch = 0;

			if (i < num_xfers - 1)
				peripheral.stop_stretch = 1;
			ret = geni_i3c_gpi_exec_cmd(gi3c, ops_xfers, NULL, &config, &tx_addr,
						    &tx_buf, op, gi3c->tx_c, DMA_MEM_TO_DEV);
			if (ret)
				goto err;

			peripheral.set_config_tre = 0;
			peripheral.set_go_tre = 0;
			peripheral.set_dma_tre = 1;
			ret = geni_i3c_gpi_exec_cmd(gi3c, ops_xfers, NULL, &config, &rx_addr,
						    &rx_buf, op, gi3c->rx_c, DMA_DEV_TO_MEM);
			if (ret)
				goto err;

			dma_async_issue_pending(gi3c->rx_c);
			dma_async_issue_pending(gi3c->tx_c);
		}

		ret = geni_i3c_check_cmd_wait_completion(gi3c, cmd->id);
		if (ret)
			goto err;
	}

	if (gi3c->err) {
		ret = gi3c->err;
		goto err;
	}

	return 0;

err:
	i3c_trace_log(gi3c->se.dev, "Send Command in GPI mode failed: %d\n", ret);
	dmaengine_terminate_sync(gi3c->rx_c);
	dmaengine_terminate_sync(gi3c->tx_c);
	if (ret | gi3c->err)
		ret = (ret == -EBUSY) ? I3C_ERROR_M2 : gi3c->err;

	return ret;
}

static u64 gi3c_find_pid_by_addr(struct i3c_master_controller *m, u8 addr)
{
	struct i3c_dev_desc *dev;
	struct i3c_dev_boardinfo *boardinfo;
	u64 pid = 0;

	/* Search in enumerated devices */
	i3c_bus_for_each_i3cdev(&m->bus, dev) {
		if (dev->info.dyn_addr == addr) {
			pid = dev->info.pid;
			break;
		}
	}

	/* If not found, search in board info */
	if (!pid) {
		list_for_each_entry(boardinfo, &m->boardinfo.i3c, node) {
			if (boardinfo->init_dyn_addr == addr) {
				pid = boardinfo->pid;
				break;
			}
		}
	}

	return pid;
}

static int geni_i3c_levm_ccc_proc(struct i3c_master_controller *m, struct i3c_ccc_cmd *cmd)
{
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	u64 pid;
	u8 *buf, addr;

	if (cmd->id == I3C_CCC_GETPID) {
		addr = cmd->dests[0].addr;
		pid = gi3c_find_pid_by_addr(m, addr);
		if (unlikely(!pid)) {
			i3c_trace_log(gi3c->se.dev,
				      "LE-VM GETPID failed - no PID found for addr 0x%02x\n",
				       addr);
			return -ENODEV;
		}

		buf = (u8 *)cmd->dests[0].payload.data;
		buf[0] = (pid >> 40) & 0xFF;
		buf[1] = (pid >> 32) & 0xFF;
		buf[2] = (pid >> 24) & 0xFF;
		buf[3] = (pid >> 16) & 0xFF;
		buf[4] = (pid >> 8) & 0xFF;
		buf[5] = pid & 0xFF;

		i3c_trace_log(gi3c->se.dev,
			      "LE-VM GETPID emulated for addr 0x%02x, PID: 0x%012llx\n",
			      addr, pid);
	}
	return 0;
}

static int geni_i3c_master_send_ccc_cmd(struct i3c_master_controller *m, struct i3c_ccc_cmd *cmd)
{
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	struct geni_i3c_xfer_ccc_params ops_xfers = {};
	struct geni_i3c_gpi_multi_desc_xfer *tx_multi_xfer;
	int ret;

	if (gi3c->is_le_vm) {
		ret = geni_i3c_levm_ccc_proc(m, cmd);
		return ret;
	}

	if (!(cmd->id & I3C_CCC_DIRECT) && cmd->ndests != 1)
		return -EINVAL;

	if ((gi3c->skip_entdaa_mask & NON_MANAGER_EE_SET) && cmd->id == I3C_CCC_RSTDAA(true)) {
		i3c_trace_log(gi3c->se.dev, "skip RSTDAA command for multi_ee manager");
		return 0;
	}

	tx_multi_xfer = &gi3c->i3c_multi_desc_config;
	memset(tx_multi_xfer, 0, sizeof(*tx_multi_xfer));
	gi3c->is_tx_multi_desc_xfer = false;

	/* a CCC is a bus-level command, cmd->id is logged instead of an address */
	ret = i3c_geni_runtime_get_mutex_lock(gi3c, 0);
	if (ret) {
		i3c_trace_log(gi3c->se.dev, "Failed get_mutex, usage_count:%d\n",
			      atomic_read(&gi3c->se.dev->power.usage_count));
		return ret;
	}

	/* store i3c_ccc_cmd * to process further as ccc_cmd */
	ops_xfers.ccc_cmds = cmd;
	ops_xfers.is_cmd_xfer = CCC_CMD;
	i3c_trace_log(gi3c->se.dev, "send ccc cmd: txn cmd->id:0x%x\n", cmd->id);

	if (gi3c->gpi_mode)
		ret = geni_i3c_gpi_send_prep_cmd(gi3c, &ops_xfers, 0, (int)cmd->ndests);
	else
		ret = geni_i3c_fifo_dma_send_prep_cmd(gi3c, &ops_xfers, 0, (int)cmd->ndests);

	/* Log Except the NACK and SUCCESS */
	if (ret != -EIO && ret != -EBUSY && ret != 0)
		i3c_trace_log(gi3c->se.dev,
			      "send ccc cmd failed: txn ret:%d cmd->id:0x%x\n", ret, cmd->id);

	i3c_geni_runtime_put_mutex_unlock(gi3c);

	return ret;
}

static int
geni_i3c_master_priv_xfers(struct i3c_dev_desc *dev, struct i3c_priv_xfer *xfers, int nxfers)
{
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	struct geni_i3c_xfer_ccc_params ops_xfers = {};
	unsigned long long start_time_xfer = sched_clock();
	int ret;
	unsigned long flags;

	/*
	 * Rendezvous with i3c_gpi_cb_result(): if a completion callback for
	 * the previous transfer is still executing, block here until it
	 * releases gi3c->irq_lock. This guarantees reinit_completion() below
	 * can never run concurrently with, or be reordered ahead of, a
	 * complete(&gi3c->done) that belongs to the transfer that just
	 * ended - closing the window where a late completion from transfer
	 * N is consumed by transfer N+1's wait_for_completion_timeout().
	 */
	spin_lock_irqsave(&gi3c->irq_lock, flags);
	spin_unlock_irqrestore(&gi3c->irq_lock, flags);

	if (gi3c->pm_ctrl_client && !gi3c->is_aon_client_probe_done)
		gi3c->is_aon_client_probe_done = true;

	ret = i3c_geni_runtime_get_mutex_lock(gi3c, dev->info.dyn_addr);
	if (ret) {
		i3c_trace_log(gi3c->se.dev, "Failed get_mutex, usage_count:%d\n",
			      atomic_read(&gi3c->se.dev->power.usage_count));
		return ret;
	}

	ops_xfers.priv_xfers = xfers;
	ops_xfers.is_cmd_xfer = I3C_XFER;

	if (gi3c->gpi_mode)
		ret = geni_i3c_gpi_prep_xfer(gi3c, &ops_xfers, dev->info.dyn_addr, nxfers);
	else
		ret = geni_i3c_fifo_dma_prep_xfer(gi3c, &ops_xfers, dev->info.dyn_addr, nxfers);

	dev_dbg(gi3c->se.dev, "i3c priv: txn ret:%d, nxfers:%d\n", ret, nxfers);
	i3c_trace_log(gi3c->se.dev, "%s: Time Taken for %d xfers = %llu nsecs, ret:%d\n",
		      __func__, nxfers, (sched_clock() - start_time_xfer), ret);

	i3c_geni_runtime_put_mutex_unlock(gi3c);
	return ret;
}

static int geni_i3c_master_i2c_xfers(struct i2c_dev_desc *dev, struct i2c_msg *msgs, int nxfers)
{
	struct i3c_master_controller *m = i2c_dev_get_master(dev);
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	struct geni_i3c_xfer_ccc_params ops_xfers = {};
	int ret;

	if (gi3c->pm_ctrl_client && !gi3c->is_aon_client_probe_done)
		gi3c->is_aon_client_probe_done = true;

	ret = i3c_geni_runtime_get_mutex_lock(gi3c, dev->addr);
	if (ret) {
		i3c_trace_log(gi3c->se.dev, "Failed get_mutex, usage_count:%d\n",
			      atomic_read(&gi3c->se.dev->power.usage_count));
		return ret;
	}

	ops_xfers.i2c_msgs = msgs;
	ops_xfers.is_cmd_xfer = I2C_XFER;

	if (gi3c->gpi_mode)
		ret = geni_i3c_gpi_prep_xfer(gi3c, &ops_xfers, 0,  nxfers);
	else
		ret = geni_i3c_fifo_dma_prep_xfer(gi3c, &ops_xfers, 0, nxfers);

	i3c_geni_runtime_put_mutex_unlock(gi3c);
	i3c_trace_log(gi3c->se.dev, "i2c mixed bus: txn ret:%d\n", ret);

	return ret;
}

static int geni_i3c_master_attach_i2c_dev(struct i2c_dev_desc *dev)
{
	struct geni_i3c_i2c_dev_data *data;

	data = kzalloc(sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	i2c_dev_set_master_data(dev, data);
	return 0;
}

static void geni_i3c_master_detach_i2c_dev(struct i2c_dev_desc *dev)
{
	struct geni_i3c_i2c_dev_data *data = i2c_dev_get_master_data(dev);

	i2c_dev_set_master_data(dev, NULL);
	kfree(data);
}

static int geni_i3c_master_attach_i3c_dev(struct i3c_dev_desc *dev)
{
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct i3c_dev_boardinfo *i3cboardinfo;
	struct geni_i3c_i2c_dev_data *data;

	data = kzalloc(sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->ibi = -1;
	i3c_dev_set_master_data(dev, data);
	if (!dev->boardinfo) {
		list_for_each_entry(i3cboardinfo, &m->boardinfo.i3c, node) {
			if (dev->info.pid == i3cboardinfo->pid)
				dev->boardinfo = i3cboardinfo;
		}
	}

	return 0;
}

static int geni_i3c_master_reattach_i3c_dev(struct i3c_dev_desc *dev, u8 old_dyn_addr)
{
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct i3c_dev_boardinfo *i3cboardinfo;

	if (!dev->boardinfo) {
		list_for_each_entry(i3cboardinfo, &m->boardinfo.i3c, node) {
			if (dev->info.pid == i3cboardinfo->pid)
				dev->boardinfo = i3cboardinfo;
		}
	}

	return 0;
}

static void geni_i3c_master_detach_i3c_dev(struct i3c_dev_desc *dev)
{
	struct geni_i3c_i2c_dev_data *data = i3c_dev_get_master_data(dev);

	i3c_dev_set_master_data(dev, NULL);
	kfree(data);
}

static int geni_i3c_send_setdasa(struct i3c_master_controller *master, u8 static_addr, u8 dyn_addr)
{
	struct i3c_ccc_cmd_dest dest;
	struct i3c_ccc_setda *setda;
	struct i3c_ccc_cmd cmd;
	int ret;

	dest.addr = static_addr;
	dest.payload.len = sizeof(*setda);
	dest.payload.data = kzalloc(dest.payload.len, GFP_KERNEL);
	if (!dest.payload.data)
		return -ENOMEM;

	setda = (struct i3c_ccc_setda *)dest.payload.data;
	setda->addr = dyn_addr << 1;

	cmd.rnw = 0;
	cmd.id = I3C_CCC_SETDASA;
	cmd.dests = &dest;
	cmd.ndests = 1;
	cmd.err = I3C_ERROR_UNKNOWN;

	ret = geni_i3c_master_send_ccc_cmd(master, &cmd);

	kfree(dest.payload.data);

	return ret;
}

static void geni_i3c_bus_set_addr_slot_status(struct i3c_bus *bus, u16 addr,
					      enum i3c_addr_slot_status status)
{
	int bitpos = addr * 2;
	unsigned long *ptr;

	if (addr > I2C_MAX_ADDR)
		return;

	ptr = bus->addrslots + (bitpos / BITS_PER_LONG);
	*ptr &= ~((unsigned long)I3C_ADDR_SLOT_STATUS_MASK <<
			(bitpos % BITS_PER_LONG));
	*ptr |= (unsigned long)status << (bitpos % BITS_PER_LONG);
}

static int geni_i3c_do_setdasa(struct geni_i3c_dev *gi3c)
{
	int ret = 0;
	struct i3c_master_controller *master = &gi3c->ctrlr;
	u8 skip_entdaa_static_addr, skip_entdaa_assigned_addr;

	skip_entdaa_static_addr = gi3c->skip_entdaa_mask & LOW_STATIC_ADDR_MASK;
	skip_entdaa_assigned_addr = (gi3c->skip_entdaa_mask & HIGH_DYN_ADDR_MASK) >> 8;

	ret = geni_i3c_send_setdasa(master, skip_entdaa_static_addr, skip_entdaa_assigned_addr);
	if (ret) {
		dev_err(gi3c->se.dev, "setdasa failed %d\n", ret);
		return ret;
	}

	geni_i3c_bus_set_addr_slot_status(&master->bus, skip_entdaa_assigned_addr,
					  I3C_ADDR_SLOT_FREE);

	ret = i3c_master_add_i3c_dev_locked(master, skip_entdaa_assigned_addr);
	if (ret) {
		dev_err(gi3c->se.dev, "adding i3c dev failed %d\n", ret);
		return ret;
	}

	return 0;
}

static int geni_i3c_master_entdaa_locked(struct geni_i3c_dev *gi3c)
{
	struct i3c_master_controller *m = &gi3c->ctrlr;
	u8 addr = 0;
	int ret;

	ret = i3c_master_entdaa_locked(m);
	if (ret && ret != I3C_ERROR_M2)
		return ret;

	for (addr = 0; addr <= I3C_ADDR_MASK; addr++) {
		if (is_new_addr_slot_set(gi3c->newaddrslots, addr)) {
			clear_new_addr_slot(gi3c->newaddrslots, addr);
			i3c_master_add_i3c_dev_locked(m, addr);
		}
	}

	i3c_master_enec_locked(m, I3C_BROADCAST_ADDR, I3C_CCC_EVENT_MR | I3C_CCC_EVENT_HJ);

	return 0;
}

static int geni_i3c_master_do_daa(struct i3c_master_controller *m)
{
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);

	dev_dbg(gi3c->se.dev, "%s skip_entdaa:0x%x\n", __func__, gi3c->skip_entdaa_mask);
	/*
	 * If MultiEE feature is enabled:
	 * Skip ENTDAA to avoid overwriting secure device dynamic addresses.
	 * Always use SETDASA after probe completion for non-secure targets.
	 * Before probe completion, return without issuing ENTDAA or SETDASA.
	 */
	if (gi3c->skip_entdaa_mask)
		return gi3c->ctrlr.init_done ? geni_i3c_do_setdasa(gi3c) : 0;

	return geni_i3c_master_entdaa_locked(gi3c);
}

static int geni_i3c_master_bus_init(struct i3c_master_controller *m)
{
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	struct i3c_bus *bus = i3c_master_get_bus(m);
	struct i3c_device_info info = { };
	int ret;

	/* Get an address for the master. */
	ret = i3c_master_get_free_addr(m, 0);
	if (ret < 0)
		dev_err(gi3c->se.dev, "error No free addr:%d\n", ret);

	info.dyn_addr = ret;
	info.dcr = I3C_DCR_GENERIC_DEVICE;
	info.bcr = I3C_BCR_I3C_MASTER | I3C_BCR_HDR_CAP;
	info.pid = 0;

	ret = geni_i3c_clk_map_idx(gi3c);
	if (ret) {
		dev_err(gi3c->se.dev,
			"Invalid clk frequency %d Hz src for %ld Hz bus: %d\n",
			gi3c->clk_src_freq, bus->scl_rate.i3c, ret);
		return ret;
	}

	/* bus init is not directed at a device, no address to log */
	ret = i3c_geni_runtime_get_mutex_lock(gi3c, 0);
	if (ret)
		return ret;

	qcom_geni_i3c_conf(gi3c, OPEN_DRAIN_MODE);

	ret = i3c_master_set_info(&gi3c->ctrlr, &info);
	i3c_geni_runtime_put_mutex_unlock(gi3c);
	return ret;
}

static bool geni_i3c_master_supports_ccc_cmd(struct i3c_master_controller *m,
					     const struct i3c_ccc_cmd *cmd)
{
	switch (cmd->id) {
	case I3C_CCC_ENEC(true):
		fallthrough;
	case I3C_CCC_ENEC(false):
		fallthrough;
	case I3C_CCC_DISEC(true):
		fallthrough;
	case I3C_CCC_DISEC(false):
		fallthrough;
	case I3C_CCC_ENTAS(0, true):
		fallthrough;
	case I3C_CCC_ENTAS(0, false):
		fallthrough;
	case I3C_CCC_RSTDAA(true):
		fallthrough;
	case I3C_CCC_RSTDAA(false):
		fallthrough;
	case I3C_CCC_ENTDAA:
		fallthrough;
	case I3C_CCC_SETMWL(true):
		fallthrough;
	case I3C_CCC_SETMWL(false):
		fallthrough;
	case I3C_CCC_SETMRL(true):
		fallthrough;
	case I3C_CCC_SETMRL(false):
		fallthrough;
	case I3C_CCC_DEFSLVS:
		fallthrough;
	case I3C_CCC_SETDASA:
		fallthrough;
	case I3C_CCC_SETNEWDA:
		fallthrough;
	case I3C_CCC_GETMWL:
		fallthrough;
	case I3C_CCC_GETMRL:
		fallthrough;
	case I3C_CCC_GETPID:
		fallthrough;
	case I3C_CCC_GETBCR:
		fallthrough;
	case I3C_CCC_GETDCR:
		fallthrough;
	case I3C_CCC_GETSTATUS:
		fallthrough;
	case I3C_CCC_GETACCMST:
		fallthrough;
	case I3C_CCC_GETMXDS:
		fallthrough;
	case I3C_CCC_GETHDRCAP:
		return true;

	default:
		return false;
	}
}

static void geni_i3c_enable_hotjoin_irq(struct geni_i3c_dev *gi3c, bool enable)
{
	u32 val;

	val = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);
	if (enable)
		val |= HOT_JOIN_IRQ_EN;
	else
		val &= ~HOT_JOIN_IRQ_EN;
	writel_relaxed(val, gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);

	dev_err(gi3c->se.dev, "Hotjoin: %s\n", (enable) ? "Enabled" : "Disabled");
}

static int geni_i3c_master_enable_ibi(struct i3c_dev_desc *dev)
{
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	int ret;

	if (gi3c->is_le_vm)
		return 0;

	if (!gi3c->ibi.hw_support && !gi3c->ibi.is_init)
		return -EPERM;

	ret = i3c_master_enec_locked(m, dev->info.dyn_addr, I3C_CCC_EVENT_SIR);
	if (ret)
		return ret;

	return 0;
}

static int geni_i3c_master_disable_ibi(struct i3c_dev_desc *dev)
{
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	int ret;

	if (gi3c->is_le_vm)
		return 0;

	if (!gi3c->ibi.hw_support && !gi3c->ibi.is_init)
		return -EPERM;

	ret = i3c_master_disec_locked(m, dev->info.dyn_addr, I3C_CCC_EVENT_SIR);
	if (ret)
		return ret;

	return 0;
}

static int geni_i3c_master_request_ibi(struct i3c_dev_desc *dev, const struct i3c_ibi_setup *req)
{
	struct geni_i3c_i2c_dev_data *data = i3c_dev_get_master_data(dev);
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	unsigned int payload_len = req->max_payload_len;
	unsigned long i, flags;

	if (gi3c->is_le_vm)
		return 0;

	if (!gi3c->ibi.hw_support)
		return -EPERM;

	if (!gi3c->ibi.is_init)
		qcom_geni_i3c_ibi_conf(gi3c);

	data->ibi_pool = i3c_generic_ibi_alloc_pool(dev, req);
	if (IS_ERR(data->ibi_pool)) {
		dev_err(gi3c->se.dev, "Error creating a generic IBI pool %ld\n",
			PTR_ERR(data->ibi_pool));
		return PTR_ERR(data->ibi_pool);
	}

	spin_lock_irqsave(&gi3c->ibi.ibi_lock, flags);
	for (i = 0; i < gi3c->ibi.num_slots; i++) {
		if (!gi3c->ibi.slots[i]) {
			data->ibi = i;
			gi3c->ibi.slots[i] = dev;
			break;
		}
	}
	spin_unlock_irqrestore(&gi3c->ibi.ibi_lock, flags);

	if (i < gi3c->ibi.num_slots) {
		u32 cmd, timeout;

		gi3c->ibi.err = 0;
		reinit_completion(&gi3c->ibi.done);

		cmd = ((dev->info.dyn_addr & I3C_SLAVE_MASK)
			<< I3C_SLAVE_ADDR_SHIFT) | I3C_SLAVE_RW;
		cmd |= ((payload_len << NUM_OF_MDB_SHIFT) & IBI_NUM_OF_MDB_MSK);
		writel_relaxed(cmd, gi3c->ibi.ibi_base + IBI_CMD(0));

		/* wait for adding slave IBI */
		timeout = wait_for_completion_timeout(&gi3c->ibi.done, XFER_TIMEOUT);
		if (!timeout) {
			gi3c->ibi.err = -ETIMEDOUT;
			dev_err(gi3c->se.dev, "Timeout adding slave IBI request\n");
		}

		if (!gi3c->ibi.err)
			return 0;

		dev_err(gi3c->se.dev, "Error while adding slave IBI 0x%x\n", gi3c->ibi.err);
	}

	dev_err(gi3c->se.dev, "ibi.num_slots ran out of space %ld: %d\n", i, gi3c->ibi.num_slots);
	i3c_generic_ibi_free_pool(data->ibi_pool);
	data->ibi_pool = NULL;

	return -ENOSPC;
}

static int qcom_deallocate_ibi_table_entry(struct geni_i3c_dev *gi3c)
{
	u32 i, timeout;

	for (i = 0; i < gi3c->ibi.num_slots; i++) {
		u32 entry;

		gi3c->ibi.err = 0;
		reinit_completion(&gi3c->ibi.done);
		entry = readl_relaxed(gi3c->ibi.ibi_base + IBI_CONFIG_ENTRY(0, i));

		/* if valid entry */
		if (entry & IBI_VALID) {
			/* send remove command */
			entry &= ~IBI_CMD_OPCODE;
			writel_relaxed(entry, gi3c->ibi.ibi_base + IBI_CMD(0));

			/* wait for removing slave IBI */
			timeout = wait_for_completion_timeout(&gi3c->ibi.done, XFER_TIMEOUT);
			if (!timeout) {
				dev_err(gi3c->se.dev, "timeout while adding slave IBI\n");
				return -ETIMEDOUT;
			}
		}
	}

	return 0;
}

static void geni_i3c_enable_ibi_ctrl(struct geni_i3c_dev *gi3c, bool enable)
{
	u32 val, timeout;

	if (enable) {
		reinit_completion(&gi3c->ibi.done);

		/* enable ENABLE_CHANGE */
		val = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);
		val |= IBI_C_ENABLE;
		writel_relaxed(val, gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);

		/* Enable I3C IBI controller, if not in enabled state */
		val = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_CONFIG);
		if (!(val & IBI_C_ENABLE)) {
			val |= IBI_C_ENABLE;
			writel_relaxed(val, gi3c->ibi.ibi_base + IBI_GEN_CONFIG);

			timeout = wait_for_completion_timeout(&gi3c->ibi.done, XFER_TIMEOUT);
			if (!timeout) {
				dev_err(gi3c->se.dev, "timeout while ENABLE_CHANGE bit\n");
				return;
			}
			dev_dbg(gi3c->se.dev, "IBI controller enabled\n");
		}
		i3c_trace_log(gi3c->se.dev, "IBI ctrl enabled, val:0x%x\n", val);
	} else {
		/* check if any IBI is enabled, if not then disable IBI ctrl */
		val = readl_relaxed(gi3c->ibi.ibi_base + IBI_GPII_IBI_EN);
		if (val) {
			gi3c->ibi.err = 0;
			reinit_completion(&gi3c->ibi.done);

			val = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_CONFIG);
			val &= ~IBI_C_ENABLE;
			writel_relaxed(val, gi3c->ibi.ibi_base + IBI_GEN_CONFIG);

			/* wait for ENABLE change */
			timeout = wait_for_completion_timeout(&gi3c->ibi.done, XFER_TIMEOUT);
			if (!timeout) {
				dev_err(gi3c->se.dev, "timeout disabling IBI: 0x%x\n",
					gi3c->ibi.err);
				return;
			}
			dev_dbg(gi3c->se.dev, "IBI controller disabled\n");
		}
		i3c_trace_log(gi3c->se.dev, "IBI ctrl disabled, val:0x%x\n", val);
	}
}

static void geni_i3c_enable_ibi_irq(struct geni_i3c_dev *gi3c, bool enable)
{
	u32 val;

	if (enable) {
		/* enable manager interrupts : HPG sec 4.1 */
		val = readl_relaxed(gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);
		val |= (val & 0x1B);
		writel_relaxed(val, gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);

		/* Enable GPII0 interrupts */
		writel_relaxed(GPIIn_IBI_EN(0), gi3c->ibi.ibi_base + IBI_GPII_IBI_EN);
		writel_relaxed(~0u, gi3c->ibi.ibi_base + IBI_IRQ_EN(0));
	} else {
		writel_relaxed(0, gi3c->ibi.ibi_base + IBI_GPII_IBI_EN);
		writel_relaxed(0, gi3c->ibi.ibi_base + IBI_IRQ_EN(0));
		writel_relaxed(0, gi3c->ibi.ibi_base + IBI_GEN_IRQ_EN);
	}
}

static void qcom_geni_i3c_ibi_unconf(struct geni_i3c_dev *gi3c)
{
	int ret = 0;
	u32 val;

	val = readl_relaxed(gi3c->ibi.ibi_base + IBI_ALLOCATED_ENTRIES_GPII(0));
	if (val) {
		ret = qcom_deallocate_ibi_table_entry(gi3c);
		if (ret)
			return;
	}

	geni_i3c_enable_ibi_ctrl(gi3c, false);
	geni_i3c_enable_ibi_irq(gi3c, false);
	gi3c->ibi.is_init = false;
}

static void qcom_geni_i3c_ibi_conf(struct geni_i3c_dev *gi3c)
{
	gi3c->ibi.err = 0;
	reinit_completion(&gi3c->ibi.done);
	/* set the configuration for fast-plus (1MHz) OD speed */
	writel_relaxed(IBI_SCL_OD_FAST_PLUS, gi3c->ibi.ibi_base + IBI_SCL_OD_TYPE);
	/*
	 * IBI_SCL_PP_TIMING_CONFIG fields:
	 * IBI_SCL_PP_TIMING_T_HIGH (bits [2:0]): t_high count = 2
	 * IBI_SCL_PP_TIMING_T_LOW  (bits [7:3]): t_low count  = 2
	 * Value: 0x12 for push-pull timing at target frequency
	 */
	writel_relaxed(IBI_SCL_PP_TIMING_DEFAULT, gi3c->ibi.ibi_base + IBI_SCL_PP_TIMING_CONFIG);

	geni_i3c_enable_ibi_ctrl(gi3c, true);
	geni_i3c_enable_ibi_irq(gi3c, true);
	gi3c->ibi.is_init = true;
}

static void geni_i3c_master_free_ibi(struct i3c_dev_desc *dev)
{
	struct geni_i3c_i2c_dev_data *data = i3c_dev_get_master_data(dev);
	struct i3c_master_controller *m = i3c_dev_get_master(dev);
	struct geni_i3c_dev *gi3c = to_geni_i3c_master(m);
	unsigned long flags;

	if (!gi3c->ibi.hw_support && !gi3c->ibi.is_init)
		return;

	qcom_geni_i3c_ibi_unconf(gi3c);

	spin_lock_irqsave(&gi3c->ibi.ibi_lock, flags);
	gi3c->ibi.slots[data->ibi] = NULL;
	data->ibi = -1;
	spin_unlock_irqrestore(&gi3c->ibi.ibi_lock, flags);

	i3c_generic_ibi_free_pool(data->ibi_pool);
}

static void geni_i3c_master_recycle_ibi_slot(struct i3c_dev_desc *dev, struct i3c_ibi_slot *slot)
{
	struct geni_i3c_i2c_dev_data *data = i3c_dev_get_master_data(dev);

	i3c_generic_ibi_recycle_slot(data->ibi_pool, slot);
}

static const struct i3c_master_controller_ops geni_i3c_master_ops = {
	.bus_init = geni_i3c_master_bus_init,
	.bus_cleanup = NULL,
	.do_daa = geni_i3c_master_do_daa,
	.attach_i3c_dev = geni_i3c_master_attach_i3c_dev,
	.reattach_i3c_dev = geni_i3c_master_reattach_i3c_dev,
	.detach_i3c_dev = geni_i3c_master_detach_i3c_dev,
	.attach_i2c_dev = geni_i3c_master_attach_i2c_dev,
	.detach_i2c_dev = geni_i3c_master_detach_i2c_dev,
	.supports_ccc_cmd = geni_i3c_master_supports_ccc_cmd,
	.send_ccc_cmd = geni_i3c_master_send_ccc_cmd,
	.priv_xfers = geni_i3c_master_priv_xfers,
	.i2c_xfers = geni_i3c_master_i2c_xfers,
	.enable_ibi = geni_i3c_master_enable_ibi,
	.disable_ibi = geni_i3c_master_disable_ibi,
	.request_ibi = geni_i3c_master_request_ibi,
	.free_ibi = geni_i3c_master_free_ibi,
	.recycle_ibi_slot = geni_i3c_master_recycle_ibi_slot,
};

static void release_gpi_dma(struct geni_i3c_dev *gi3c)
{
	if (gi3c->rx_c)
		dma_release_channel(gi3c->rx_c);

	if (gi3c->tx_c)
		dma_release_channel(gi3c->tx_c);
}

static int setup_gpi_dma(struct geni_i3c_dev *gi3c)
{
	int ret;

	geni_se_select_mode(&gi3c->se, GENI_GPI_DMA);

	gi3c->tx_c = dma_request_chan(gi3c->se.dev, "tx");
	if (IS_ERR(gi3c->tx_c)) {
		ret = dev_err_probe(gi3c->se.dev, PTR_ERR(gi3c->tx_c),
				    "Failed to get tx DMA ch\n");
		gi3c->tx_c = NULL;
		goto err_tx;
	}

	gi3c->rx_c = dma_request_chan(gi3c->se.dev, "rx");
	if (IS_ERR(gi3c->rx_c)) {
		ret = dev_err_probe(gi3c->se.dev, PTR_ERR(gi3c->rx_c),
				    "Failed to get rx DMA ch\n");
		gi3c->rx_c = NULL;
		goto err_rx;
	}

	dev_dbg(gi3c->se.dev, "Grabbed GPI dma channels\n");

	return 0;
err_rx:
	dma_release_channel(gi3c->tx_c);
err_tx:
	return ret;
}

static int i3c_ibi_resources_init(struct geni_i3c_dev *gi3c, struct platform_device *pdev)
{
	struct resource *res;
	int ret;

	if (gi3c->is_le_vm)
		return 0;

	if (of_property_read_u32(pdev->dev.of_node, "qcom,ibi-ctrl-id", &gi3c->ibi.ctrl_id)) {
		dev_err(&pdev->dev, "IBI controller instance id is not defined\n");
		return -ENXIO;
	}

	/* Enable TLMM I3C MODE registers */
	msm_qup_write(gi3c->ibi.ctrl_id, TLMM_I3C_MODE);

	/* IBI register address */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!res) {
		dev_err(&pdev->dev, "IBI controller base address is not defined\n");
		return -EINVAL;
	}

	gi3c->ibi.ibi_base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(gi3c->ibi.ibi_base))
		return PTR_ERR(gi3c->ibi.ibi_base);

	gi3c->ibi.hw_support = (readl_relaxed(gi3c->se.base + SE_HW_PARAM_0) & GEN_I3C_IBI_CTRL);
	if (!gi3c->ibi.hw_support) {
		dev_err(&pdev->dev, "IBI controller support not present\n");
		return -ENODEV;
	}

	init_completion(&gi3c->ibi.done);
	spin_lock_init(&gi3c->ibi.ibi_lock);
	gi3c->ibi.num_slots = ((readl_relaxed(gi3c->ibi.ibi_base + IBI_HW_PARAM)
				& I3C_IBI_TABLE_DEPTH_MSK));
	if (gi3c->ibi.num_slots == 0) {
		dev_err(&pdev->dev, "Invalid num_slots:%d\n", gi3c->ibi.num_slots);
		return -EINVAL;
	}

	gi3c->ibi.slots = devm_kcalloc(&pdev->dev, gi3c->ibi.num_slots, sizeof(*gi3c->ibi.slots),
				       GFP_KERNEL);
	if (!gi3c->ibi.slots)
		return -ENOMEM;

	/* Register IBI_C manager interrupt */
	gi3c->ibi.mngr_irq = platform_get_irq(pdev, 1);
	if (gi3c->ibi.mngr_irq < 0) {
		dev_err(&pdev->dev, "IRQ error for ibi_c manager\n");
		return gi3c->ibi.mngr_irq;
	}

	ret = devm_request_irq(&pdev->dev, gi3c->ibi.mngr_irq, geni_i3c_ibi_irq,
			       IRQF_TRIGGER_HIGH, dev_name(&pdev->dev), gi3c);
	if (ret) {
		dev_err(&pdev->dev, "Request_irq:%d: err:%d\n", gi3c->ibi.mngr_irq, ret);
		return ret;
	}

	/* set mngr irq as wake-up irq */
	ret = irq_set_irq_wake(gi3c->ibi.mngr_irq, 1);
	if (ret) {
		dev_err(&pdev->dev, "Failed to set mngr IRQ(%d) wake: err:%d\n",
			gi3c->ibi.mngr_irq, ret);
		return ret;
	}

	/* Register GPII interrupt */
	gi3c->ibi.gpii_irq[0] = platform_get_irq(pdev, 2);
	if (gi3c->ibi.gpii_irq[0] < 0) {
		dev_err(&pdev->dev, "IRQ error for ibi_c gpii\n");
		return gi3c->ibi.gpii_irq[0];
	}

	ret = devm_request_irq(&pdev->dev, gi3c->ibi.gpii_irq[0], geni_i3c_ibi_irq,
			       IRQF_TRIGGER_HIGH, dev_name(&pdev->dev), gi3c);
	if (ret) {
		dev_err(&pdev->dev, "Request_irq failed:%d: err:%d\n", gi3c->ibi.gpii_irq[0], ret);
		return ret;
	}

	/* set gpii irq as wake-up irq */
	ret = irq_set_irq_wake(gi3c->ibi.gpii_irq[0], 1);
	if (ret) {
		dev_err(&pdev->dev, "Failed to set gpii IRQ(%d) wake: err:%d\n",
			gi3c->ibi.gpii_irq[0], ret);
		return ret;
	}

	qcom_geni_i3c_ibi_conf(gi3c);

	return 0;
}

static int i3c_geni_resources_init(struct geni_i3c_dev *gi3c, struct platform_device *pdev)
{
	int ret;

	gi3c->se.base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(gi3c->se.base))
		return PTR_ERR(gi3c->se.base);

	gi3c->xfer = kzalloc(sizeof(*gi3c->xfer), GFP_KERNEL);
	if (!gi3c->xfer)
		return -ENOMEM;

	if (gi3c->is_le_vm)
		return 0;

	gi3c->se.clk = devm_clk_get(&pdev->dev, NULL);
	if (IS_ERR(gi3c->se.clk))
		return dev_err_probe(&pdev->dev, PTR_ERR(gi3c->se.clk),
				     "Unable to get serial engine core clock: %pe\n", gi3c->se.clk);

	ret = geni_icc_get(&gi3c->se, "qup-memory");
	if (ret)
		return ret;

	/* Set the bus quota to a reasonable value for register access */
	gi3c->se.icc_paths[GENI_TO_CORE].avg_bw = I3C_CORE2X_VOTE;
	gi3c->se.icc_paths[CPU_TO_GENI].avg_bw = GENI_DEFAULT_BW;
	gi3c->se.icc_paths[GENI_TO_DDR].avg_bw = DEFAULT_SE_CLK * DEFAULT_BUS_WIDTH;
	ret = geni_common_icc_set_bw(&gi3c->se, NULL);
	if (ret)
		return ret;

	gi3c->i3c_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(gi3c->i3c_pinctrl)) {
		i3c_trace_log(gi3c->se.dev, "Error no pinctrl config specified\n");
		ret = PTR_ERR(gi3c->i3c_pinctrl);
		return ret;
	}

	gi3c->i3c_gpio_sleep = pinctrl_lookup_state(gi3c->i3c_pinctrl, "sleep");
	if (IS_ERR(gi3c->i3c_gpio_sleep)) {
		i3c_trace_log(gi3c->se.dev, "Error no pinctrl sleep config specified\n");
		ret = PTR_ERR(gi3c->i3c_gpio_sleep);
		return ret;
	}

	return 0;
}

static int geni_i3c_probe(struct platform_device *pdev)
{
	u32 proto, tx_depth, fifo_disable;
	struct geni_i3c_dev *gi3c;
	int ret;
	struct i3c_dev_data *i3c_data;

	gi3c = devm_kzalloc(&pdev->dev, sizeof(*gi3c), GFP_KERNEL);
	if (!gi3c)
		return -ENOMEM;

	gi3c->se.dev = &pdev->dev;
	gi3c->se.wrapper = dev_get_drvdata(pdev->dev.parent);

	i3c_data = (struct i3c_dev_data *)device_get_match_data(gi3c->se.dev);
	if (i3c_data)
		gi3c->is_le_vm = i3c_data->is_le_vm;

	pdev->dev.of_node->data = devm_kzalloc(gi3c->se.dev, sizeof(u32), GFP_KERNEL);
	if (!pdev->dev.of_node->data)
		return -ENOMEM;

	init_completion(&gi3c->done);
	init_completion(&gi3c->wait_for_hj_done);
	mutex_init(&gi3c->lock);
	spin_lock_init(&gi3c->irq_lock);
	platform_set_drvdata(pdev, gi3c);

	ret = i3c_geni_resources_init(gi3c, pdev);
	if (ret)
		return dev_err_probe(&pdev->dev, ret, "Error Initializing GENI Resources\n");

	if (!gi3c->is_le_vm) {
		gi3c->irq = platform_get_irq(pdev, 0);
		if (gi3c->irq < 0)
			return dev_err_probe(&pdev->dev, gi3c->irq,
					     "Error getting IRQ number for I3C\n");

		ret = devm_request_irq(&pdev->dev, gi3c->irq, geni_i3c_irq,
				       IRQF_NO_AUTOEN, dev_name(&pdev->dev), gi3c);
		if (ret)
			return dev_err_probe(&pdev->dev, ret, "Error registering core IRQ\n");

		ret = geni_se_resources_on(&gi3c->se);
		if (ret)
			return dev_err_probe(&pdev->dev, ret, "Error turning resources ON\n");

		proto = geni_se_read_proto(&gi3c->se);
		if (proto != GENI_SE_I3C) {
			geni_se_resources_off(&gi3c->se);
			return dev_err_probe(&pdev->dev, -ENXIO, "Invalid proto %d\n", proto);
		}

		if (of_property_read_bool(pdev->dev.of_node, "qcom,pm-ctrl-client")) {
			gi3c->pm_ctrl_client = true;
			dev_info(&pdev->dev, "Client controls the I3C PM\n");
		}

		ret = i3c_ibi_resources_init(gi3c, pdev);
		if (ret) {
			dev_err(gi3c->se.dev, "Error: %d, i3c_ibi_resources_init\n", ret);
			return -ENXIO;
		}

		/* Read skip_entdaa_mask from device tree */
		if (!of_property_read_u32(pdev->dev.of_node, "qcom,use_setdasa",
					  &gi3c->skip_entdaa_mask)) {
			dev_dbg(gi3c->se.dev,
				"SETDASA to assign static addr:0x%lx dyn addr:0x%lx\n",
				gi3c->skip_entdaa_mask & LOW_STATIC_ADDR_MASK,
				(gi3c->skip_entdaa_mask & HIGH_DYN_ADDR_MASK) >> 8);
		}

		fifo_disable = readl_relaxed(gi3c->se.base + GENI_IF_DISABLE_RO);
		if (fifo_disable) {
			/* FIFO is disabled, so we can only use GPI DMA */
			gi3c->gpi_mode = true;
			geni_i3c_disable_free_running_clock(gi3c);
			ret = setup_gpi_dma(gi3c);
			if (ret) {
				dev_err(gi3c->se.dev, "Failed to setup GPI DMA mode:%d ret\n", ret);
				geni_se_resources_off(&gi3c->se);
				goto err_dma;
			}

			dev_dbg(gi3c->se.dev, "Using GPI DMA mode for I3C\n");
		} else {
			gi3c->gpi_mode = false;
			tx_depth = geni_se_get_tx_fifo_depth(&gi3c->se);
			gi3c->tx_wm = tx_depth - 1;
			geni_se_init(&gi3c->se, gi3c->tx_wm, tx_depth);
			geni_se_config_packing(&gi3c->se, BITS_PER_BYTE, PACKING_BYTES_PER_WORD,
					       true, true, true);
		}

		/* Check for shared SE property */
		if (of_property_read_bool(pdev->dev.of_node, "qcom,shared-se")) {
			gi3c->is_shared = true;
			dev_info(&pdev->dev, "SE being used by two EEs.\n");
			/* shared SE is not allowed for non GSI Mode. */
			if (!gi3c->gpi_mode) {
				dev_err(&pdev->dev, "Shared SE not supported in FIFO mode\n");
				ret = -EINVAL;
				goto err_dma;
			}
		} else {
			gi3c->is_shared = false;
		}

		if (gi3c->pm_ctrl_client) {
			/* Do not deconfigure GPIOs and keep it in active state */
			geni_se_clks_off(&gi3c->se);
		} else {
			ret = geni_se_resources_off(&gi3c->se);
			if (ret) {
				dev_err(gi3c->se.dev, "Error turning off resources %d\n", ret);
				goto err_dma;
			}
		}
	} else {
		gi3c->gpi_mode = true;
	}

	if (!gi3c->pm_ctrl_client)
		pm_runtime_set_suspended(gi3c->se.dev);

	if (!gi3c->is_le_vm || !gi3c->pm_ctrl_client) {
		/* For NAON case (driver controlled PM) go for autosuspend. */
		pm_runtime_set_autosuspend_delay(gi3c->se.dev, I3C_AUTO_SUSPEND_DELAY);
		pm_runtime_use_autosuspend(gi3c->se.dev);
	}

	pm_runtime_enable(gi3c->se.dev);

	ret = i3c_master_register(&gi3c->ctrlr, &pdev->dev, &geni_i3c_master_ops, false);
	if (ret) {
		dev_err(gi3c->se.dev, "I3C master registration failed=%d, continue\n", ret);
		/* NOTE : This may fail on 7E NACK, but should return 0 */
		ret = 0;
	}

	if (!gi3c->is_le_vm) {
		gi3c->hj_wl = wakeup_source_register(gi3c->se.dev, dev_name(gi3c->se.dev));
		if (!gi3c->hj_wl) {
			dev_err(gi3c->se.dev, "wakeup source registration failed\n");
			geni_se_resources_off(&gi3c->se);
			return -ENOMEM;
		}

		INIT_WORK(&gi3c->hj_wd, geni_i3c_hotjoin);
		gi3c->hj_wq = alloc_workqueue("%s", WQ_UNBOUND | WQ_HIGHPRI, 1,
					      dev_name(gi3c->se.dev));
		geni_i3c_enable_hotjoin_irq(gi3c, true);
		qcom_geni_i3c_conf(gi3c, PUSH_PULL_MODE);
		gi3c->ctrlr.init_done = true;
	}

	return 0;

err_dma:
	release_gpi_dma(gi3c);
	dev_err(gi3c->se.dev, "I3C Probe failed with an error:%d\n", ret);

	return ret;
}

static void geni_i3c_remove(struct platform_device *pdev)
{
	struct geni_i3c_dev *gi3c = platform_get_drvdata(pdev);

	geni_i3c_enable_hotjoin_irq(gi3c, false);
	destroy_workqueue(gi3c->hj_wq);
	wakeup_source_unregister(gi3c->hj_wl);

	if (gi3c->ibi.is_init)
		qcom_geni_i3c_ibi_unconf(gi3c);
	pm_runtime_force_suspend(gi3c->se.dev);

	i3c_master_unregister(&gi3c->ctrlr);
	pm_runtime_disable(gi3c->se.dev);
	pm_runtime_set_suspended(gi3c->se.dev);
	pm_runtime_dont_use_autosuspend(gi3c->se.dev);
}

static int geni_i3c_gpi_pause_resume(struct geni_i3c_dev *gi3c, bool is_suspend)
{
	int ret = 0;

	if (gi3c->tx_c) {
		if (is_suspend)
			ret = dmaengine_pause(gi3c->tx_c);
		else
			ret = dmaengine_resume(gi3c->tx_c);

		if (ret) {
			dev_dbg(gi3c->se.dev, "failed:%d gpi_pause_resume is_suspend:%d\n",
				ret, is_suspend);
			return -EINVAL;
		}
	}

	return 0;
}

static int geni_i3c_runtime_suspend(struct device *dev)
{
	struct geni_i3c_dev *gi3c = dev_get_drvdata(dev);
	int ret = 0;

	i3c_trace_log(gi3c->se.dev, "runtime suspend start\n");
	if (gi3c->is_le_vm)
		return 0;
	/*
	 * Note: In corner case where I3C AON device may generate hotjoin but immediately
	 * calls put_sync, that time suspend and DAA process may have race condition.
	 * To avoid that scenario, add below change as workaround.
	 */
	if (gi3c->pm_ctrl_client && gi3c->is_hj_in_progress)
		geni_i3c_wait_for_hotjoin(gi3c);

	if (gi3c->gpi_mode) {
		ret = geni_i3c_gpi_pause_resume(gi3c, true);
		if (ret) {
			dev_err(gi3c->se.dev, "failed suspending: ret:%d\n", ret);
			return ret;
		}
	} else {
		disable_irq(gi3c->irq);
	}

	if (gi3c->pm_ctrl_client)
		/* Do not deconfigure GPIOs and keep it in active state */
		geni_se_clks_off(&gi3c->se);
	else
		geni_se_resources_off(&gi3c->se);

	ret = geni_icc_disable(&gi3c->se);
	if (ret)
		dev_err(gi3c->se.dev, "icc_disable failed ret:%d\n", ret);

	/* Client calls put_syc to end the session, we can set PINs to gpio mode */
	if (gi3c->pm_ctrl_client && gi3c->is_aon_client_probe_done) {
		geni_i3c_enable_ibi_ctrl(gi3c, false);
		ret = pinctrl_select_state(gi3c->i3c_pinctrl, gi3c->i3c_gpio_sleep);
		if (ret)
			i3c_trace_log(gi3c->se.dev, "pinctrl sleep state failed\n");
		else
			i3c_trace_log(gi3c->se.dev, "pinctrl set to sleep state\n");
	}
	i3c_trace_log(gi3c->se.dev, "runtime suspend completed :%d\n", ret);

	return ret;
}

static int geni_i3c_wait_for_hotjoin(struct geni_i3c_dev *gi3c)
{
	unsigned long time_remaining;

	if (gi3c->is_le_vm)
		return 0;

	i3c_trace_log(gi3c->se.dev, "wait for hotjoin start\n");
	reinit_completion(&gi3c->wait_for_hj_done);
	time_remaining = wait_for_completion_timeout(&gi3c->wait_for_hj_done,
						     msecs_to_jiffies(HOTJOIN_TIMEOUT_MS));
	if (!time_remaining) {
		dev_err(gi3c->se.dev, "hotjoin didn't received\n");
		return -ETIMEDOUT;
	}

	i3c_trace_log(gi3c->se.dev, "wait for hotjoin end\n");

	return 0;
}

static int geni_i3c_runtime_resume(struct device *dev)
{
	int ret;
	struct geni_i3c_dev *gi3c = dev_get_drvdata(dev);

	i3c_trace_log(gi3c->se.dev, "runtime resume start\n");
	if (gi3c->is_le_vm)
		return 0;

	ret = geni_icc_enable(&gi3c->se);
	if (ret) {
		dev_err(gi3c->se.dev, "icc_enable failed ret:%d\n", ret);
		return ret;
	}

	ret = geni_common_icc_set_bw(&gi3c->se, NULL);
	if (ret)
		return ret;

	ret = geni_se_resources_on(&gi3c->se);
	if (ret)
		goto out;

	if (gi3c->gpi_mode) {
		ret = geni_i3c_gpi_pause_resume(gi3c, false);
		if (ret) {
			geni_se_resources_off(&gi3c->se);
			dev_err(gi3c->se.dev, "failed runtime resume, ret:%d\n", ret);
			goto out;
		}
	} else {
		enable_irq(gi3c->irq);
	}

	if (gi3c->pm_ctrl_client && gi3c->is_aon_client_probe_done)
		geni_i3c_enable_ibi_ctrl(gi3c, true);

	/*
	 * For i3c AON case, dev of node data flag will set by i3c aon client
	 * driver. Whenever slave is powered on, i3c master will receive hotjoin,
	 * i3c master should not allow transfers unless hotjoin is completed,
	 * othere wise race conditions expected b/w hotjoin and transfers.
	 */
	if (*(u32 *)dev->of_node->data)
		geni_i3c_wait_for_hotjoin(gi3c);

	i3c_trace_log(gi3c->se.dev, "runtime resume completed\n");

	return 0;

out:
	geni_icc_disable(&gi3c->se);

	return ret;
}

static int geni_i3c_suspend_late(struct device *dev)
{
	struct geni_i3c_dev *gi3c = dev_get_drvdata(dev);

	i3c_trace_log(gi3c->se.dev, "System suspend start\n");

	/*
	 * With qcom,pm-ctrl-client the client owns the runtime PM vote, so a device that is
	 * not runtime suspended still has the client's vote outstanding and may have a
	 * transfer in flight. Decline the suspend and let the client call put_sync instead.
	 */
	if (gi3c->pm_ctrl_client) {
		if (!pm_runtime_status_suspended(dev)) {
			i3c_trace_log(gi3c->se.dev, "Wait for pm client to call put_sync\n");
			return -EBUSY;
		}

		i3c_trace_log(gi3c->se.dev, "System suspend end - pm_ctrl_client\n");

		return 0;
	}

	if (!pm_runtime_status_suspended(dev)) {
		i3c_trace_log(gi3c->se.dev, "Force Suspend\n");
		geni_i3c_runtime_suspend(dev);
		pm_runtime_disable(dev);
		pm_runtime_put_noidle(dev);
		pm_runtime_set_suspended(dev);
		pm_runtime_enable(dev);
	}

	i3c_trace_log(gi3c->se.dev, "System suspend end\n");

	return 0;
}

static int geni_i3c_resume_early(struct device *dev)
{
	struct geni_i3c_dev *gi3c = dev_get_drvdata(dev);

	i3c_trace_log(gi3c->se.dev, "System resume\n");

	return 0;
}

static const struct dev_pm_ops geni_i3c_pm_ops = {
	SET_RUNTIME_PM_OPS(geni_i3c_runtime_suspend, geni_i3c_runtime_resume, NULL)
	SET_LATE_SYSTEM_SLEEP_PM_OPS(geni_i3c_suspend_late, geni_i3c_resume_early)
};

static const struct i3c_dev_data i3c_data = {
	.is_le_vm = true,
};

static const struct of_device_id geni_i3c_dt_match[] = {
	{ .compatible = "qcom,geni-i3c" },
	{ .compatible = "qcom,geni-i3c-vm", .data = (void *)&i3c_data },
	{ }
};
MODULE_DEVICE_TABLE(of, geni_i3c_dt_match);

static struct platform_driver geni_i3c_master = {
	.probe  = geni_i3c_probe,
	.remove = geni_i3c_remove,
	.driver = {
		.name = "geni_i3c",
		.pm = &geni_i3c_pm_ops,
		.of_match_table = geni_i3c_dt_match,
	},
};

module_platform_driver(geni_i3c_master);

MODULE_AUTHOR("Mukesh Kumar Savaliya <quic_msavaliy@quicinc.com>");
MODULE_DESCRIPTION("Qualcomm I3C Controller Driver for GENI based QUP cores");
MODULE_SOFTDEP("pre:gpi");
MODULE_LICENSE("GPL");
