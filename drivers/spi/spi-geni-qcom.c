// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2017-2018, The Linux foundation. All rights reserved.
// Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.

#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/dma/qcom-gpi-dma.h>
#include <linux/dmaengine.h>
#include <linux/interrupt.h>
#include <linux/msm_gpi.h>
#include <linux/io.h>
#include <linux/log2.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>
#include <linux/pm_runtime.h>
#include <linux/property.h>
#include <linux/qcom-geni-se-common.h>
#include <linux/soc/qcom/geni-se.h>
#include <linux/spi/spi.h>
#include <linux/spinlock.h>

#define CREATE_TRACE_POINTS
#include <trace/events/qup_spi_trace.h>
#include <linux/qcom-geni-se-trace.h>

/* SPI SE specific registers and respective register fields */
#define SE_SPI_CPHA		0x224
#define CPHA			BIT(0)

#define SE_SPI_LOOPBACK		0x22c
#define LOOPBACK_ENABLE		0x1
#define NORMAL_MODE		0x0
#define LOOPBACK_MSK		GENMASK(1, 0)

#define SE_SPI_CPOL		0x230
#define CPOL			BIT(2)

#define SE_SPI_DEMUX_OUTPUT_INV	0x24c
#define CS_DEMUX_OUTPUT_INV_MSK	GENMASK(3, 0)

#define SE_SPI_DEMUX_SEL	0x250
#define CS_DEMUX_OUTPUT_SEL	GENMASK(3, 0)

#define SE_SPI_TRANS_CFG	0x25c
#define CS_TOGGLE		BIT(1)

#define SE_SPI_WORD_LEN		0x268
#define WORD_LEN_MSK		GENMASK(9, 0)
#define MIN_WORD_LEN		4
#define BITS_PER_BYTE_SHIFT	3

#define SE_SPI_TX_TRANS_LEN	0x26c
#define SE_SPI_RX_TRANS_LEN	0x270
#define TRANS_LEN_MSK		GENMASK(23, 0)

#define SE_SPI_PRE_POST_CMD_DLY	0x274

#define SE_SPI_DELAY_COUNTERS	0x278
#define SPI_INTER_WORDS_DELAY_MSK	GENMASK(9, 0)
#define SPI_CS_CLK_DELAY_MSK		GENMASK(19, 10)
#define SPI_CS_CLK_DELAY_SHFT		10

#define SE_SPI_SLAVE_EN				(0x2BC)
#define SPI_SLAVE_EN				BIT(0)

/* M_CMD OP codes for SPI */
#define SPI_TX_ONLY		1
#define SPI_RX_ONLY		2
#define SPI_TX_RX		7
#define SPI_CS_ASSERT		8
#define SPI_CS_DEASSERT		9
#define SPI_SCK_ONLY		10
/* M_CMD params for SPI */
#define SPI_PRE_CMD_DELAY	BIT(0)
#define TIMESTAMP_BEFORE	BIT(1)
#define FRAGMENTATION		BIT(2)
#define TIMESTAMP_AFTER		BIT(3)
#define POST_CMD_DELAY		BIT(4)

#define GSI_LOOPBACK_EN		BIT(0)
#define GSI_CS_TOGGLE		BIT(3)
#define GSI_CPHA		BIT(4)
#define GSI_CPOL		BIT(5)

#define SPI_LOG(log_fn, level, dev, fmt, ...) \
	do { \
		typeof(dev) _dev = (dev); \
		if ((level) <= log_level) \
			geni_trace_log(_dev, "spi", fmt, ##__VA_ARGS__); \
		if ((level) <= LOG_LVL_INFO) \
			log_fn(_dev, fmt, ##__VA_ARGS__); \
	} while (0)

#define SPI_ERR_LOG(level, dev, fmt, ...) SPI_LOG(dev_err, level, dev, fmt, ##__VA_ARGS__)
#define SPI_DBG_LOG(level, dev, fmt, ...) SPI_LOG(dev_dbg, level, dev, fmt, ##__VA_ARGS__)
#define SPI_INFO_LOG(level, dev, fmt, ...) SPI_LOG(dev_info, level, dev, fmt, ##__VA_ARGS__)
#define SPI_WARN_LOG(level, dev, fmt, ...) SPI_LOG(dev_warn, level, dev, fmt, ##__VA_ARGS__)

#define DATA_BYTES_PER_LINE	(32)
#define SPI_DATA_DUMP_SIZE	(16)
#define SPI_XFER_TIMEOUT_OFFSET			(250)
#define SPI_SLAVE_SYNC_XFER_TIMEOUT_OFFSET	(50)

#define SPI_SUPPORTED_MODES	(SPI_CPOL | SPI_CPHA | SPI_LOOP | SPI_CS_HIGH)
#define QSPI_SUPPORTED_MODES	(SPI_CPOL | SPI_CPHA | SPI_CS_HIGH | \
				 SPI_TX_DUAL | SPI_RX_DUAL | SPI_TX_QUAD | SPI_RX_QUAD)

#define QSPI_SINGLE_LANE	0x1
#define QSPI_DUAL_LANE		0x2
#define QSPI_QUAD_LANE		0x4

#define QSPI_SINGLE_SDR         0x0
#define QSPI_SINGLE_DDR         (BIT(10) | BIT(11))
#define QSPI_DUAL_SDR           BIT(10)
#define QSPI_DUAL_DDR           (BIT(9) | BIT(10))
#define QSPI_QUAD_SDR           BIT(9)
#define QSPI_QUAD_DDR           BIT(8)

struct spi_geni_master {
	struct geni_se se;
	struct device *dev;
	u32 tx_fifo_depth;
	u32 fifo_width_bits;
	u32 tx_wm;
	u32 last_mode;
	unsigned long cur_speed_hz;
	unsigned long cur_sclk_hz;
	unsigned int cur_bits_per_word;
	unsigned int tx_rem_bytes;
	unsigned int rx_rem_bytes;
	const struct spi_transfer *cur_xfer;
	struct completion cs_done;
	struct completion cancel_done;
	struct completion abort_done;
	struct completion tx_reset_done;
	struct completion rx_reset_done;
	struct completion xfer_done;
	unsigned int oversampling;
	spinlock_t lock;
	int irq;
	bool cs_flag;
	bool abort_failed;
	struct dma_chan *tx;
	struct dma_chan *rx;
	int cur_xfer_mode;
	int max_data_dump_size;
	spinlock_t data_dump_lock;
	bool is_le_vm;
	bool levm_gpi_ready;
	u32 proto;
	u8 dummy_len;
	bool is_tx_rx;
	struct spi_transfer *tx_rx_xfer;
};

static int log_level = -1; /* Default: disable geni_trace_log unless set */

static int spi_geni_grab_gpi_chan(struct spi_geni_master *mas);

static ssize_t spi_log_level_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", log_level);
}

static ssize_t spi_log_level_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf, size_t count)
{
	int val;
	/* LOG_LVL_ERROR is 0, LOG_LVL_MAX is 5 (for VERBOSE) */
	if (kstrtoint(buf, 10, &val) != 0 || val < LOG_LVL_ERROR || val >= LOG_LVL_MAX)
		return -EINVAL;

	log_level = val;
	return count;
}
static DEVICE_ATTR_RW(spi_log_level);

static void spi_log_fn(struct device *dev, const char *fmt, ...)
{
	struct va_format vaf;
	va_list args;

	va_start(args, fmt);
	vaf.fmt = fmt;
	vaf.va = &args;
	SPI_DBG_LOG(LOG_LVL_DEBUG, dev, "%pV", &vaf);
	va_end(args);
}

static void geni_spi_dump_dbg_regs(struct geni_se *se, void __iomem *base,
				   struct device *dev)
{
	geni_common_dump_dbg_regs(base, dev, spi_log_fn);
}

static void spi_slv_setup(struct spi_geni_master *mas)
{
	struct geni_se *se = &mas->se;

	writel(SPI_SLAVE_EN, se->base + SE_SPI_SLAVE_EN);
	writel(GENI_IO_MUX_0_EN, se->base + GENI_OUTPUT_CTRL);
	writel(START_TRIGGER, se->base + SE_GENI_CFG_SEQ_START);
}

static int get_spi_clk_cfg(unsigned int speed_hz,
			struct spi_geni_master *mas,
			unsigned int *clk_idx,
			unsigned int *clk_div)
{
	unsigned long sclk_freq;
	unsigned int actual_hz;
	struct geni_se *se = &mas->se;
	int ret;

	ret = geni_se_clk_freq_match(&mas->se,
				speed_hz * mas->oversampling,
				clk_idx, &sclk_freq, false);
	if (ret) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Failed(%d) to find src clk for %dHz\n",
			    ret, speed_hz);
		return ret;
	}

	*clk_div = DIV_ROUND_UP(sclk_freq, mas->oversampling * speed_hz);
	actual_hz = sclk_freq / (mas->oversampling * *clk_div);
	/*
	 * The GENI_CLK_SEL is expected to be updated with dfs-index before
	 * clk_set_rate() api is called by the clock driver.
	 */
	writel((*clk_idx & CLK_SEL_MSK), se->base + SE_GENI_CLK_SEL);

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "actual speed %u sclk %lu, idx %d, div %d\n",
		    actual_hz, sclk_freq, *clk_idx, *clk_div);
	ret = dev_pm_opp_set_rate(mas->dev, sclk_freq);
	if (ret)
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "dev_pm_opp_set_rate failed ret=%d\n", ret);
	else
		mas->cur_sclk_hz = sclk_freq;

	return ret;
}

