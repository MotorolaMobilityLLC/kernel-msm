/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2017-2021, The Linux Foundation. All rights reserved.
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _LINUX_QCOM_GENI_SE_COMMON
#define _LINUX_QCOM_GENI_SE_COMMON

#include <linux/clk.h>
#include <linux/dma-direction.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/sched/clock.h>
#include <linux/ipc_logging.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/interconnect.h>
#include <linux/soc/qcom/geni-se.h>

#ifdef CONFIG_ARM64
#define GENI_SE_DMA_PTR_L(ptr) ((u32)ptr)
#define GENI_SE_DMA_PTR_H(ptr) ((u32)(ptr >> 32))
#else
#define GENI_SE_DMA_PTR_L(ptr) ((u32)ptr)
#define GENI_SE_DMA_PTR_H(ptr) 0
#endif

#define QUPV3_TEST_BUS_EN      0x204 //write 0x11
#define QUPV3_TEST_BUS_SEL     0x200 //write 0x5  [for SE index 4)
#define QUPV3_TEST_BUS_REG     0x208 //Read only reg, to be read as part of dump
#define IPC_LOG_KPI_PAGES	(4)  // KPI IPC Log size

#define GENI_SE_ERR(log_ctx, print, dev, x...) do { \
ipc_log_string(log_ctx, x); \
if (print) { \
	if (dev) \
		dev_err((dev), x); \
	else \
		pr_err(x); \
} \
} while (0)

#define GENI_SE_DBG(log_ctx, print, dev, x...) do { \
ipc_log_string(log_ctx, x); \
if (print) { \
	if (dev) \
		dev_dbg((dev), x); \
	else \
		pr_debug(x); \
} \
} while (0)

#define DEFAULT_BUS_WIDTH	(4)

#define	GENI_SE_QSPI		0x9

#define IMMEDIATE_DMA_LEN	8

#define QTIMER_BIN		(0x220)
#define TIMESTAMP_DATA_SIZE	8

/* In KHz */
#define DEFAULT_SE_CLK	19200
#define SPI_CORE2X_VOTE	51000
#define Q2SPI_CORE2X_VOTE	100000
#define I2C_CORE2X_VOTE	50000
#define I3C_CORE2X_VOTE	50000
#define APPS_PROC_TO_QUP_VOTE	140000

/* COMMON SE REGISTERS */
#define GENI_GENERAL_CFG		(0x10)
#define GENI_CLK_CTRL_RO		(0x60)
#define GENI_FW_MULTILOCK_MSA_RO	(0x74)
#define GENI_INIT_CFG_REVISION		(0x0)

/* SE_DMA_GENERAL_CFG */
#define DMA_IF_EN_RO			(0xe20)
#define SE_GSI_EVENT_EN			(0xe18)
#define SE_IRQ_EN			(0xe1c)
#define DMA_GENERAL_CFG			(0xe30)
#define SE_DMA_QSB_TRANS_CFG           (0xe38)
#define SE_DMA_DEBUG_REG0		(0xE40)
#define SE_DMA_TX_PTR_L			(0xC30)
#define SE_DMA_TX_PTR_H			(0xC34)
#define SE_DMA_TX_ATTR			(0xC38)
#define SE_DMA_TX_LEN                   (0xC3C)
#define SE_DMA_TX_IRQ_EN                (0xC48)
#define SE_DMA_TX_LEN_IN                (0xC54)
#define GENI_SE_DMA_EOT_BUF		(BIT(0))

#define SE_DMA_RX_PTR_L			(0xD30)
#define SE_DMA_RX_PTR_H			(0xD34)
#define SE_DMA_RX_ATTR			(0xD38)
#define SE_DMA_RX_LEN			(0xD3C)
#define SE_DMA_RX_IRQ_EN                (0xD48)

#define SE_DMA_TX_IRQ_EN_SET	(0xC4C)
#define SE_DMA_TX_IRQ_EN_CLR	(0xC50)

#define SE_DMA_RX_IRQ_EN_SET	(0xD4C)
#define SE_DMA_RX_IRQ_EN_CLR	(0xD50)

#define TX_GENI_CANCEL_IRQ		(BIT(14))
#define SE_HW_PARAM_2                   (0xE2C)
/* DMA DEBUG Register fields */
#define DMA_TX_ACTIVE			(BIT(0))
#define DMA_RX_ACTIVE			(BIT(1))
#define DMA_TX_STATE			(GENMASK(7, 4))
#define DMA_RX_STATE			(GENMASK(11, 8))

/* SE_IRQ_EN fields */
#define DMA_RX_IRQ_EN			(BIT(0))
#define DMA_TX_IRQ_EN			(BIT(1))
#define GENI_M_IRQ_EN			(BIT(2))
#define GENI_S_IRQ_EN			(BIT(3))

#define GENI_FW_S_REVISION_RO	(0x6C)
#define FW_REV_VERSION_MSK		(GENMASK(7, 0))

