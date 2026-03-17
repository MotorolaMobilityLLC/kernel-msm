/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020, Linaro Limited
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef QCOM_GPI_DMA_H
#define QCOM_GPI_DMA_H

#define GPI_RESULT_RESIDUE	GENMASK(23, 0)
#define GPI_RESULT_STATUS	GENMASK(31, 24)
#define GPI_COMPL_STATUS_BITS	GENMASK(12, 5)
#define GPI_GP_IRQ_BIT		9

/**
 * struct gpi_i2c_config1 - I2C High-Speed mode timing configuration
 * @tcycle_cnt: I2C HS mode TCYCLE counter value
 * @tlow_cnt: I2C HS mode TLOW counter value
 *
 * This structure is used for I2C High-Speed mode to configure the
 * high-speed timing parameters via CONFIG1 TRE. The CONFIG1 TRE
 * must be sent before the GO TRE when operating in HS mode.
 *
 * For I2C HS mode (3.4 MHz):
 * - tcycle_cnt: Typically 28 for 100 MHz source clock
 * - tlow_cnt: Typically 38 for 100 MHz source clock
 */
struct gpi_i2c_config1 {
	u16 tcycle_cnt;
	u16 tlow_cnt;
};

#define GPI_I2C_HS_TCYCLE_CNT  28
#define GPI_I2C_HS_TLOW_CNT    38

/**
 * enum spi_transfer_cmd - spi transfer commands
 */
enum spi_transfer_cmd {
	SPI_TX = 1,
	SPI_RX,
	SPI_DUPLEX,
	SPI_TX_RX = 7,
};

/**
 * struct gpi_spi_config - spi config for peripheral
 *
 * @loopback_en: spi loopback enable when set
 * @clock_pol_high: clock polarity
 * @data_pol_high: data polarity
 * @pack_en: process tx/rx buffers as packed
 * @word_len: spi word length
 * @clk_div: source clock divider
 * @clk_src: serial clock
 * @cmd: spi cmd
 * @fragmentation: keep CS asserted at end of sequence
 * @cs: chip select toggle
 * @set_config: set peripheral config
 * @rx_len: receive length for buffer
 * @first_xfer: First transfer from set of transfers
 * @last_xfer: Last transfer from set of transfers
 * @is_le_vm: SPI used from VM
 * @qspi_mode: represents requested QSPI mode
 * @dummy_cycles: number of dummy clock cycles for a transfer
 */
struct gpi_spi_config {
	u8 set_config;
	u8 loopback_en;
	u8 clock_pol_high;
	u8 data_pol_high;
	u8 pack_en;
	u8 word_len;
	u8 fragmentation;
	u8 cs;
	u8 dummy_cycles;
	u32 clk_div;
	u32 clk_src;
	enum spi_transfer_cmd cmd;
	u32 rx_len;
	bool first_xfer;
	bool last_xfer;
	bool is_le_vm;
	u16 qspi_mode;
};

enum i2c_op {
	I2C_WRITE = 1,
	I2C_READ,
	I2C_HS_WRITE = 0xa,
	I2C_HS_READ = 0xb,
};

/**
 * struct gpi_i2c_config - i2c config for peripheral
 *
 * @pack_enable: process tx/rx buffers as packed
 * @cycle_count: clock cycles to be sent
 * @high_count: high period of clock
 * @low_count: low period of clock
 * @clk_div: source clock divider
 * @clk_src: serial clock
 * @addr: i2c bus address
 * @stretch: stretch the clock at eot
 * @set_config: set peripheral config (CONFIG0)
 * @set_config1: set peripheral config1 (CONFIG1) - flag to enable CONFIG1 TRE
 * @config1: I2C HS mode timing configuration (CONFIG1 TRE parameters)
 * @rx_len: receive length for buffer
 * @op: i2c cmd
 * @muli-msg: is part of multi i2c r-w msgs
 * @dma_flags: Flags indicating DMA capabilities
 * @shared_se: bus is shared between subsystems
 * @first_msg: use it for tracking multimessage xfer
 * @last_msg: use it for tracking multimessage xfer
 * @is_le_vm: use it for LE-VM functionality
 */
struct gpi_i2c_config {
	u8 set_config;
	u8 set_config1;
	u8 pack_enable;
	u8 cycle_count;
	u8 high_count;
	u8 low_count;
	u8 addr;
	u8 stretch;
	u16 clk_div;
	u32 clk_src;
	struct gpi_i2c_config1 config1;
	u32 rx_len;
	enum i2c_op op;
	bool multi_msg;
	unsigned int dma_flags;
	bool shared_se;
	bool first_msg;
	bool last_msg;
	bool is_le_vm;
};

/**
 * struct gpi_i3c_config - i3c config for peripheral
 *
 * @pack_enable: process tx/rx buffers as packed
 * @cycle_count: clock cycles to be sent
 * @high_count: high period of clock
 * @low_count: low period of clock
 * @clk_div: source clock divider
 * @addr: i3c bus address
 * @stretch: stretch the clock at eot
 * @set_config: set peripheral config
 * @rx_len: length for buffer
 * @op: i3c cmd
 * @muli-msg: is part of multi i3c r-w msgs
 */
enum i3c_op {
	I3C_READ_IBI_HW = 0,
	I3C_I2C_WRITE,
	I3C_I2C_READ,
	I2C_WRITE_READ,
	I2C_ADDR_ONLY,
	I3C_INBAND_RESET,
	I2C_BUS_CLEAR,
	I2C_STOP_ON_BUS,
	I3C_HDR_DDR_EXIT,
	I3C_PRIVATE_WRITE,
	I3C_PRIVATE_READ,
	I3C_HDR_DDR_WRITE,
	I3C_HDR_DDR_READ,
	I3C_DIRECT_CCC_ADDR_ONLY,
	I3C_BCAST_CCC_ADDR_ONLY,
	I3C_READ_IBI,
	I3C_BCAST_CCC_WRITE,
	I3C_DIRECT_CCC_WRITE,
	I3C_DIRECT_CCC_READ,
};

struct gpi_i3c_config {
	u8 set_config_tre;
	u8 set_go_tre;
	u8 set_dma_tre;

	u8 i2c_t_low_cnt;
	u8 i2c_t_high_cnt;
	u8 i2c_t_cycle_cnt;
	u8 pack_enable;
	u8 i2c_speed_scale;
	u8 i3c_t_high_cnt;
	u8 i3c_t_cycle_cnt;
	u8 i3c_t_inter_xfer_delay;
	u8 clk_div;
	u8 clk_dfs;

	u8 addr_slave;
	enum i3c_op op;
	bool mipi_reset_wakeup_en;
	u8 ccc_hdr;
	u8 pre_xfer_delay;
	u8 post_xfer_delay;
	bool stop_stretch;
	bool pre_xfer_timestamp;
	bool post_xfer_timestamp;

	bool i2c_ignore_fail_nack;
	bool i2c_rx_finish_ack;
	bool i2c_bypass_addr_phase;
	bool use_7e;
	bool i3c_nack_ibi;
	bool i3c_cont_mode;

	u32 len;
	unsigned int dma_flags;
	bool is_write;

	//MHI trailer bits
	bool chain_bit;
	bool gsi_bei;
	bool ieot;
	bool ieob;
	bool link_rx;
	bool set_lock_tre;
	bool set_unlock_tre;
};

#endif /* QCOM_GPI_DMA_H */