static void handle_se_timeout(struct spi_controller *spi,
			      struct spi_message *msg)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	unsigned long time_left;
	struct geni_se *se = &mas->se;
	const struct spi_transfer *xfer;

	spin_lock_irq(&mas->lock);
	if (mas->cur_xfer_mode == GENI_SE_FIFO)
		writel(0, se->base + SE_GENI_TX_WATERMARK_REG);

	xfer = mas->cur_xfer;
	mas->cur_xfer = NULL;

	if (spi->target) {
		/*
		 * skip CMD Cancel sequnece since spi target
		 * doesn`t support CMD Cancel sequnece
		 */
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Skipping cancel for SPI target\n");
		spin_unlock_irq(&mas->lock);
		goto reset_if_dma;
	}

	reinit_completion(&mas->cancel_done);
	geni_se_cancel_m_cmd(se);
	spin_unlock_irq(&mas->lock);

	time_left = wait_for_completion_timeout(&mas->cancel_done, HZ);
	if (time_left) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Cancel completed time_left:%lu\n", time_left);
		goto reset_if_dma;
	}

	SPI_WARN_LOG(LOG_LVL_WARN, mas->dev, "Cancel timeout, trying abort\n");
	spin_lock_irq(&mas->lock);
	reinit_completion(&mas->abort_done);
	geni_se_abort_m_cmd(se);
	spin_unlock_irq(&mas->lock);

	time_left = wait_for_completion_timeout(&mas->abort_done, HZ);
	if (!time_left) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Failed to cancel/abort m_cmd\n");
		geni_spi_dump_dbg_regs(se, se->base, mas->dev);

		/*
		 * No need for a lock since SPI core has a lock and we never
		 * access this from an interrupt.
		 */
		mas->abort_failed = true;
	} else {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Abort completed successfully\n");
	}

reset_if_dma:
	if (mas->cur_xfer_mode == GENI_SE_DMA) {
		if (xfer) {
			if (xfer->tx_buf) {
				SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Resetting TX DMA\n");
				spin_lock_irq(&mas->lock);
				reinit_completion(&mas->tx_reset_done);
				writel(1, se->base + SE_DMA_TX_FSM_RST);
				spin_unlock_irq(&mas->lock);
				time_left = wait_for_completion_timeout(&mas->tx_reset_done, HZ);
				if (!time_left) {
					SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
						    "DMA TX RESET failed\n");
					geni_spi_dump_dbg_regs(se, se->base, mas->dev);
				}
			}
			if (xfer->rx_buf) {
				SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Resetting RX DMA\n");
				spin_lock_irq(&mas->lock);
				reinit_completion(&mas->rx_reset_done);
				writel(1, se->base + SE_DMA_RX_FSM_RST);
				spin_unlock_irq(&mas->lock);
				time_left = wait_for_completion_timeout(&mas->rx_reset_done, HZ);
				if (!time_left) {
					SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
						    "DMA RX RESET failed\n");
					geni_spi_dump_dbg_regs(se, se->base, mas->dev);
				}
			}
		} else {
			/*
			 * This can happen if a timeout happened and we had to wait
			 * for lock in this function because isr was holding the lock
			 * and handling transfer completion at that time.
			 */
			SPI_WARN_LOG(LOG_LVL_WARN, mas->dev,
				     "Cancel/Abort on completed SPI transfer\n");
		}
	}
}

static void handle_gpi_timeout(struct spi_controller *spi, struct spi_message *msg)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);

	gpi_dump_for_geni(mas->tx);
	dmaengine_terminate_sync(mas->tx);
	dmaengine_terminate_sync(mas->rx);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "DMA channels terminated\n");
}

static void spi_geni_handle_err(struct spi_controller *spi, struct spi_message *msg)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);

	switch (mas->cur_xfer_mode) {
	case GENI_SE_FIFO:
	case GENI_SE_DMA:
		handle_se_timeout(spi, msg);
		break;
	case GENI_GPI_DMA:
		handle_gpi_timeout(spi, msg);
		break;
	default:
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
			    "Abort on Mode:%d not supported", mas->cur_xfer_mode);
	}
}

static bool spi_geni_is_abort_still_pending(struct spi_geni_master *mas)
{
	struct geni_se *se = &mas->se;
	u32 m_irq, m_irq_en;

	if (!mas->abort_failed)
		return false;

	/*
	 * The only known case where a transfer times out and then a cancel
	 * times out then an abort times out is if something is blocking our
	 * interrupt handler from running.  Avoid starting any new transfers
	 * until that sorts itself out.
	 */
	spin_lock_irq(&mas->lock);
	m_irq = readl(se->base + SE_GENI_M_IRQ_STATUS);
	m_irq_en = readl(se->base + SE_GENI_M_IRQ_EN);
	spin_unlock_irq(&mas->lock);

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Abort pending m_irq=0x%x m_irq_en=0x%x\n",
		    m_irq, m_irq_en);

	if (m_irq & m_irq_en) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Interrupts pending after abort: %#010x\n",
			    m_irq & m_irq_en);
		return true;
	}

	/*
	 * If we're here the problem resolved itself so no need to check more
	 * on future transfers.
	 */
	mas->abort_failed = false;

	return false;
}

static void spi_geni_set_cs(struct spi_device *slv, bool set_flag)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(slv->controller);
	struct spi_controller *spi = dev_get_drvdata(mas->dev);
	struct geni_se *se = &mas->se;
	unsigned long time_left;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - set_flag=%d cs_flag=%d mode=0x%x\n",
		    set_flag, mas->cs_flag, slv->mode);

	if (!(slv->mode & SPI_CS_HIGH))
		set_flag = !set_flag;

	if (set_flag == mas->cs_flag) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "CS already in desired state, returning\n");
		return;
	}

	if (!mas->is_le_vm)
		pm_runtime_get_sync(mas->dev);

	if (spi_geni_is_abort_still_pending(mas)) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Can't set chip select - abort pending\n");
		goto exit;
	}

	spin_lock_irq(&mas->lock);
	if (mas->cur_xfer) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Can't set CS when prev xfer running\n");
		spin_unlock_irq(&mas->lock);
		goto exit;
	}

	mas->cs_flag = set_flag;
	/* set xfer_mode to FIFO to complete cs_done in isr */
	mas->cur_xfer_mode = GENI_SE_FIFO;
	geni_se_select_mode(se, mas->cur_xfer_mode);

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "%s CS\n", set_flag ? "Asserting" : "Deasserting");

	reinit_completion(&mas->cs_done);
	if (set_flag)
		geni_se_setup_m_cmd(se, SPI_CS_ASSERT, 0);
	else
		geni_se_setup_m_cmd(se, SPI_CS_DEASSERT, 0);
	spin_unlock_irq(&mas->lock);

	time_left = wait_for_completion_timeout(&mas->cs_done, HZ);
	if (!time_left) {
		SPI_WARN_LOG(LOG_LVL_WARN, mas->dev, "Timeout setting chip select\n");
		geni_spi_dump_dbg_regs(se, se->base, mas->dev);
		handle_se_timeout(spi, NULL);
	}

exit:
	if (!mas->is_le_vm)
		pm_runtime_put(mas->dev);
}

static void spi_setup_word_len(struct spi_geni_master *mas, u16 mode,
					unsigned int bits_per_word)
{
	unsigned int pack_words;
	bool msb_first = (mode & SPI_LSB_FIRST) ? false : true;
	struct geni_se *se = &mas->se;
	u32 word_len;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - mode=0x%x bits_per_word=%u fifo_width=%u\n",
		    mode, bits_per_word, mas->fifo_width_bits);

	/*
	 * If bits_per_word isn't a byte aligned value, set the packing to be
	 * 1 SPI word per FIFO word.
	 */
	if (!(mas->fifo_width_bits % bits_per_word))
		pack_words = mas->fifo_width_bits / bits_per_word;
	else
		pack_words = 1;
	geni_se_config_packing(&mas->se, bits_per_word, pack_words, msb_first,
			       true, true);
	word_len = (bits_per_word - MIN_WORD_LEN) & WORD_LEN_MSK;
	writel(word_len, se->base + SE_SPI_WORD_LEN);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "word_len=0x%x written to register\n", word_len);
}

static int geni_spi_set_clock_and_bw(struct spi_geni_master *mas,
					unsigned long clk_hz)
{
	u32 m_clk_cfg, idx, div;
	struct geni_se *se = &mas->se;
	int ret;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - clk_hz=%lu cur_speed_hz=%lu\n",
		    clk_hz, mas->cur_speed_hz);

	if (clk_hz == mas->cur_speed_hz)
		return 0;

	ret = get_spi_clk_cfg(clk_hz, mas, &idx, &div);
	if (ret) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Err setting clk to %lu: %d\n", clk_hz, ret);
		return ret;
	}

	/*
	 * SPI core clock gets configured with the requested frequency
	 * or the frequency closer to the requested frequency.
	 * For that reason requested frequency is stored in the
	 * cur_speed_hz and referred in the consecutive transfer instead
	 * of calling clk_get_rate() API.
	 */
	mas->cur_speed_hz = clk_hz;
	m_clk_cfg = (div << CLK_DIV_SHFT) | SER_CLK_EN;
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "m_clk_cfg=0x%x\n", m_clk_cfg);

	writel(m_clk_cfg, se->base + GENI_SER_M_CLK_CFG);

	/* Set BW quota for CPU as driver supports FIFO mode only. */
	se->icc_paths[CPU_TO_GENI].avg_bw = Bps_to_icc(mas->cur_speed_hz);
	ret = geni_icc_set_bw(se);
	if (ret) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "geni_icc_set_bw failed: %d\n", ret);
		return ret;
	}

	return 0;
}