/* SE_HW_PARAM_2 fields */
#define GEN_HW_FSM_I2C			(BIT(15))

/* GENI_OUTPUT_CTRL fields */
#define GENI_CFG_REG80		0x240
#define GENI_IO_MUX_0_EN	BIT(0)
#define GENI_IO_MUX_1_EN	BIT(2)

/* GENI_CFG_REG80 fields */
#define IO1_SEL_TX		BIT(2)
#define IO2_DATA_IN_SEL_PAD2	GENMASK(11, 10)
#define IO3_DATA_IN_SEL_PAD2	BIT(15)

#define GSI_TX_PACK_EN          (BIT(0))
#define GSI_RX_PACK_EN          (BIT(1))
#define GSI_PRESERVE_PACK       (BIT(2))

#define HW_VER_MAJOR_MASK GENMASK(31, 28)
#define HW_VER_MAJOR_SHFT 28
#define HW_VER_MINOR_MASK GENMASK(27, 16)
#define HW_VER_MINOR_SHFT 16
#define HW_VER_STEP_MASK GENMASK(15, 0)

#define OTHER_IO_OE		BIT(12)
#define IO2_DATA_IN_SEL		BIT(11)
#define RX_DATA_IN_SEL		BIT(8)
#define IO_MACRO_IO3_SEL	(GENMASK(7, 6))
#define IO_MACRO_IO2_SEL	BIT(5)
#define IO_MACRO_IO0_SEL_BIT	BIT(0)

#define MAX_CLKS		2

static const char * const icc_path_names[] = {"qup-core", "qup-config", "qup-memory"};
#define TOTAL_VOTE_INDEX		3
#define VOTE_INDEX_PROP_NAME		"qcom,vote-index"
#define GENI_TO_CORE_VOTE_PROP_NAME	"qcom,geni-to-core-vote"
#define CPU_TO_GENI_VOTE_PROP_NAME	"qcom,cpu-to-geni-vote"
#define GENI_TO_DDR_VOTE_PROP_NAME	"qcom,geni-to-ddr-vote"
#define INVALID_VOTE			0xFFFFFFFF

/**
 * struct geni_wrapper - Data structure to represent the QUP Wrapper Core
 * @dev:		Device pointer of the QUP wrapper core
 * @base:		Base address of this instance of QUP wrapper core
 * @clks:		Handle to the primary & optional secondary AHB clocks
 * @num_clks:		Number of clocks in clks array
 */
struct geni_wrapper {
	struct device *dev;
	void __iomem *base;
	struct clk_bulk_data clks[MAX_CLKS];
	int num_clks;
};

struct geni_se_ver_info {
	int hw_major_ver;
	int hw_minor_ver;
	int hw_step_ver;
	int m_fw_ver;
	int s_fw_ver;
};

/**
 * struct kpi_time - Help to capture KPI information
 * @len: length of the request
 * @time_stamp: Time stamp of the request
 *
 * This struct used to hold length and time stamp of Tx/Rx request
 *
 */
struct kpi_time {
	unsigned int len;
	unsigned long long time_stamp;
};

/**
 * struct split_dma_tre - holds tre flags information
 * @link_rx: set when a transfer expects Rx DMA TREs
 * @bei: set for Block Event Interrupt, Interrupt moderation
 * @ioet: used to Generate TCE after a transfer is completed
 * @ioet: used to Generate TCE with EOB code
 * @chain: TRE will have chain bit set to 1 in large transfers, except for last TRE
 *
 */
struct msm_tre_flags {
	u32 link_rx:1;
	u32 bei:1;
	u32 ieot:1;
	u32 ieob:1;
	u32 chain:1;
	u32 reserved:27;
};

static inline int geni_se_common_resources_init(struct geni_se *se, u32 geni_to_core,
			 u32 cpu_to_geni, u32 geni_to_ddr)
{
	int ret;

	ret = geni_icc_get(se, "qup-memory");
	if (ret)
		return ret;

	se->icc_paths[GENI_TO_CORE].avg_bw = geni_to_core;
	se->icc_paths[CPU_TO_GENI].avg_bw = cpu_to_geni;
	se->icc_paths[GENI_TO_DDR].avg_bw = geni_to_ddr;

	return ret;
}

static inline int geni_common_icc_set_bw(struct geni_se *se, void *ipcl)
{
	int i, ret;
	u32 avg_bw, peak_bw;

	for (i = 0; i < ARRAY_SIZE(se->icc_paths); i++) {
		avg_bw = se->icc_paths[i].avg_bw;
		peak_bw = se->icc_paths[i].avg_bw;

		if (i == 0)
			avg_bw = se->icc_paths[i].avg_bw / 100;

		ret = icc_set_bw(se->icc_paths[i].path, avg_bw, peak_bw);
		if (ret) {
			dev_err_ratelimited(se->dev, "ICC BW voting failed on path '%s': %d\n",
					    icc_path_names[i], ret);
			return ret;
		}
	}

	return 0;
}

/**
 * geni_common_reg_dma_addr() - Maps a hardware register for DMA access
 * @dev: Pointer to the device
 * @iova: Pointer to store the mapped DMA address
 * @offset: Offset of the register from the wrapper base address
 * @size: Size of the register
 *
 * This function maps a hardware register for DMA access, typically used for
 * DMA transfers.
 *
 * Return: 0 on success, negative error code on failure
 */
static inline int geni_common_reg_dma_addr(struct device *dev, dma_addr_t *iova,
					   u32 offset, u32 size)
{
	struct resource *wrapper_res;
	phys_addr_t reg_phys_addr;
	struct platform_device *wrapper_pdev = NULL;
	struct platform_device *pdev = to_platform_device(dev);
	struct device *wrapper_dev = pdev->dev.parent;

	if (!wrapper_dev || !dev_is_platform(wrapper_dev)) {
		dev_err(&pdev->dev,
			"Parent device for %s is not a platform device\n", dev_name(dev));
		return -ENODEV;
	}

	wrapper_pdev = to_platform_device(wrapper_dev);

	wrapper_res = platform_get_resource(wrapper_pdev, IORESOURCE_MEM, 0);
	reg_phys_addr = wrapper_res->start + offset;
	*iova = dma_map_resource(wrapper_dev, reg_phys_addr, size, DMA_TO_DEVICE, 0);
	if (dma_mapping_error(wrapper_dev, *iova)) {
		dev_err(&pdev->dev, "dma_map_resource %pK failed\n", iova);
		return -EIO;
	}

	return 0;
}

static inline int geni_se_common_get_proto(void __iomem *base)
{
	int proto;

	proto = ((readl_relaxed(base + GENI_FW_REVISION_RO)
			& FW_REV_PROTOCOL_MSK) >> FW_REV_PROTOCOL_SHFT);
	return proto;
}

/**
 * geni_se_common_get_m_fw - Read the Firmware ver for the Main sequencer engine
 * @base:   Base address of the serial engine's register block.
 *
 * Return:  Firmware version for the Main sequencer engine
 */
static inline int geni_se_common_get_m_fw(void __iomem *base)
{
	int fw_ver_m;

	fw_ver_m = ((readl_relaxed(base + GENI_FW_REVISION_RO)
			& FW_REV_VERSION_MSK));
	return fw_ver_m;
}

/**
 * geni_se_common_get_s_fw() - Read the Firmware ver for the Secondry sequencer engine
 * @base:   Base address of the serial engine's register block.
 *
 * Return:  Firmware version for the Secondry sequencer engine
 */
static inline int geni_se_common_get_s_fw(void __iomem *base)
{
	int fw_ver_s;

	fw_ver_s = ((readl_relaxed(base + GENI_FW_S_REVISION_RO)
			& FW_REV_VERSION_MSK));
	return fw_ver_s;
}

/**
 * geni_se_common_clks_off - Disabling SE clks and common clks
 * @se_clk:	Pointer to the SE-CLk.
 * @m_ahb_clk:	Pointer to the SE common m_ahb_clk.
 * @s_ahb_clk:	Pointer to the SE common s_ahb_clk.
 */
static inline void geni_se_common_clks_off(struct clk *se_clk, struct clk *m_ahb_clk,
					struct clk *s_ahb_clk)
{
	clk_disable_unprepare(se_clk);
	clk_disable_unprepare(m_ahb_clk);
	clk_disable_unprepare(s_ahb_clk);
}

/**
 * geni_se_common_clks_on - enabling SE clks and common clks
 * @se_clk:	Pointer to the SE-CLk.
 * @m_ahb_clk:	Pointer to the SE common m_ahb_clk.
 * @s_ahb_clk:	Pointer to the SE common s_ahb_clk.
 */
static inline int geni_se_common_clks_on(struct clk *se_clk, struct clk *m_ahb_clk,
					struct clk *s_ahb_clk)
{
	int ret;

	ret = clk_prepare_enable(m_ahb_clk);
	if (ret)
		goto clks_on_err1;

	ret = clk_prepare_enable(s_ahb_clk);
	if (ret)
		goto clks_on_err2;

	ret = clk_prepare_enable(se_clk);
	if (ret)
		goto clks_on_err3;

	return 0;

clks_on_err3:
	clk_disable_unprepare(s_ahb_clk);
clks_on_err2:
	clk_disable_unprepare(m_ahb_clk);
clks_on_err1:
	return ret;
}


/**
 * geni_write_reg() - Helper function to write into a GENI register
 * @value:	Value to be written into the register.
 * @base:	Base address of the serial engine's register block.
 * @offset:	Offset within the serial engine's register block.
 */
static inline  void geni_write_reg(unsigned int value, void __iomem *base, int offset)
{
	return writel_relaxed(value, (base + offset));
}

/**
 * geni_read_reg() - Helper function to read from a GENI register
 * @base:	Base address of the serial engine's register block.
 * @offset:	Offset within the serial engine's register block.
 *
 * Return:	Return the contents of the register.
 */