static int setup_fifo_params(struct spi_device *spi_slv,
					struct spi_controller *spi)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	struct geni_se *se = &mas->se;
	u32 loopback_cfg = 0, cpol = 0, cpha = 0, demux_output_inv = 0;
	u32 demux_sel;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "mode=0x%x last_mode=0x%x max_speed=%u bpw=%u\n",
		    spi_slv->mode, mas->last_mode, spi_slv->max_speed_hz, spi_slv->bits_per_word);

	if (mas->last_mode != spi_slv->mode) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Mode changed, reconfiguring FIFO params\n");

		if (spi_slv->mode & SPI_LOOP)
			loopback_cfg = LOOPBACK_ENABLE;

		if (spi_slv->mode & SPI_CPOL)
			cpol = CPOL;

		if (spi_slv->mode & SPI_CPHA)
			cpha = CPHA;

		if (spi_slv->mode & SPI_CS_HIGH)
			demux_output_inv = BIT(spi_get_chipselect(spi_slv, 0));

		demux_sel = spi_get_chipselect(spi_slv, 0);
		mas->cur_bits_per_word = spi_slv->bits_per_word;

		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev,
			    "loopback=0x%x cpol=0x%x cpha=0x%x demux_sel=%u demux_inv=0x%x\n",
			    loopback_cfg, cpol, cpha, demux_sel, demux_output_inv);

		spi_setup_word_len(mas, spi_slv->mode, spi_slv->bits_per_word);
		writel(loopback_cfg, se->base + SE_SPI_LOOPBACK);
		writel(demux_sel, se->base + SE_SPI_DEMUX_SEL);
		writel(cpha, se->base + SE_SPI_CPHA);
		writel(cpol, se->base + SE_SPI_CPOL);
		writel(demux_output_inv, se->base + SE_SPI_DEMUX_OUTPUT_INV);

		mas->last_mode = spi_slv->mode;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "FIFO params configured\n");
	}

	return geni_spi_set_clock_and_bw(mas, spi_slv->max_speed_hz);
}

static void
spi_gsi_callback_result(void *cb, const struct dmaengine_result *result)
{
	struct spi_controller *spi = cb;
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);

	SPI_DBG_LOG(LOG_LVL_DEBUG, &spi->dev, "Entry - result=%d residue=%u\n",
		    result->result, result->residue);

	if (!spi->cur_msg) {
		SPI_ERR_LOG(LOG_LVL_ERROR, &spi->dev, "null msg, residue: %d\n", result->residue);
		return;
	}

	spi->cur_msg->status = -EIO;
	if (result->result != DMA_TRANS_NOERROR) {
		struct dmaengine_result local_result = *result;
		u32 status;

		/*
		 * The residue field encodes both the completion status and the
		 * number of bytes not transferred:
		 *   bits[31:24] = GPI_RESULT_STATUS: completion status
		 *   bits[23:0]  = GPI_RESULT_RESIDUE: bytes not transferred
		 *
		 * Reconstruct the M_GP_IRQ register format by shifting the
		 * extracted status left by GPI_GP_IRQ_BIT for consistent
		 * interpretation across drivers.
		 */
		status = FIELD_GET(GPI_RESULT_STATUS, local_result.residue) << GPI_GP_IRQ_BIT;
		local_result.residue = FIELD_GET(GPI_RESULT_RESIDUE, local_result.residue);
		SPI_ERR_LOG(LOG_LVL_ERROR, &spi->dev,
				    "DMA txn failed: %d status:0x%x residue:%d\n",
				    result->result, status, local_result.residue);
		return;
	}

	if (!result->residue) {
		spi->cur_msg->status = 0;
		SPI_DBG_LOG(LOG_LVL_DEBUG, &spi->dev, "DMA txn completed\n");
		complete(&mas->xfer_done);
	} else {
		SPI_ERR_LOG(LOG_LVL_ERROR, &spi->dev,
			    "DMA xfer has pending: %d\n", result->residue);
	}

}

static void __spi_dump_trace(struct spi_geni_master *mas, char *prefix, char *str,
			     int total, int offset, int size)
{
	char buf[DATA_BYTES_PER_LINE * 5];
	char data[DATA_BYTES_PER_LINE * 5];
	int len = min(size, DATA_BYTES_PER_LINE);

	hex_dump_to_buffer(str, len, DATA_BYTES_PER_LINE, 1, buf, sizeof(buf), false);
	scnprintf(data, sizeof(data), "%s[%d-%d of %d]: %s", prefix, offset + 1,
		  offset + len, total, buf);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "%s %s\n", __func__, data);
}

static void spi_dump_trace(struct spi_geni_master *mas, char *prefix, char *str, int size)
{
	int offset = 0, total_bytes = size;

	if (!str) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "%s : Err str is NULL\n", __func__);
		return;
	}

	spin_lock(&mas->data_dump_lock);

	if (mas->max_data_dump_size > 0 && size > mas->max_data_dump_size)
		size = mas->max_data_dump_size;

	while (size > SPI_DATA_DUMP_SIZE) {
		__spi_dump_trace(mas, prefix, (char *)str + offset, total_bytes,
				 offset, SPI_DATA_DUMP_SIZE);
		offset += SPI_DATA_DUMP_SIZE;
		size -= SPI_DATA_DUMP_SIZE;
	}
	__spi_dump_trace(mas, prefix, (char *)str + offset, total_bytes, offset, size);

	spin_unlock(&mas->data_dump_lock);
}

static ssize_t spi_max_dump_size_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct platform_device *pdev = container_of(dev, struct
						platform_device, dev);
	struct spi_controller *spi = platform_get_drvdata(pdev);
	struct spi_geni_master *mas;

	mas = spi_controller_get_devdata(spi);

	return scnprintf(buf, sizeof(int), "%d\n", mas->max_data_dump_size);
}

static ssize_t spi_max_dump_size_store(struct device *dev, struct device_attribute *attr,
				       const char *buf, size_t size)
{
	struct platform_device *pdev = container_of(dev, struct
						platform_device, dev);
	struct spi_controller *spi = platform_get_drvdata(pdev);
	struct spi_geni_master *mas;

	mas = spi_controller_get_devdata(spi);

	spin_lock(&mas->data_dump_lock);

	if (kstrtoint(buf, 0, &mas->max_data_dump_size)) {
		dev_err(dev, "%s Invalid input\n", __func__);
		spin_unlock(&mas->data_dump_lock);
		return -EINVAL;
	}

	if (mas->max_data_dump_size <= 0)
		mas->max_data_dump_size = SPI_DATA_DUMP_SIZE;

	spin_unlock(&mas->data_dump_lock);

	return size;
}

static DEVICE_ATTR_RW(spi_max_dump_size);

/**
 * qspi_mode_to_string() - Convert QSPI mode to string
 * @mode: QSPI mode value
 *
 * Return: String representation of QSPI mode
 */
static const char *qspi_mode_to_string(u32 mode)
{
	switch (mode) {
	case QSPI_SINGLE_SDR:
		return "SINGLE_SDR";

	case QSPI_SINGLE_DDR:
		return "SINGLE_DDR";

	case QSPI_DUAL_SDR:
		return "DUAL_SDR";

	case QSPI_DUAL_DDR:
		return "DUAL_DDR";

	case QSPI_QUAD_SDR:
		return "QUAD_SDR";

	case QSPI_QUAD_DDR:
		return "QUAD_DDR";

	default:
		return "UNKNOWN";
	}
}

/**
 * qspi_xfer_prepare() - Prepare QSPI transfer
 * @xfer: Pointer to spi_transfer
 * @spi: Pointer to spi_controller
 * @peripheral: Pointer to gpi_spi_config
 *
 * Return: 0 on success, or a negative error code upon failure.
 */
static int qspi_xfer_prepare(struct spi_transfer *xfer, struct spi_controller *spi,
			     struct gpi_spi_config *peripheral)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	unsigned int buswidth = QSPI_SINGLE_LANE; /* Default to single lane */

	if (xfer->tx_buf && xfer->rx_buf) {
		/* Tx->Rx operation: rx_nbits for data phase */
		buswidth = xfer->rx_nbits;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "QSPI Tx->Rx: tx_nbits=%u rx_nbits=%u\n",
			    xfer->tx_nbits, xfer->rx_nbits);
	} else if (xfer->tx_buf) {
		/* TX-only operation */
		buswidth = xfer->tx_nbits;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "QSPI Tx-only: tx_nbits=%u\n", xfer->tx_nbits);
	} else {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Invalid QSPI operation\n");
		return -EINVAL;
	}

	switch (buswidth) {
	case QSPI_SINGLE_LANE:
		peripheral->qspi_mode = QSPI_SINGLE_SDR;
		break;

	case QSPI_DUAL_LANE:
		peripheral->qspi_mode = QSPI_DUAL_SDR;
		break;

	case QSPI_QUAD_LANE:
		peripheral->qspi_mode = QSPI_QUAD_SDR;
		break;

	default:
		SPI_INFO_LOG(LOG_LVL_INFO, mas->dev,
			     "Unexpected bus width: %u, defaulting to single lane\n", buswidth);
		peripheral->qspi_mode = QSPI_SINGLE_SDR;
		break;
	}

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "QSPI mode: %s, buswidth=%u\n",
		    qspi_mode_to_string(peripheral->qspi_mode), buswidth);

	return 0;
}