static inline unsigned int geni_read_reg(void __iomem *base, int offset)
{
	return readl_relaxed(base + offset);
}


/**
 * geni_se_common_iommu_map_buf() - Map a single buffer into QUPv3 context bank
 * @wrapper_dev:	Pointer to the corresponding QUPv3 wrapper core.
 * @iova:		Pointer in which the mapped virtual address is stored.
 * @buf:		Address of the buffer that needs to be mapped.
 * @size:		Size of the buffer.
 * @dir:		Direction of the DMA transfer.
 *
 * This function is used to map an already allocated buffer into the
 * QUPv3 context bank device space.
 *
 * Return:	0 on success, standard Linux error codes on failure/error.
 */
static inline int geni_se_common_iommu_map_buf(struct device *wrapper_dev, dma_addr_t *iova,
			  void *buf, size_t size, enum dma_data_direction dir)
{
	if (!wrapper_dev)
		return -EINVAL;

	*iova = dma_map_single(wrapper_dev, buf, size, dir);
	if (dma_mapping_error(wrapper_dev, *iova))
		return -EIO;

	return 0;
}

/**
 * geni_se_common_iommu_unmap_buf() - Unmap a single buffer from QUPv3 context bank
 * @wrapper_dev:	Pointer to the corresponding QUPv3 wrapper core.
 * @iova:		Pointer in which the mapped virtual address is stored.
 * @size:		Size of the buffer.
 * @dir:		Direction of the DMA transfer.
 *
 * This function is used to unmap an already mapped buffer from the
 * QUPv3 context bank device space.
 *
 * Return:	0 on success, standard Linux error codes on failure/error.
 */
static inline int geni_se_common_iommu_unmap_buf(struct device *wrapper_dev, dma_addr_t *iova,
			    size_t size, enum dma_data_direction dir)
{
	if (!dma_mapping_error(wrapper_dev, *iova))
		dma_unmap_single(wrapper_dev, *iova,  size, dir);
	return 0;
}

/**
 * geni_se_common_iommu_alloc_buf() - Allocate & map a single buffer into QUPv3
 *                 context bank
 * @wrapper_dev:    Pointer to the corresponding QUPv3 wrapper core.
 * @iova:       Pointer in which the mapped virtual address is stored.
 * @size:       Size of the buffer.
 *
 * This function is used to allocate a buffer and map it into the
 * QUPv3 context bank device space.
 *
 * Return:  address of the buffer on success, NULL or ERR_PTR on
 *      failure/error.
 */
static inline void *geni_se_common_iommu_alloc_buf(struct device *wrapper_dev, dma_addr_t *iova,
				size_t size)
{
	void *buf = NULL;

	if (!wrapper_dev || !iova || !size)
		return ERR_PTR(-EINVAL);

	*iova = DMA_MAPPING_ERROR;
	buf = dma_alloc_coherent(wrapper_dev, size, iova, GFP_KERNEL);
	return buf;
}

/**
 * geni_se_common_iommu_free_buf() - Unmap & free a single buffer from QUPv3
 *                context bank
 * @wrapper_dev:    Pointer to the corresponding QUPv3 wrapper core.
 * @iova:       Pointer in which the mapped virtual address is stored.
 * @buf:        Address of the buffer.
 * @size:       Size of the buffer.
 *
 * This function is used to unmap and free a buffer from the
 * QUPv3 context bank device space.
 *
 * Return:  0 on success, standard Linux error codes on failure/error.
 */
static inline int geni_se_common_iommu_free_buf(struct device *wrapper_dev, dma_addr_t *iova,
				void *buf, size_t size)
{
	if (!wrapper_dev || !iova || !buf || !size)
		return -EINVAL;

	dma_free_coherent(wrapper_dev, size, buf, *iova);
	return 0;
}

/**
 * geni_se_common_rx_dma_start() - Prepare Serial Engine registers for RX DMA
				transfers.
 * @base:       Base address of the SE register block.
 * @rx_len:     Length of the RX buffer.
 * @rx_dma:     Pointer to store the mapped DMA address.
 *
 * This function is used to prepare the Serial Engine registers for DMA RX.
 *
 * Return:  None.
 */
static inline void geni_se_common_rx_dma_start(void __iomem *base, int rx_len, dma_addr_t *rx_dma)
{
	if (!*rx_dma || !base || !rx_len)
		return;

	geni_write_reg(7, base, SE_DMA_RX_IRQ_EN_SET);
	geni_write_reg(GENI_SE_DMA_PTR_L(*rx_dma), base, SE_DMA_RX_PTR_L);
	geni_write_reg(GENI_SE_DMA_PTR_H(*rx_dma), base, SE_DMA_RX_PTR_H);
	/* RX does not have EOT bit */
	geni_write_reg(0, base, SE_DMA_RX_ATTR);

	/* Ensure that above register writes went through */
	 mb();
	geni_write_reg(rx_len, base, SE_DMA_RX_LEN);
}