/**
 * geni_spi_calc_rx_len() - Calculate RX length in words for SPI transfer
 * @mas: Pointer to spi_geni_master structure
 * @len: Transfer length in bytes
 *
 * Return: RX length in words based on current bits per word configuration
 */
static u32 geni_spi_calc_rx_len(struct spi_geni_master *mas, u32 len)
{
	int bytes_per_word;

	if (mas->cur_bits_per_word && !(mas->cur_bits_per_word % MIN_WORD_LEN))
		return ((len << BITS_PER_BYTE_SHIFT) / mas->cur_bits_per_word);

	bytes_per_word = (mas->cur_bits_per_word / BITS_PER_BYTE) + 1;

	return (len / bytes_per_word);
}

static int setup_gsi_xfer(struct spi_transfer *xfer, struct spi_geni_master *mas,
			  struct spi_device *spi_slv, struct spi_controller *spi,
			  struct spi_transfer *tx_rx_xfer)
{
	unsigned long flags = DMA_PREP_INTERRUPT | DMA_CTRL_ACK;
	struct dma_slave_config config = {};
	struct gpi_spi_config peripheral = {};
	struct dma_async_tx_descriptor *tx_desc, *rx_desc = NULL;
	int ret;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - len=%u bpw=%u speed=%u\n",
		    xfer->len, xfer->bits_per_word, xfer->speed_hz);

	config.peripheral_config = &peripheral;
	config.peripheral_size = sizeof(peripheral);
	peripheral.set_config = true;
	peripheral.is_le_vm = mas->is_le_vm;

	if (xfer->bits_per_word != mas->cur_bits_per_word ||
	    xfer->speed_hz != mas->cur_speed_hz) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Updating bpw %u->%u speed %lu->%u\n",
			    mas->cur_bits_per_word, xfer->bits_per_word,
			    mas->cur_speed_hz, xfer->speed_hz);
		mas->cur_bits_per_word = xfer->bits_per_word;
		mas->cur_speed_hz = xfer->speed_hz;
	}

	if (mas->is_tx_rx && tx_rx_xfer && mas->proto == GENI_SE_QSPI) {
		peripheral.cmd = SPI_TX_RX;
		peripheral.rx_len = geni_spi_calc_rx_len(mas, tx_rx_xfer->len);
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Tx->Rx transfer, rx_len=%u\n",
			    peripheral.rx_len);
	} else if (xfer->tx_buf && xfer->rx_buf) {
		peripheral.cmd = SPI_DUPLEX;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Full duplex transfer\n");
	} else if (xfer->tx_buf) {
		peripheral.cmd = SPI_TX;
		peripheral.rx_len = 0;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "TX-only transfer\n");
	} else if (xfer->rx_buf) {
		peripheral.cmd = SPI_RX;
		peripheral.rx_len = geni_spi_calc_rx_len(mas, xfer->len);
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "RX-only transfer, rx_len=%u\n",
			    peripheral.rx_len);
	} else {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Invalid transfer: no tx_buf or rx_buf\n");
		return -EINVAL;
	}

	peripheral.loopback_en = !!(spi_slv->mode & SPI_LOOP);
	peripheral.clock_pol_high = !!(spi_slv->mode & SPI_CPOL);
	peripheral.data_pol_high = !!(spi_slv->mode & SPI_CPHA);
	peripheral.cs = spi_get_chipselect(spi_slv, 0);
	peripheral.pack_en = true;
	peripheral.word_len = xfer->bits_per_word - MIN_WORD_LEN;
	peripheral.dummy_cycles = mas->dummy_len;

	if (mas->proto == GENI_SE_QSPI) {
		ret = qspi_xfer_prepare(xfer, spi, &peripheral);
		if (ret)
			return ret;
	}

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev,
		    "cmd=%u cs=%u loopback=%d cpol=%d cpha=%d dummy_len=%u\n",
		    peripheral.cmd, peripheral.cs, peripheral.loopback_en,
		    peripheral.clock_pol_high, peripheral.data_pol_high,
		    peripheral.dummy_cycles);

	if (mas->is_le_vm) {
		/* For LE VM, use existing clock configuration */
		struct geni_se *se = &mas->se;

		peripheral.clk_src = readl(se->base + SE_GENI_CLK_SEL);
		peripheral.clk_div = (readl(se->base + GENI_SER_M_CLK_CFG) & CLK_DIV_MSK)
								>> CLK_DIV_SHFT;
	} else {
		ret = get_spi_clk_cfg(mas->cur_speed_hz, mas,
				      &peripheral.clk_src, &peripheral.clk_div);
		if (ret) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Err in get_spi_clk_cfg() :%d\n", ret);
			return ret;
		}
	}

	if (!xfer->cs_change) {
		if (!list_is_last(&xfer->transfer_list, &spi->cur_msg->transfers)) {
			peripheral.fragmentation = FRAGMENTATION;
			SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Setting fragmentation\n");
		}
	}

	if (peripheral.cmd & SPI_RX) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Configuring RX DMA\n");
		dmaengine_slave_config(mas->rx, &config);

		/* For Tx->Rx transfers, use the rx_xfer buffer, otherwise use current xfer */
		if (peripheral.cmd == SPI_TX_RX && tx_rx_xfer) {
			rx_desc = dmaengine_prep_slave_sg(mas->rx, tx_rx_xfer->rx_sg.sgl,
							  tx_rx_xfer->rx_sg.nents, DMA_DEV_TO_MEM,
							  flags);
		} else {
			rx_desc = dmaengine_prep_slave_sg(mas->rx, xfer->rx_sg.sgl,
							  xfer->rx_sg.nents, DMA_DEV_TO_MEM, flags);
		}

		if (!rx_desc) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Err setting up rx desc\n");
			return -EIO;
		}
	}

	if (mas->is_le_vm) {
		/* Set to help GPI driver take lock/unlock TREs */
		peripheral.first_xfer = list_is_first(&xfer->transfer_list,
						     &spi->cur_msg->transfers);
		peripheral.last_xfer = list_is_last(&xfer->transfer_list,
						   &spi->cur_msg->transfers);
	}
	/*
	 * Prepare the TX always, even for RX or tx_buf being null, we would
	 * need TX to be prepared per GSI spec
	 */
	dmaengine_slave_config(mas->tx, &config);
	tx_desc = dmaengine_prep_slave_sg(mas->tx, xfer->tx_sg.sgl, xfer->tx_sg.nents,
					  DMA_MEM_TO_DEV, flags);
	if (!tx_desc) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Err setting up tx desc\n");
		return -EIO;
	}

	tx_desc->callback_result = spi_gsi_callback_result;
	tx_desc->callback_param = spi;

	if (peripheral.cmd & SPI_RX) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Submitting RX descriptor\n");
		dmaengine_submit(rx_desc);
	}

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Submitting TX descriptor\n");
	dmaengine_submit(tx_desc);

	if (peripheral.cmd & SPI_RX)
		dma_async_issue_pending(mas->rx);

	dma_async_issue_pending(mas->tx);

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Exit - DMA transfer initiated\n");

	return 0;
}

static u32 get_xfer_len_in_words(struct spi_transfer *xfer,
				struct spi_geni_master *mas)
{
	u32 len;

	if (!(mas->cur_bits_per_word % MIN_WORD_LEN))
		len = xfer->len * BITS_PER_BYTE / mas->cur_bits_per_word;
	else
		len = xfer->len / (mas->cur_bits_per_word / BITS_PER_BYTE + 1);
	len &= TRANS_LEN_MSK;

	return len;
}

static bool geni_can_dma(struct spi_controller *ctlr,
			 struct spi_device *slv, struct spi_transfer *xfer)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(slv->controller);
	u32 len, fifo_size;
	bool can_dma;

	if (mas->cur_xfer_mode == GENI_GPI_DMA) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "GPI DMA mode - returning true\n");
		return true;
	}

	/* Set SE DMA mode for SPI target. */
	if (ctlr->target) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "SPI Set SE DMA mode for SPI target\n");
		return true;
	}

	len = get_xfer_len_in_words(xfer, mas);
	fifo_size = mas->tx_fifo_depth * mas->fifo_width_bits / mas->cur_bits_per_word;

	can_dma = (len > fifo_size);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "len=%u size=%u depth=%u width=%u bpw=%u can_dma=%d\n",
		    len, fifo_size, mas->tx_fifo_depth, mas->fifo_width_bits,
		    mas->cur_bits_per_word, can_dma);

	return can_dma;
}

static int spi_geni_levm_gpi_init(struct spi_geni_master *mas)
{
	struct geni_se *se = &mas->se;
	int ret;

	/* Setup GPI channels */
	ret = spi_geni_grab_gpi_chan(mas);
	if (ret)
		return ret;

	/* Select GPI DMA mode */
	geni_se_select_mode(se, GENI_GPI_DMA);
	mas->levm_gpi_ready = true;
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "LE-VM: Hardware initialization completed\n");

	return 0;
}