/**
 * geni_se_common_get_major_minor_num() - Split qup hw_version into
				major, minor and step.
 * @hw_version:	HW version of the qup
 * @major:      Buffer for Major Version field.
 * @minor:      Buffer for Minor Version field.
 * @step:       Buffer for Step Version field.
 *
 * Return:  None
 */
static inline void geni_se_common_get_major_minor_num(u32 hw_version,
			unsigned int *major, unsigned int *minor, unsigned int *step)
{
	*major = (hw_version & HW_VER_MAJOR_MASK) >> HW_VER_MAJOR_SHFT;
	*minor = (hw_version & HW_VER_MINOR_MASK) >> HW_VER_MINOR_SHFT;
	*step = hw_version & HW_VER_STEP_MASK;
}

/*
 * test_bus_enable_per_qupv3: enables particular test bus number.
 * @wrapper_dev: QUPV3 common driver handle from SE driver
 *
 * Note: Need to call only once.
 *
 * Return: none
 */
static inline void test_bus_enable_per_qupv3(struct device *wrapper_dev, void *ipc)
{
	struct geni_se *geni_se_dev;

	geni_se_dev = dev_get_drvdata(wrapper_dev);
	//Enablement of test bus is required only once.
	//TEST_BUS_EN:4, TEST_BUS_REG_EN:0
	geni_write_reg(0x11, geni_se_dev->base, QUPV3_TEST_BUS_EN);
	GENI_SE_ERR(ipc, false, geni_se_dev->dev,
		    "%s: TEST_BUS_EN: 0x%x @address:%p\n",
		    __func__, geni_read_reg(geni_se_dev->base, QUPV3_TEST_BUS_EN),
		    (geni_se_dev->base + QUPV3_TEST_BUS_EN));
}

/*
 * test_bus_select_per_qupv3: Selects the test bus as required
 * @wrapper_dev: QUPV3 common driver handle from SE driver
 * @test_bus_num: GENI SE number from QUPV3 core. E.g. SE0 should pass value 1.
 *
 * @Return: None
 */
static inline void test_bus_select_per_qupv3(struct device *wrapper_dev, u8 test_bus_num, void *ipc)
{
	struct geni_se *geni_se_dev;

	geni_se_dev = dev_get_drvdata(wrapper_dev);

	geni_write_reg(test_bus_num, geni_se_dev->base, QUPV3_TEST_BUS_SEL);
	GENI_SE_ERR(ipc, false, geni_se_dev->dev,
		    "%s: readback TEST_BUS_SEL: 0x%x @address:%p\n",
		    __func__, geni_read_reg(geni_se_dev->base, QUPV3_TEST_BUS_SEL),
		    (geni_se_dev->base + QUPV3_TEST_BUS_SEL));
}

/*
 * test_bus_read_per_qupv3: Selects the test bus as required
 * @wrapper_dev: QUPV3 common driver handle from SE driver
 *
 * Return: None
 */
static inline void test_bus_read_per_qupv3(struct device *wrapper_dev, void *ipc)
{
	struct geni_se *geni_se_dev;

	geni_se_dev = dev_get_drvdata(wrapper_dev);
	GENI_SE_ERR(ipc, false, geni_se_dev->dev,
		    "%s: dump QUPV3_TEST_BUS_REG:0x%x\n",
		    __func__, geni_read_reg(geni_se_dev->base, QUPV3_TEST_BUS_REG));
}

/**
 * geni_capture_start_time() - Used to capture start time of a function.
 * @se: serial engine device
 * @ipc: which IPC module to be used to log.
 * @func: for which function start time is captured.
 * @geni_kpi_capture_enabled: kpi capture enable flag to start capture the logs or not.
 *
 * Return:  start time if kpi geni_kpi_capture_enabled flag enabled or error value.
 */
static inline unsigned long long geni_capture_start_time(struct geni_se *se, void *ipc,
							 const char *func,
							 int geni_kpi_capture_enabled)
{
	struct device *dev = se->dev;
	unsigned long long start_time = 0;

	if (!ipc)
		return -EINVAL;

	if (geni_kpi_capture_enabled) {
		start_time = sched_clock();
		GENI_SE_ERR(ipc, false, dev,
			    "%s:start at %llu nsec(%llu usec)\n", func,
			    start_time, (start_time / 1000));
	}
	return start_time;
}

/**
 * geni_capture_stop_time() - Logs the function execution time
 * @se:	serial engine device
 * @ipc: which IPC module to be used to log.
 * @func: for which function kpi capture is used.
 * @geni_kpi_capture_enabled: kpi capture enable flag to start capture the logs or not.
 * @start_time: start time of the function
 * @len: Number of bytes of transfer
 * @freq: frequency of operation
 * Return: None
 */
static inline void geni_capture_stop_time(struct geni_se *se, void *ipc,
					  const char *func, int geni_kpi_capture_enabled,
					  unsigned long long start_time, unsigned int len,
					  unsigned int freq)
{
	struct device *dev = se->dev;
	unsigned long long exec_time = 0;

	if (!ipc)
		return;

	if (geni_kpi_capture_enabled && start_time) {
		exec_time = sched_clock() - start_time;
		if (!len)
			GENI_SE_ERR(ipc, false, dev,
				    "%s:took %llu nsec(%llu usec)\n",
				    func, exec_time, (exec_time / 1000));
		else if (len != 0 && freq != 0)
			GENI_SE_ERR(ipc, false, dev,
				    "%s:took %llu nsec(%llu usec) for %u bytes with freq %u\n",
				    func, exec_time, (exec_time / 1000), len, freq);
		else
			GENI_SE_ERR(ipc, false, dev,
				    "%s:took %llu nsec(%llu usec) for %u bytes\n", func,
				    exec_time, (exec_time / 1000), len);
	}
}

/**
 * geni_se_clks_off() - Turn off clocks associated with the serial engine
 * @se: Pointer to the concerned serial engine.
 *
 * This function disables the bulk clocks associated with the wrapper.
 */
static inline void geni_se_clks_off(struct geni_se *se)
{
	struct geni_wrapper *wrapper = se->wrapper;

	if (!wrapper)
		return;

	clk_disable_unprepare(se->clk);
	clk_bulk_disable_unprepare(wrapper->num_clks, wrapper->clks);
}

/**
 * typedef geni_log_fn - Logging function callback type
 *
 * This typedef defines the signature for logging functions used by
 * geni_common_dump_dbg_regs(). Each driver can provide its own
 * logging implementation.
 */
typedef void (*geni_log_fn)(struct device *dev, const char *fmt, ...);

/**
 * geni_common_dump_dbg_regs() - Print relevant registers that capture the
 *                                state of a Serial Engine
 * @base:      Base address of the SE's register space
 * @dev:       Device pointer for logging
 * @log_fn:    Logging function callback
 *
 * This function reads and logs all the registers that capture the state
 * of a Serial Engine to help debug errors. It's a common implementation
 * used by I2C, I3C, and SPI GENI drivers.
 *
 * Return: None
 */