static int spi_geni_prepare_message(struct spi_controller *spi,
				    struct spi_message *spi_msg)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	int ret;

	switch (mas->cur_xfer_mode) {
	case GENI_SE_FIFO:
	case GENI_SE_DMA:
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Preparing SE FIFO/DMA mode\n");
		if (spi_geni_is_abort_still_pending(mas)) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Abort still pending\n");
			return -EBUSY;
		}
		ret = setup_fifo_params(spi_msg->spi, spi);
		if (ret)
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Couldn't select mode %d\n", ret);
		return ret;

	case GENI_GPI_DMA:
		/* LE-VM: Initialize hardware on first transfer when resources are available */
		if (mas->is_le_vm && !mas->levm_gpi_ready) {
			ret = spi_geni_levm_gpi_init(mas);
			if (ret) {
				SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
					    "Hardware init failed: %d\n", ret);
				return ret;
			}
			SPI_INFO_LOG(LOG_LVL_DEBUG, mas->dev,
				     "Hardware init completed successfully\n");
		}
		return 0;
	}

	SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Mode not supported %d\n", mas->cur_xfer_mode);
	return -EINVAL;
}

static void spi_geni_release_dma_chan(void *data)
{
	struct spi_geni_master *mas = data;

	if (mas->rx) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Releasing RX DMA channel\n");
		dma_release_channel(mas->rx);
		mas->rx = NULL;
	}

	if (mas->tx) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Releasing TX DMA channel\n");
		dma_release_channel(mas->tx);
		mas->tx = NULL;
	}

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Exit - DMA channels released\n");
}

static int spi_geni_grab_gpi_chan(struct spi_geni_master *mas)
{
	int ret;

	mas->tx = dma_request_chan(mas->dev, "tx");
	if (IS_ERR(mas->tx)) {
		ret = dev_err_probe(mas->dev, PTR_ERR(mas->tx),
				    "Failed to get tx DMA ch\n");
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Failed to get TX DMA channel: %d\n", ret);
		goto err_tx;
	}
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "TX DMA channel acquired\n");

	mas->rx = dma_request_chan(mas->dev, "rx");
	if (IS_ERR(mas->rx)) {
		ret = dev_err_probe(mas->dev, PTR_ERR(mas->rx),
				    "Failed to get rx DMA ch\n");
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Failed to get RX DMA channel: %d\n", ret);
		goto err_rx;
	}
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "RX DMA channel acquired\n");

	ret = devm_add_action_or_reset(mas->dev, spi_geni_release_dma_chan, mas);
	if (ret) {
		SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Unable to add action: %d\n", ret);
		return ret;
	}

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Exit - GPI DMA channels acquired successfully\n");
	return 0;

err_rx:
	mas->rx = NULL;
	dma_release_channel(mas->tx);
err_tx:
	mas->tx = NULL;
	return ret;
}

static int spi_geni_init(struct spi_geni_master *mas)
{
	struct spi_controller *spi = dev_get_drvdata(mas->dev);
	struct geni_se *se = &mas->se;
	unsigned int major = 0, minor = 0, ver, dt_proto_type;
	const void *match_data;
	u32 spi_tx_cfg, fifo_disable;
	int ret = -ENXIO;

	if (!mas->is_le_vm)
		pm_runtime_get_sync(mas->dev);

	mas->proto = geni_se_read_proto(se);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Protocol read: %u\n", mas->proto);

	if (spi->target) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev,
			    "Configuring for SPI target mode\n");

		if (mas->proto != GENI_SE_SPI_SLAVE) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
				    "Invalid proto %u for SPI target\n", mas->proto);
			goto out_pm;
		}

		spi_slv_setup(mas);
	} else {
		match_data = device_get_match_data(mas->dev);
		if (!match_data) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
				    "No compatible DT match found\n");
			goto out_pm;
		}

		dt_proto_type = (unsigned int)(uintptr_t)match_data;

		if (mas->proto != dt_proto_type) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
				    "Protocol mismatch: DT expects %u, HW reports %u\n",
				    dt_proto_type, mas->proto);
			goto out_pm;
		}
	}

	if (!mas->is_le_vm) {
		mas->tx_fifo_depth = geni_se_get_tx_fifo_depth(se);
		/* Width of Tx and Rx FIFO is same */
		mas->fifo_width_bits = geni_se_get_tx_fifo_width(se);

		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "FIFO depth=%u width_bits=%u\n",
			    mas->tx_fifo_depth, mas->fifo_width_bits);

		/*
		 * Hardware programming guide suggests to configure
		 * RX FIFO RFR level to fifo_depth-2.
		 */
		geni_se_init(se, mas->tx_fifo_depth - 3, mas->tx_fifo_depth - 2);
		/* Transmit an entire FIFO worth of data per IRQ */
		mas->tx_wm = 1;
		/*
		 * Bypass hw_version read for LE. QUP common registers should
		 * not be accessed from SVM as that memory is assigned to PVM.
		 * So, bypass the reading of hw version registers and rely on PVM
		 * for the specific HW initialization done based on different hw versions.
		 */
		ver = geni_se_get_qup_hw_version(se);
		major = GENI_SE_VERSION_MAJOR(ver);
		minor = GENI_SE_VERSION_MINOR(ver);

		if (major == 1 && minor == 0)
			mas->oversampling = 2;
		else
			mas->oversampling = 1;
	}

	fifo_disable = readl(se->base + GENI_IF_DISABLE_RO) & FIFO_IF_DISABLE;
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "QUP version %u.%u oversampling %u fifo_disable:%u\n",
		    major, minor, mas->oversampling, fifo_disable);

	switch (fifo_disable) {
	case 1:
		ret = spi_geni_grab_gpi_chan(mas);
		if (!ret) { /* success case */
			mas->cur_xfer_mode = GENI_GPI_DMA;
			geni_se_select_mode(se, GENI_GPI_DMA);
			SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Using GPI DMA mode for SPI\n");
			break;
		} else if (ret == -EPROBE_DEFER) {
			SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "GPI DMA probe deferred\n");
			goto out_pm;
		}
		/*
		 * in case of failure to get gpi dma channel, we can still do the
		 * FIFO mode, so fallthrough
		 */
		SPI_WARN_LOG(LOG_LVL_WARN, mas->dev,
			     "FIFO mode disabled, but couldn't get DMA, fall back to FIFO mode\n");
		fallthrough;

	case 0:
		if (mas->proto == GENI_SE_QSPI) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
				    "QSPI is not supported in FIFO-mode transfers\n");
			return -EPROTONOSUPPORT;
		}

		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Using FIFO mode for SPI\n");
		mas->cur_xfer_mode = GENI_SE_FIFO;
		geni_se_select_mode(se, GENI_SE_FIFO);
		ret = 0;
		break;
	}

	/* We always control CS manually */
	if (!spi->target) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Configuring manual CS control\n");
		spi_tx_cfg = readl(se->base + SE_SPI_TRANS_CFG);
		spi_tx_cfg &= ~CS_TOGGLE;
		writel(spi_tx_cfg, se->base + SE_SPI_TRANS_CFG);
	}

out_pm:
	if (!mas->is_le_vm)
		pm_runtime_put(mas->dev);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Exit ret=%d xfer_mode=%d\n", ret, mas->cur_xfer_mode);
	return ret;
}

static unsigned int geni_byte_per_fifo_word(struct spi_geni_master *mas)
{
	unsigned int bytes_per_word;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - fifo_width_bits=%u cur_bits_per_word=%u\n",
		    mas->fifo_width_bits, mas->cur_bits_per_word);

	/*
	 * Calculate how many bytes we'll put in each FIFO word.  If the
	 * transfer words don't pack cleanly into a FIFO word we'll just put
	 * one transfer word in each FIFO word.  If they do pack we'll pack 'em.
	 */
	if (mas->fifo_width_bits % mas->cur_bits_per_word)
		bytes_per_word = roundup_pow_of_two(DIV_ROUND_UP(
						    mas->cur_bits_per_word, BITS_PER_BYTE));
	else
		bytes_per_word = mas->fifo_width_bits / BITS_PER_BYTE;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "SPI FIFO - bytes_per_word=%u\n", bytes_per_word);
	return bytes_per_word;
}

static bool geni_spi_handle_tx(struct spi_geni_master *mas)
{
	struct geni_se *se = &mas->se;
	unsigned int max_bytes;
	const u8 *tx_buf;
	unsigned int bytes_per_fifo_word = geni_byte_per_fifo_word(mas);
	unsigned int i = 0;
	bool more_data;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Handle TX remaining bytes=%u\n", mas->tx_rem_bytes);

	/* Stop the watermark IRQ if nothing to send */
	if (!mas->cur_xfer) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "No current transfer, stop watermark IRQ\n");
		writel(0, se->base + SE_GENI_TX_WATERMARK_REG);
		return false;
	}

	max_bytes = (mas->tx_fifo_depth - mas->tx_wm) * bytes_per_fifo_word;
	if (mas->tx_rem_bytes < max_bytes)
		max_bytes = mas->tx_rem_bytes;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "bytes=%u depth=%u tx_wm=%u bytes_per_fifo_word=%u\n",
		    max_bytes, mas->tx_fifo_depth, mas->tx_wm, bytes_per_fifo_word);

	tx_buf = mas->cur_xfer->tx_buf + mas->cur_xfer->len - mas->tx_rem_bytes;
	while (i < max_bytes) {
		unsigned int j;
		unsigned int bytes_to_write;
		u32 fifo_word = 0;
		u8 *fifo_byte = (u8 *)&fifo_word;

		bytes_to_write = min(bytes_per_fifo_word, max_bytes - i);
		for (j = 0; j < bytes_to_write; j++)
			fifo_byte[j] = tx_buf[i++];
		iowrite32_rep(se->base + SE_GENI_TX_FIFOn, &fifo_word, 1);
	}

	mas->tx_rem_bytes -= max_bytes;

	if (!mas->tx_rem_bytes) {
		writel(0, se->base + SE_GENI_TX_WATERMARK_REG);
		more_data = false;
	} else {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "TX data pending tx_rem_bytes=%u\n",
			    mas->tx_rem_bytes);
		more_data = true;
	}

	return more_data;
}