static inline void geni_common_dump_dbg_regs(void __iomem *base,
					     struct device *dev,
					     geni_log_fn log_fn)
{
	u32 m_cmd0, m_irq_status, s_cmd0, s_irq_status;
	u32 geni_status, geni_ios, dma_rx_irq, dma_tx_irq;
	u32 rx_fifo_status, tx_fifo_status, se_dma_dbg, m_cmd_ctrl;
	u32 se_dma_rx_len, se_dma_rx_len_in, se_dma_tx_len, se_dma_tx_len_in;
	u32 geni_m_irq_en, geni_s_irq_en, geni_dma_tx_irq_en, geni_dma_rx_irq_en;
	u32 geni_general_cfg, geni_output_ctrl, geni_clk_ctrl_ro;
	u32 fifo_if_disable_ro, geni_fw_multilock_msa_ro, geni_clk_sel;
	u32 m_irq_en, se_dma_tx_attr, se_dma_tx_irq_stat;
	u32 se_dma_rx_attr, se_dma_rx_irq_stat, se_gsi_event_en;
	u32 se_irq_en, dma_if_en_ro, dma_general_cfg, dma_debug_reg0;

	if (!base || !dev || !log_fn)
		return;

	m_cmd0 = readl_relaxed(base + SE_GENI_M_CMD0);
	m_irq_status = readl_relaxed(base + SE_GENI_M_IRQ_STATUS);
	s_cmd0 = readl_relaxed(base + SE_GENI_S_CMD0);
	s_irq_status = readl_relaxed(base + SE_GENI_S_IRQ_STATUS);
	geni_status = readl_relaxed(base + SE_GENI_STATUS);
	geni_ios = readl_relaxed(base + SE_GENI_IOS);
	dma_tx_irq = readl_relaxed(base + SE_DMA_TX_IRQ_STAT);
	dma_rx_irq = readl_relaxed(base + SE_DMA_RX_IRQ_STAT);
	rx_fifo_status = readl_relaxed(base + SE_GENI_RX_FIFO_STATUS);
	tx_fifo_status = readl_relaxed(base + SE_GENI_TX_FIFO_STATUS);
	se_dma_dbg = readl_relaxed(base + SE_DMA_DEBUG_REG0);
	m_cmd_ctrl = readl_relaxed(base + SE_GENI_M_CMD_CTRL_REG);
	se_dma_rx_len = readl_relaxed(base + SE_DMA_RX_LEN);
	se_dma_rx_len_in = readl_relaxed(base + SE_DMA_RX_LEN_IN);
	se_dma_tx_len = readl_relaxed(base + SE_DMA_TX_LEN);
	se_dma_tx_len_in = readl_relaxed(base + SE_DMA_TX_LEN_IN);
	geni_m_irq_en = readl_relaxed(base + SE_GENI_M_IRQ_EN);
	geni_s_irq_en = readl_relaxed(base + SE_GENI_S_IRQ_EN);
	geni_dma_tx_irq_en = readl_relaxed(base + SE_DMA_TX_IRQ_EN);
	geni_dma_rx_irq_en = readl_relaxed(base + SE_DMA_RX_IRQ_EN);
	geni_general_cfg = readl_relaxed(base + GENI_GENERAL_CFG);
	geni_output_ctrl = readl_relaxed(base + GENI_OUTPUT_CTRL);
	geni_clk_ctrl_ro = readl_relaxed(base + GENI_CLK_CTRL_RO);
	fifo_if_disable_ro = readl_relaxed(base + GENI_IF_DISABLE_RO);
	geni_fw_multilock_msa_ro = readl_relaxed(base + GENI_FW_MULTILOCK_MSA_RO);
	geni_clk_sel = readl_relaxed(base + SE_GENI_CLK_SEL);
	m_irq_en = readl_relaxed(base + SE_GENI_M_IRQ_EN);
	se_dma_tx_attr = readl_relaxed(base + SE_DMA_TX_ATTR);
	se_dma_tx_irq_stat = readl_relaxed(base + SE_DMA_TX_IRQ_STAT);
	se_dma_rx_attr = readl_relaxed(base + SE_DMA_RX_ATTR);
	se_dma_rx_irq_stat = readl_relaxed(base + SE_DMA_RX_IRQ_STAT);
	se_gsi_event_en = readl_relaxed(base + SE_GSI_EVENT_EN);
	se_irq_en = readl_relaxed(base + SE_IRQ_EN);
	dma_if_en_ro = readl_relaxed(base + DMA_IF_EN_RO);
	dma_general_cfg = readl_relaxed(base + DMA_GENERAL_CFG);
	dma_debug_reg0 = readl_relaxed(base + SE_DMA_DEBUG_REG0);

	log_fn(dev, "%s: m_cmd0:0x%x, m_irq_status:0x%x, geni_status:0x%x, geni_ios:0x%x\n",
	       __func__, m_cmd0, m_irq_status, geni_status, geni_ios);
	log_fn(dev, "dma_rx_irq:0x%x, dma_tx_irq:0x%x, rx_fifo_sts:0x%x, tx_fifo_sts:0x%x\n",
	       dma_rx_irq, dma_tx_irq, rx_fifo_status, tx_fifo_status);
	log_fn(dev, "se_dma_dbg:0x%x, m_cmd_ctrl:0x%x, dma_rxlen:0x%x, dma_rxlen_in:0x%x\n",
	       se_dma_dbg, m_cmd_ctrl, se_dma_rx_len, se_dma_rx_len_in);
	log_fn(dev, "dma_txlen:0x%x, dma_txlen_in:0x%x s_irq_status:0x%x\n",
	       se_dma_tx_len, se_dma_tx_len_in, s_irq_status);
	log_fn(dev, "dma_txirq_en:0x%x, dma_rxirq_en:0x%x geni_m_irq_en:0x%x geni_s_irq_en:0x%x\n",
	       geni_dma_tx_irq_en, geni_dma_rx_irq_en, geni_m_irq_en, geni_s_irq_en);
	log_fn(dev, "geni_dma_tx_irq_en:0x%x, geni_dma_rx_irq_en:0x%x, geni_general_cfg:0x%x\n",
	       geni_dma_tx_irq_en, geni_dma_rx_irq_en, geni_general_cfg);
	log_fn(dev, "geni_clk_ctrl_ro:0x%x, m_irq_en:0x%x, geni_clk_sel:0x%x\n",
	       geni_clk_ctrl_ro, m_irq_en, geni_clk_sel);
	log_fn(dev, "fifo_if_disable_ro:0x%x, se_dma_tx_attr:0x%x, se_dma_rx_attr:0x%x\n",
	       fifo_if_disable_ro, se_dma_tx_attr, se_dma_rx_attr);
	log_fn(dev, "geni_fw_multilock_msa_ro:0x%x, se_irq_en:0x%x, dma_if_en_ro:0x%x\n",
	       geni_fw_multilock_msa_ro, se_irq_en, dma_if_en_ro);
	log_fn(dev, "se_dma_tx_irq_stat:0x%x, se_dma_rx_irq_stat:0x%x, se_gsi_event_en:0x%x\n",
	       se_dma_tx_irq_stat, se_dma_rx_irq_stat, se_gsi_event_en);
	log_fn(dev, "geni_output_ctrl:0x%x, dma_general_cfg:0x%x, dma_debug_reg0:0x%x\n",
	       geni_output_ctrl, dma_general_cfg, dma_debug_reg0);
}

/**
 * geni_se_read_vote: Function to read vote values set using dt property.
 * @wrapper_node: wrapper device node.
 * @path: path value describing geni to core, cpu to geni, or geni to ddr.
 * @vote_index_value: index values for the respective path.
 * @dev: Associated device.
 *
 * This function reads vote values corresponding to the path.
 *
 * return: vote value read from dtsi or Invalid vote value 0xFFFFFFFF in case of failure.
 */
static u32 geni_se_read_vote(struct device_node *wrapper_node, enum geni_icc_path_index path,
			     u32  *vote_index_value, struct device *dev)
{
	char *vote_property_name[TOTAL_VOTE_INDEX] = {
		GENI_TO_CORE_VOTE_PROP_NAME,
		CPU_TO_GENI_VOTE_PROP_NAME,
		GENI_TO_DDR_VOTE_PROP_NAME
	};
	const __be32 *perf_values;
	int len, i, no_of_entries;
	u32 vote_value = INVALID_VOTE;

	if (path >= TOTAL_VOTE_INDEX)
		return vote_value;

	perf_values = of_get_property(wrapper_node, vote_property_name[path], &len);
	if (!perf_values || len % sizeof(u32)) {
		dev_err(dev, "Property %s not found or invalid\n", vote_property_name[path]);
		return vote_value;
	}

	no_of_entries = len / sizeof(u32);
	dev_dbg(dev, "no_of_entries: %d Property: %s\n", no_of_entries, vote_property_name[path]);
	if (vote_index_value[path] >= no_of_entries) {
		dev_err(dev, "Invalid Index: %d Number of values: %d property: %s\n",
			vote_index_value[path], no_of_entries, vote_property_name[path]);
		return vote_value;
	}

	for (i = 0; i < no_of_entries; i++) {
		if (i == vote_index_value[path]) {
			vote_value = be32_to_cpup(perf_values + i);
			dev_dbg(dev, "Index %d: vote_value value: %u\n", i, vote_value);
			break;
		}
	}

	return vote_value;
}

/**
 * geni_se_get_common_resources: Function to read dt properties
 * from dtsi and set respective vote values.
 * @pdev: structure to platform driver.
 * @se_rsc: structure to geni_se.
 *
 * This function reads all possible clock vote values for Geni
 * to Core, CPU to Geni, and Geni to DDR, as per hardware support.
 * It also reads the vote index property and selects the respective
 * vote values from the list of values based on the index passed.
 * If these properties are not mentioned or are only partially
 * mentioned in the device tree source (DTSI), it will initialize
 * them with default vote values. Once it finds the correct value
 * for each property, it will initialize those values using the
 * geni_se_common_resources_init function.
 *
 * return: 0 on Success and negative value on Failure.
 */
static inline int geni_se_get_common_resources(struct platform_device *pdev,
					       struct geni_se *se_rsc)
{
	u32 vote_index_value[TOTAL_VOTE_INDEX] = {0};
	const __be32 *vote_index_list;
	int len, i, no_of_entries;
	u32 geni_to_core, cpu_to_geni, geni_to_ddr;
	struct device_node *wrapper_node = pdev->dev.parent->of_node;

	vote_index_list = of_get_property(pdev->dev.of_node, VOTE_INDEX_PROP_NAME, &len);
	if (!vote_index_list || len % sizeof(u32)) {
		dev_err(&pdev->dev, "Property %s not found or invalid, len: %d\n",
			VOTE_INDEX_PROP_NAME, len);
		goto dts_err;
	}

	no_of_entries = len / sizeof(u32);
	dev_dbg(&pdev->dev, "no_of_entries: %d VOTE_INDEX_PROP_NAME: %s\n",
		no_of_entries, VOTE_INDEX_PROP_NAME);
	if (no_of_entries != TOTAL_VOTE_INDEX) {
		dev_err(&pdev->dev, "Invalid Index list Number of entries: %d property: %s\n",
			no_of_entries, VOTE_INDEX_PROP_NAME);
		goto dts_err;
	}

	for (i = 0; i < no_of_entries; i++)
		vote_index_value[i] = be32_to_cpup(vote_index_list + i);

	geni_to_core = geni_se_read_vote(wrapper_node, GENI_TO_CORE, vote_index_value, &pdev->dev);
	if (geni_to_core == INVALID_VOTE)
		goto dts_err;

	cpu_to_geni = geni_se_read_vote(wrapper_node, CPU_TO_GENI, vote_index_value, &pdev->dev);
	if (cpu_to_geni == INVALID_VOTE)
		goto dts_err;

	geni_to_ddr = geni_se_read_vote(wrapper_node, GENI_TO_DDR, vote_index_value, &pdev->dev);
	if (geni_to_ddr == INVALID_VOTE)
		goto dts_err;

	dev_dbg(&pdev->dev, "Voting with geni_to_core: %u cpu_to_geni: %u geni_to_ddr: %u\n",
		geni_to_core, cpu_to_geni, geni_to_ddr);

	return geni_se_common_resources_init(se_rsc, geni_to_core, cpu_to_geni, geni_to_ddr);

dts_err:
	dev_dbg(&pdev->dev, "vote property not found, will load default vote\n");
	return -EINVAL;
}

#endif