static void geni_spi_handle_rx(struct spi_geni_master *mas)
{
	struct geni_se *se = &mas->se;
	u32 rx_fifo_status;
	unsigned int rx_bytes;
	unsigned int rx_last_byte_valid;
	u8 *rx_buf;
	unsigned int bytes_per_fifo_word = geni_byte_per_fifo_word(mas);
	unsigned int i = 0;

	rx_fifo_status = readl(se->base + SE_GENI_RX_FIFO_STATUS);
	rx_bytes = (rx_fifo_status & RX_FIFO_WC_MSK) * bytes_per_fifo_word;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev,
		    "rx fifo_status=0x%x initial_rx_bytes=%u fifo_word=%u, rx_rem_bytes=%u\n",
		    rx_fifo_status, rx_bytes, bytes_per_fifo_word, mas->rx_rem_bytes);

	if (rx_fifo_status & RX_LAST) {
		rx_last_byte_valid = rx_fifo_status & RX_LAST_BYTE_VALID_MSK;
		rx_last_byte_valid >>= RX_LAST_BYTE_VALID_SHFT;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "RX_LAST detected, rx_last_byte_valid=%u\n",
			    rx_last_byte_valid);
		if (rx_last_byte_valid && rx_last_byte_valid < 4)
			rx_bytes -= bytes_per_fifo_word - rx_last_byte_valid;
	}

	/* Clear out the FIFO and bail if nowhere to put it */
	if (!mas->cur_xfer) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "No current transfer, clearing FIFO\n");
		for (i = 0; i < DIV_ROUND_UP(rx_bytes, bytes_per_fifo_word); i++)
			readl(se->base + SE_GENI_RX_FIFOn);
		return;
	}

	if (mas->rx_rem_bytes < rx_bytes) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Limit rx_bytes %u based on rx_rem_bytes %u\n",
			    rx_bytes, mas->rx_rem_bytes);
		rx_bytes = mas->rx_rem_bytes;
	}

	rx_buf = mas->cur_xfer->rx_buf + mas->cur_xfer->len - mas->rx_rem_bytes;
	while (i < rx_bytes) {
		u32 fifo_word = 0;
		u8 *fifo_byte = (u8 *)&fifo_word;
		unsigned int bytes_to_read;
		unsigned int j;

		bytes_to_read = min(bytes_per_fifo_word, rx_bytes - i);
		ioread32_rep(se->base + SE_GENI_RX_FIFOn, &fifo_word, 1);
		for (j = 0; j < bytes_to_read; j++)
			rx_buf[i++] = fifo_byte[j];
	}

	mas->rx_rem_bytes -= rx_bytes;
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Read %u bytes, rx_rem_bytes now=%u\n",
		    rx_bytes, mas->rx_rem_bytes);
}

static int setup_se_xfer(struct spi_transfer *xfer,
				struct spi_geni_master *mas,
				u16 mode, struct spi_controller *spi)
{
	u32 m_cmd = 0;
	u32 m_cmd_params = 0;
	u32 len;
	struct geni_se *se = &mas->se;
	int ret;

	/*
	 * Ensure that our interrupt handler isn't still running from some
	 * prior command before we start messing with the hardware behind
	 * its back.  We don't need to _keep_ the lock here since we're only
	 * worried about racing with out interrupt handler.  The SPI core
	 * already handles making sure that we're not trying to do two
	 * transfers at once or setting a chip select and doing a transfer
	 * concurrently.
	 *
	 * NOTE: we actually _can't_ hold the lock here because possibly we
	 * might call clk_set_rate() which needs to be able to sleep.
	 */
	spin_lock_irq(&mas->lock);
	spin_unlock_irq(&mas->lock);

	if (xfer->bits_per_word != mas->cur_bits_per_word) {
		spi_setup_word_len(mas, mode, xfer->bits_per_word);
		mas->cur_bits_per_word = xfer->bits_per_word;
	}

	/* Speed and bits per word can be overridden per transfer */
	ret = geni_spi_set_clock_and_bw(mas, xfer->speed_hz);
	if (ret)
		return ret;

	mas->tx_rem_bytes = 0;
	mas->rx_rem_bytes = 0;

	len = get_xfer_len_in_words(xfer, mas);

	mas->cur_xfer = xfer;
	if (xfer->tx_buf) {
		m_cmd |= SPI_TX_ONLY;
		mas->tx_rem_bytes = xfer->len;
		writel(len, se->base + SE_SPI_TX_TRANS_LEN);
	}

	if (xfer->rx_buf) {
		m_cmd |= SPI_RX_ONLY;
		writel(len, se->base + SE_SPI_RX_TRANS_LEN);
		mas->rx_rem_bytes = xfer->len;
	}

	/*
	 * Select DMA mode if sgt are present; and with only 1 entry
	 * This is not a serious limitation because the xfer buffers are
	 * expected to fit into in 1 entry almost always, and if any
	 * doesn't for any reason we fall back to FIFO mode anyway
	 */
	if (!xfer->tx_sg.nents && !xfer->rx_sg.nents) {
		mas->cur_xfer_mode = GENI_SE_FIFO;
	} else if (xfer->tx_sg.nents > 1 || xfer->rx_sg.nents > 1) {
		dev_warn_once(mas->dev, "Doing FIFO, cannot handle tx_nents-%d, rx_nents-%d\n",
			      xfer->tx_sg.nents, xfer->rx_sg.nents);
		mas->cur_xfer_mode = GENI_SE_FIFO;
	} else if ((xfer->tx_buf && !xfer->tx_sg_mapped) ||
		   (xfer->rx_buf && !xfer->rx_sg_mapped)) {
		/*
		 * sg nents is non-zero but neither mapping flag is set: sgl is
		 * stale (NULL after sg_free_table following a dma_map_sg failure).
		 * Avoid dereferencing of sgl in DMA mode by fall back to FIFO.
		 */
		dev_warn_once(mas->dev,
			      "Stale sg nents (tx=%u rx=%u) without DMA mapping, using FIFO\n",
			      xfer->tx_sg.nents, xfer->rx_sg.nents);
		mas->cur_xfer_mode = GENI_SE_FIFO;
	} else {
		mas->cur_xfer_mode = GENI_SE_DMA;
	}
	geni_se_select_mode(se, mas->cur_xfer_mode);

	/*
	 * Lock around right before we start the transfer since our
	 * interrupt could come in at any time now.
	 */
	spin_lock_irq(&mas->lock);

	/*
	 * Set FRAGMENTATION to keep CS asserted between transfers
	 * and skip for last xfer or cs_change.
	 */
	if (!xfer->cs_change && spi->cur_msg &&
	    !list_is_last(&xfer->transfer_list, &spi->cur_msg->transfers))
		m_cmd_params = FRAGMENTATION;

	geni_se_setup_m_cmd(se, m_cmd, m_cmd_params);

	if (mas->cur_xfer_mode == GENI_SE_DMA) {
		if (m_cmd & SPI_RX_ONLY)
			geni_se_rx_init_dma(se, sg_dma_address(xfer->rx_sg.sgl),
					    sg_dma_len(xfer->rx_sg.sgl));
		if (m_cmd & SPI_TX_ONLY)
			geni_se_tx_init_dma(se, sg_dma_address(xfer->tx_sg.sgl),
					    sg_dma_len(xfer->tx_sg.sgl));
	} else if (m_cmd & SPI_TX_ONLY) {
		if (geni_spi_handle_tx(mas))
			writel(mas->tx_wm, se->base + SE_GENI_TX_WATERMARK_REG);
	}

	spin_unlock_irq(&mas->lock);
	return ret;
}

static int spi_geni_transfer_one(struct spi_controller *spi,
				 struct spi_device *slv,
				 struct spi_transfer *xfer)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	int ret;

	if (spi_geni_is_abort_still_pending(mas))
		return -EBUSY;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "SPI Transfer for len:%d bytes mode:%s\n",
		    xfer->len, mas->cur_xfer_mode == GENI_GPI_DMA ? "GPI" : "SE");

	/* Terminate and return success for 0 byte length transfer */
	if (!xfer->len)
		return 0;

	if (xfer->tx_buf)
		spi_dump_trace(mas, "SPI Tx", (char *)xfer->tx_buf, xfer->len);

	if (mas->cur_xfer_mode == GENI_SE_FIFO || mas->cur_xfer_mode == GENI_SE_DMA) {
		ret = setup_se_xfer(xfer, mas, slv->mode, spi);
	} else {
		ret = setup_gsi_xfer(xfer, mas, slv, spi, mas->tx_rx_xfer);
	}

	if (xfer->rx_buf)
		spi_dump_trace(mas, "SPI Rx", (char *)xfer->rx_buf, xfer->len);

	return ret;
}

static int spi_geni_transfer_one_message(struct spi_controller *spi, struct spi_message *msg)
{
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	struct spi_transfer *xfer, *next_xfer, *tx_rx_xfer = NULL;
	unsigned long time_left, xfer_timeout;
	int ret = 0;

	list_for_each_entry(xfer, &msg->transfers, transfer_list) {
		mas->is_tx_rx = false;
		mas->dummy_len = 0;
		tx_rx_xfer = NULL;

		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev,
			    "Transfer: len=%u speed=%u bpw=%u cs_change=%d\n",
			    xfer->len, xfer->speed_hz, xfer->bits_per_word, xfer->cs_change);

		/* Detect QSPI Tx->Rx pattern */
		if (mas->proto == GENI_SE_QSPI && mas->cur_xfer_mode == GENI_GPI_DMA) {
			if (!list_is_last(&xfer->transfer_list, &msg->transfers)) {
				next_xfer = list_next_entry(xfer, transfer_list);

				/*
				 * Pattern 1: Tx -> Dummy -> Rx
				 * Combine command/address + dummy cycles + read data
				 */
				if (next_xfer->dummy_data) {
					mas->dummy_len = next_xfer->len;
					/* The transfer after dummy should be Rx transfer */
					if (!list_is_last(&next_xfer->transfer_list,
							  &msg->transfers)) {
						tx_rx_xfer = list_next_entry(next_xfer,
									     transfer_list);
						mas->is_tx_rx = true;
						mas->tx_rx_xfer = tx_rx_xfer;
						/* Mark transfers as processed to skip them */
						next_xfer->len = 0;
						tx_rx_xfer->len = 0;
					}
				}
				/*
				 * Pattern 2: Tx -> Rx (direct)
				 * Combine command/address directly with read data
				 */
				else if (xfer->tx_buf && !xfer->rx_buf &&
					 next_xfer->rx_buf && !next_xfer->tx_buf) {
					tx_rx_xfer = next_xfer;
					mas->is_tx_rx = true;
					mas->tx_rx_xfer = tx_rx_xfer;
					next_xfer->len = 0; /* Mark as processed */
				}
			}
		}

		/* Skip transfers that were already processed as part of combined operation */
		if (xfer->len == 0)
			continue;

		reinit_completion(&mas->xfer_done);
		ret = spi_geni_transfer_one(spi, msg->spi, xfer);
		if (ret < 0) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Transfer failed: %d\n", ret);
			goto out_err;
		}

		if (!xfer->len) {
			msg->actual_length += xfer->len;
			spi_delay_exec(&xfer->delay, xfer);
			continue;
		}

		xfer_timeout = div_u64(1000ULL * xfer->len * BITS_PER_BYTE, xfer->speed_hz);
		if (spi->target)
			xfer_timeout += SPI_SLAVE_SYNC_XFER_TIMEOUT_OFFSET;
		else
			xfer_timeout += SPI_XFER_TIMEOUT_OFFSET;
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "SPI len:%d, speed:%dhz timeout:%lumsecs\n",
			    xfer->len, xfer->speed_hz, xfer_timeout);

		time_left = wait_for_completion_timeout(&mas->xfer_done,
							msecs_to_jiffies(xfer_timeout));
		if (!time_left) {
			SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev, "Transfer timed out\n");
			ret = -ETIMEDOUT;
			spi_geni_handle_err(spi, msg);
			goto out_err;
		}

		msg->actual_length += xfer->len;

		/* Apply cs_change_delay if cs_change=1 and not last transfer */
		if (xfer->cs_change && !list_is_last(&xfer->transfer_list, &msg->transfers))
			spi_delay_exec(&xfer->cs_change_delay, xfer);

		spi_delay_exec(&xfer->delay, xfer);
	}

out_err:
	msg->status = ret;
	spi_finalize_current_message(spi);

	return ret;
}

static irqreturn_t geni_spi_isr(int irq, void *data)
{
	struct spi_controller *spi = data;
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	struct geni_se *se = &mas->se;
	u32 m_irq;

	m_irq = readl(se->base + SE_GENI_M_IRQ_STATUS);
	if (!m_irq)
		return IRQ_NONE;

	if (m_irq & (M_CMD_OVERRUN_EN | M_ILLEGAL_CMD_EN | M_CMD_FAILURE_EN |
		     M_RX_FIFO_RD_ERR_EN | M_RX_FIFO_WR_ERR_EN |
		     M_TX_FIFO_RD_ERR_EN | M_TX_FIFO_WR_ERR_EN))
		SPI_WARN_LOG(LOG_LVL_WARN, mas->dev, "Unexpected IRQ err status %#010x\n", m_irq);

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "M_IRQ status 0x%x\n", m_irq);

	spin_lock(&mas->lock);

	if (mas->cur_xfer_mode == GENI_SE_FIFO) {
		if ((m_irq & M_RX_FIFO_WATERMARK_EN) || (m_irq & M_RX_FIFO_LAST_EN))
			geni_spi_handle_rx(mas);

		if (m_irq & M_TX_FIFO_WATERMARK_EN)
			geni_spi_handle_tx(mas);

		if (m_irq & M_CMD_DONE_EN) {
			if (mas->cur_xfer) {
				/*
				 * If this happens, then a CMD_DONE came before all the
				 * Tx buffer bytes were sent out. This is unusual, log
				 * this condition and disable the WM interrupt to
				 * prevent the system from stalling due an interrupt
				 * storm.
				 *
				 * If this happens when all Rx bytes haven't been
				 * received, log the condition. The only known time
				 * this can happen is if bits_per_word != 8 and some
				 * registers that expect xfer lengths in num spi_words
				 * weren't written correctly.
				 */
				if (mas->tx_rem_bytes) {
					writel(0, se->base + SE_GENI_TX_WATERMARK_REG);
					SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
						    "Premature done. tx_rem=%d bpw=%d\n",
						    mas->tx_rem_bytes, mas->cur_bits_per_word);
				}
				if (mas->rx_rem_bytes)
					SPI_ERR_LOG(LOG_LVL_ERROR, mas->dev,
						    "Premature done. rx_rem=%d bpw=%d\n",
						    mas->rx_rem_bytes, mas->cur_bits_per_word);

				complete(&mas->xfer_done);
				mas->cur_xfer = NULL;
			} else {
				complete(&mas->cs_done);
			}
		}
	} else if (mas->cur_xfer_mode == GENI_SE_DMA) {
		const struct spi_transfer *xfer = mas->cur_xfer;
		u32 dma_tx_status = readl_relaxed(se->base + SE_DMA_TX_IRQ_STAT);
		u32 dma_rx_status = readl_relaxed(se->base + SE_DMA_RX_IRQ_STAT);

		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "DMA TX status 0x%x, RX status 0x%x\n",
			    dma_tx_status, dma_rx_status);
		if (dma_tx_status)
			writel(dma_tx_status, se->base + SE_DMA_TX_IRQ_CLR);
		if (dma_rx_status)
			writel(dma_rx_status, se->base + SE_DMA_RX_IRQ_CLR);
		if (dma_tx_status & TX_DMA_DONE)
			mas->tx_rem_bytes = 0;
		if (dma_rx_status & RX_DMA_DONE)
			mas->rx_rem_bytes = 0;
		if (dma_tx_status & TX_RESET_DONE)
			complete(&mas->tx_reset_done);
		if (dma_rx_status & RX_RESET_DONE)
			complete(&mas->rx_reset_done);
		if (!mas->tx_rem_bytes && !mas->rx_rem_bytes && xfer) {
			complete(&mas->xfer_done);
			mas->cur_xfer = NULL;
		}
	}

	if (m_irq & M_CMD_CANCEL_EN)
		complete(&mas->cancel_done);
	if (m_irq & M_CMD_ABORT_EN)
		complete(&mas->abort_done);

	/*
	 * It's safe or a good idea to Ack all of our interrupts at the end
	 * of the function. Specifically:
	 * - M_CMD_DONE_EN / M_RX_FIFO_LAST_EN: Edge triggered interrupts and
	 *   clearing Acks. Clearing at the end relies on nobody else having
	 *   started a new transfer yet or else we could be clearing _their_
	 *   done bit, but everyone grabs the spinlock before starting a new
	 *   transfer.
	 * - M_RX_FIFO_WATERMARK_EN / M_TX_FIFO_WATERMARK_EN: These appear
	 *   to be "latched level" interrupts so it's important to clear them
	 *   _after_ you've handled the condition and always safe to do so
	 *   since they'll re-assert if they're still happening.
	 */
	writel(m_irq, se->base + SE_GENI_M_IRQ_CLEAR);

	spin_unlock(&mas->lock);

	return IRQ_HANDLED;
}

static int spi_geni_probe(struct platform_device *pdev)
{
	int ret, irq = 0;
	struct spi_controller *spi;
	struct spi_geni_master *mas;
	void __iomem *base;
	struct clk *clk;
	struct device *dev = &pdev->dev;

	spi = devm_spi_alloc_host(dev, sizeof(*mas));
	if (!spi)
		return -ENOMEM;

	platform_set_drvdata(pdev, spi);
	mas = spi_controller_get_devdata(spi);

	/* Check for LE VM property early to skip IRQ setup in TVM */
	mas->is_le_vm = device_property_read_bool(&pdev->dev, "qcom,le-vm");
	dev_info(dev, "LE-VM mode: %s\n", mas->is_le_vm ? "enabled" : "disabled");

	if (!mas->is_le_vm) {
		irq = platform_get_irq(pdev, 0);
		if (irq < 0)
			return irq;
		mas->irq = irq;
	} else {
		dev_info(dev, "Skipping IRQ setup for LE-VM mode\n");
	}

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(63));
	if (ret)
		return dev_err_probe(dev, ret, "could not set DMA mask\n");

	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);

	if (!mas->is_le_vm) {
		clk = devm_clk_get(dev, "se");
		if (IS_ERR(clk))
			return PTR_ERR(clk);
	} else {
		dev_info(dev, "Skipping SE clock setup for LE-VM mode\n");
		clk = NULL;
	}

	mas->dev = dev;
	mas->se.dev = dev;
	mas->se.wrapper = dev_get_drvdata(dev->parent);
	mas->se.base = base;
	mas->se.clk = clk;

	if (!mas->is_le_vm) {
		ret = devm_pm_opp_set_clkname(&pdev->dev, "se");
		if (ret)
			return ret;

		/* OPP table is optional */
		ret = devm_pm_opp_of_add_table(&pdev->dev);
		if (ret && ret != -ENODEV) {
			SPI_ERR_LOG(LOG_LVL_ERROR, &pdev->dev,
				    "invalid OPP table in device tree\n");
			return ret;
		}
	}

	spi->bus_num = -1;
	spi->dev.of_node = dev->of_node;
	spi->bits_per_word_mask = SPI_BPW_RANGE_MASK(4, 32);
	spi->num_chipselect = 4;
	spi->max_speed_hz = 50000000;
	spi->max_dma_len = 0xffff0; /* 24 bits for tx/rx dma length */
	spi->prepare_message = spi_geni_prepare_message;
	spi->transfer_one_message = spi_geni_transfer_one_message;
	spi->can_dma = geni_can_dma;
	spi->dma_map_dev = dev->parent;
	/*
	 * The kernel default max_seg_size is SZ_64K, causing the SPI framework
	 * to split buffers larger than 64K into multiple sg entries. GPI DMA
	 * completion events report only the triggering TRE's byte count, so
	 * multi-entry transfers produce non-zero residue and fail. Override
	 * max_seg_size to UINT_MAX so any buffer up to max_dma_len maps to a
	 * single sg entry and produces a clean zero-residue completion.
	 */
	dma_set_max_seg_size(dev->parent, UINT_MAX);
	if (!mas->is_le_vm)
		spi->auto_runtime_pm = true;
	spi->handle_err = spi_geni_handle_err;
	spi->use_gpio_descriptors = true;

	init_completion(&mas->cs_done);
	init_completion(&mas->cancel_done);
	init_completion(&mas->abort_done);
	init_completion(&mas->tx_reset_done);
	init_completion(&mas->rx_reset_done);
	init_completion(&mas->xfer_done);
	spin_lock_init(&mas->lock);
	spin_lock_init(&mas->data_dump_lock);

	if (!mas->is_le_vm) {
		ret = geni_icc_get(&mas->se, "qup-memory");
		if (ret)
			return ret;

		pm_runtime_use_autosuspend(&pdev->dev);
		pm_runtime_set_autosuspend_delay(&pdev->dev, 250);
	}

	ret = devm_pm_runtime_enable(dev);
	if (ret)
		return ret;

	if (device_property_read_bool(&pdev->dev, "spi-slave"))
		spi->target = true;

	/* Set the bus quota to a reasonable value for register access */
	mas->se.icc_paths[GENI_TO_CORE].avg_bw = SPI_CORE2X_VOTE;
	mas->se.icc_paths[CPU_TO_GENI].avg_bw = APPS_PROC_TO_QUP_VOTE;
	mas->se.icc_paths[GENI_TO_DDR].avg_bw = (DEFAULT_SE_CLK * DEFAULT_BUS_WIDTH);

	ret = geni_icc_set_bw(&mas->se);
	if (ret)
		return ret;

	/* Initialize hardware resources for non-LEVM configurations */
	if (!mas->is_le_vm) {
		ret = spi_geni_init(mas);
		if (ret)
			return ret;
	} else {
		/* For LEVM, force GPI mode and skip hardware initialization */
		mas->cur_xfer_mode = GENI_GPI_DMA;
		SPI_DBG_LOG(LOG_LVL_DEBUG, dev,
			    "LEVM mode: skipping hardware initialization, forcing GPI DMA\n");
	}

	if (mas->proto == GENI_SE_QSPI)
		spi->mode_bits = QSPI_SUPPORTED_MODES;
	else
		spi->mode_bits = SPI_SUPPORTED_MODES;

	if (device_create_file(mas->dev, &dev_attr_spi_max_dump_size))
		dev_err(&pdev->dev, "Unable to create device file for max_dump_size\n");

	mas->max_data_dump_size = SPI_DATA_DUMP_SIZE;

	/*
	 * check the mode supported and set_cs for fifo mode only
	 * for dma (gsi) mode, the gsi will set cs based on params passed in
	 * TRE
	 */
	if (!spi->target && mas->cur_xfer_mode == GENI_SE_FIFO)
		spi->set_cs = spi_geni_set_cs;

	/*
	 * TX is required per GSI spec, see setup_gsi_xfer().
	 */
	if (mas->cur_xfer_mode == GENI_GPI_DMA)
		spi->flags = SPI_CONTROLLER_MUST_TX;

	if (!mas->is_le_vm) {
		ret = devm_request_irq(dev, mas->irq, geni_spi_isr, 0, dev_name(dev), spi);
		if (ret)
			return ret;
	}

	ret = device_create_file(dev, &dev_attr_spi_log_level);
	if (ret)
		SPI_ERR_LOG(LOG_LVL_ERROR, dev,
			    "Failed to create spi_log_level sysfs entry ret:%d\n", ret);

	SPI_INFO_LOG(LOG_LVL_INFO, dev, "SPI GENI driver probe\n");

	return devm_spi_register_controller(dev, spi);
}

static int __maybe_unused spi_geni_runtime_suspend(struct device *dev)
{
	struct spi_controller *spi = dev_get_drvdata(dev);
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	int ret;

	if (mas->is_le_vm)
		return 0;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - runtime suspend\n");
	/* Drop the performance state vote */
	dev_pm_opp_set_rate(dev, 0);

	ret = geni_se_resources_off(&mas->se);
	if (ret)
		return ret;

	ret = geni_icc_disable(&mas->se);
	if (ret)
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Failed to disable ICC: %d\n", ret);
	else
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Runtime suspend completed\n");

	return ret;
}

static int __maybe_unused spi_geni_runtime_resume(struct device *dev)
{
	struct spi_controller *spi = dev_get_drvdata(dev);
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	int ret;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - runtime resume\n");
	if (mas->is_le_vm)
		return 0;

	ret = geni_icc_enable(&mas->se);
	if (ret)
		return ret;

	ret = geni_se_resources_on(&mas->se);
	if (ret)
		return ret;

	ret = dev_pm_opp_set_rate(mas->dev, mas->cur_sclk_hz);
	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Runtime resume completed :%d\n", ret);

	return ret;
}

static int __maybe_unused spi_geni_suspend_late(struct device *dev)
{
	struct spi_controller *spi = dev_get_drvdata(dev);
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	int ret;

	if (mas->is_le_vm)
		return 0;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - geni suspend\n");
	ret = spi_controller_suspend(spi);
	if (ret) {
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Controller suspend :%d\n", ret);
		return ret;
	}

	ret = pm_runtime_force_suspend(dev);
	if (ret)
		spi_controller_resume(spi);

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "geni suspend completed\n");

	return ret;
}

static int __maybe_unused spi_geni_resume_early(struct device *dev)
{
	struct spi_controller *spi = dev_get_drvdata(dev);
	struct spi_geni_master *mas = spi_controller_get_devdata(spi);
	int ret;

	if (mas->is_le_vm)
		return 0;

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "Entry - geni resume\n");
	ret = pm_runtime_force_resume(dev);
	if (ret)
		return ret;

	ret = spi_controller_resume(spi);
	if (ret) {
		pm_runtime_force_suspend(dev);
		SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "controller resume:%d\n", ret);
	}

	SPI_DBG_LOG(LOG_LVL_DEBUG, mas->dev, "geni resume completed\n");

	return ret;
}

static const struct dev_pm_ops spi_geni_pm_ops = {
	SET_RUNTIME_PM_OPS(spi_geni_runtime_suspend,
					spi_geni_runtime_resume, NULL)
	SET_LATE_SYSTEM_SLEEP_PM_OPS(spi_geni_suspend_late, spi_geni_resume_early)
};

static const struct of_device_id spi_geni_dt_match[] = {
	{ .compatible = "qcom,geni-spi", .data = (void *)GENI_SE_SPI },
	{ .compatible = "qcom,geni-qspi", .data = (void *)GENI_SE_QSPI },
	{}
};
MODULE_DEVICE_TABLE(of, spi_geni_dt_match);

static struct platform_driver spi_geni_driver = {
	.probe  = spi_geni_probe,
	.driver = {
		.name = "geni_spi",
		.pm = &spi_geni_pm_ops,
		.of_match_table = spi_geni_dt_match,
	},
};
module_platform_driver(spi_geni_driver);

MODULE_DESCRIPTION("SPI driver for GENI based QUP cores");
MODULE_LICENSE("GPL v2");
