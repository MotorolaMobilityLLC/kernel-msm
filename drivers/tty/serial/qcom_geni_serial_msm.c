// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

/* Disable MMIO tracing to prevent excessive logging of unwanted MMIO traces */
#define __DISABLE_TRACE_MMIO__

#include <linux/clk.h>
#include <linux/console.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/pm_domain.h>
#include <linux/pm_opp.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/pm_wakeirq.h>
#include <linux/soc/qcom/geni-se.h>
#include <linux/serial.h>
#include <linux/serial_core.h>
#include <linux/slab.h>
#include <linux/tty.h>
#include <linux/tty_flip.h>
#include <dt-bindings/interconnect/qcom,icc.h>

#define CREATE_TRACE_POINTS
#include <trace/events/qup_buses_trace.h>
#include <trace/events/qup_serial_trace.h>
#include <linux/qcom-geni-se-common.h>
#include <linux/qcom-geni-se-trace.h>

/* UART specific GENI registers */
#define SE_UART_LOOPBACK_CFG		0x22c
#define SE_UART_IO_MACRO_CTRL		0x240
#define SE_UART_TX_TRANS_CFG		0x25c
#define SE_UART_TX_WORD_LEN		0x268
#define SE_UART_TX_STOP_BIT_LEN		0x26c
#define SE_UART_TX_TRANS_LEN		0x270
#define GENI_CFG_REG95			0x27c
#define GENI_CFG_REG96			0x280
#define SE_UART_RX_TRANS_CFG		0x280
#define SE_UART_RX_WORD_LEN		0x28c
#define SE_UART_RX_STALE_CNT		0x294
#define GENI_CFG_REG103			0x29c
#define GENI_CFG_REG104			0x2a0
#define SE_UART_TX_PARITY_CFG		0x2a4
#define SE_UART_RX_PARITY_CFG		0x2a8
#define SE_UART_MANUAL_RFR		0x2ac

/* SE_UART_TRANS_CFG */
#define UART_TX_PAR_EN			BIT(0)
#define UART_CTS_MASK			BIT(1)

/* SE_UART_TX_STOP_BIT_LEN */
#define TX_STOP_BIT_LEN_1		0
#define TX_STOP_BIT_LEN_2		2

/* GENI_CFG_REG96 bits */
#define S_SW_COMP2			BIT(2)
#define S_SW_COMP5			BIT(5)

/* 10x oversampling configuration */
#define GENI_CFG_REG95_10X_VAL		0x7
#define GENI_CFG_REG96_10X_CLEAR_MASK	(S_SW_COMP2 | S_SW_COMP5)
#define GENI_CFG_REG103_10X_VAL		0x101C0C
#define GENI_CFG_REG104_10X_VAL		0x8

/* SE_UART_RX_TRANS_CFG */
#define UART_RX_PAR_EN			BIT(3)

/* SE_UART_RX_WORD_LEN */
#define RX_WORD_LEN_MASK		GENMASK(9, 0)

/* SE_UART_RX_STALE_CNT */
#define RX_STALE_CNT			GENMASK(23, 0)

/* SE_UART_TX_PARITY_CFG/RX_PARITY_CFG */
#define PAR_CALC_EN			BIT(0)
#define PAR_EVEN			0x00
#define PAR_ODD				0x01
#define PAR_SPACE			0x10

/* SE_UART_MANUAL_RFR register fields */
#define UART_MANUAL_RFR_EN		BIT(31)
#define UART_RFR_NOT_READY		BIT(1)
#define UART_RFR_READY			BIT(0)

/* Additional DMA and debug registers (not in geni-se.h) */
#define SE_DMA_IF_EN                    0x004
#define SE_GENI_GENERAL_CFG             0x010
#define M_CMD_ERR_STATUS                0x624
#define M_FW_ERR_STATUS                 0x628
#define SE_DMA_TX_MAX_BURST             0xC5C
#define SE_DMA_RX_MAX_BURST             0xD5C

/* UART M_CMD OP codes */
#define UART_START_TX			0x1
/* UART S_CMD OP codes */
#define UART_START_READ			0x1
#define UART_PARAM			0x1
#define UART_PARAM_SKIP_FRAME_ERR_CHAR	BIT(5)
#define UART_PARAM_SKIP_BREAK_CHAR	BIT(6)
#define UART_PARAM_RFR_OPEN		BIT(7)

#define UART_OVERSAMPLING		32
#define STALE_TIMEOUT			16
#define DEFAULT_BITS_PER_CHAR		10
#define STALE_COUNT			(DEFAULT_BITS_PER_CHAR * STALE_TIMEOUT)
#define SEC_TO_USEC			(1000000)
#define SYSTEM_DELAY			(500) /* 500 usec */
#define STALE_DELAY_MAX			(10000) /* 10 msec */
#define GENI_UART_CONS_PORTS		1
#define GENI_UART_PORTS			3
#define DEF_FIFO_DEPTH_WORDS		16
#define DEF_TX_WM			2
#define DEF_FIFO_WIDTH_BITS		32
#define UART_RX_WM			2

/* SE_UART_LOOPBACK_CFG */
#define RX_TX_SORTED			BIT(0)
#define CTS_RTS_SORTED			BIT(1)
#define RX_TX_CTS_RTS_SORTED		(RX_TX_SORTED | CTS_RTS_SORTED)

/* UART pin swap value */
#define DEFAULT_IO_MACRO_IO0_IO1_MASK	GENMASK(3, 0)
#define IO_MACRO_IO0_SEL		0x3
#define DEFAULT_IO_MACRO_IO2_IO3_MASK	GENMASK(15, 4)
#define IO_MACRO_IO2_IO3_SWAP		0x4640

/* We always configure 4 bytes per FIFO word */
#define BYTES_PER_FIFO_WORD		4U

#define DMA_RX_BUF_SIZE		2048
#define DATA_BYTES_PER_LINE	32

#define WAIT_XFER_MAX_ITER		2
#define WAIT_XFER_MIN_TIMEOUT_US	100
#define WAIT_XFER_MAX_TIMEOUT_US	150

static DEFINE_IDA(port_ida);
#define DOMAIN_IDX_POWER	0
#define DOMAIN_IDX_PERF		1

static int uart_log_level = -1; /* Default: disabled */

#define UART_LOG(log_fn, level, dev, fmt, ...) \
	do { \
		typeof(dev) _dev = (dev); \
		if ((level) <= uart_log_level) \
			geni_trace_log(_dev, "serial", fmt, ##__VA_ARGS__); \
		if ((level) <= LOG_LVL_INFO) \
			log_fn(_dev, fmt, ##__VA_ARGS__); \
	} while (0)

#define UART_ERR_LOG(level, dev, fmt, ...) UART_LOG(dev_err, level, dev, fmt, ##__VA_ARGS__)
#define UART_DBG_LOG(level, dev, fmt, ...) UART_LOG(dev_dbg, level, dev, fmt, ##__VA_ARGS__)
#define UART_INFO_LOG(level, dev, fmt, ...) UART_LOG(dev_info, level, dev, fmt, ##__VA_ARGS__)
#define UART_WARN_LOG(level, dev, fmt, ...) UART_LOG(dev_warn, level, dev, fmt, ##__VA_ARGS__)

#define DEFAULT_MAX_DATA_DUMP_SIZE	16

/**
 * enum uart_error_code: Various error codes used by driver
 * @UART_ERROR_DEFAULT: Default error code (no error)
 * @UART_ERROR_INVALID_FW_LOADED: Invalid firmware loaded
 * @UART_ERROR_CLK_GET_FAIL: Failed to get clock
 * @UART_ERROR_SE_CLK_RATE_FAIL: Failed to find suitable clock rate
 * @UART_ERROR_SE_RESOURCES_INIT_FAIL: Serial engine resources init failed
 * @UART_ERROR_SE_RESOURCES_ON_FAIL: Serial engine resources on failed
 * @UART_ERROR_SE_RESOURCES_OFF_FAIL: Serial engine resources off failed
 * @UART_ERROR_TX_DMA_MAP_FAIL: TX DMA mapping failed
 * @UART_ERROR_TX_CANCEL_FAIL: TX cancel command failed
 * @UART_ERROR_TX_ABORT_FAIL: TX abort command failed
 * @UART_ERROR_TX_FSM_RESET_FAIL: TX FSM reset failed
 * @UART_ERROR_RX_CANCEL_FAIL: RX cancel command failed
 * @UART_ERROR_RX_ABORT_FAIL: RX abort command failed
 * @UART_ERROR_RX_FSM_RESET_FAIL: RX FSM reset failed
 * @UART_ERROR_RX_TTY_INSERT_FAIL: Failed to insert data into TTY buffer
 * @UART_ERROR_ILLEGAL_INTERRUPT: Illegal interrupt encountered
 * @UART_ERROR_BUFFER_OVERRUN: RX FIFO buffer overrun
 * @UART_ERROR_RX_PARITY_ERROR: RX parity error
 * @UART_ERROR_RX_BREAK_ERROR: RX break error
 * @UART_ERROR_RX_SBE_ERROR: RX single bit error (AHB bus error during DMA)
 * @UART_ERROR_RTS_HIGH: Remote RTS/RFR is high, peer not ready to receive
 * @UART_ERROR_FLOW_OFF: UART flow control is off (manual RFR enabled)
 * @UART_ERROR_RX_FRAMING_ERR: RX framing error
 * @UART_ERROR_RX_DMA_MAP_FAIL: RX DMA mapping failed
 * @UART_ERROR_CODE_MAX: Keep last
 */
enum uart_error_code {
	UART_ERROR_DEFAULT = 0,
	UART_ERROR_INVALID_FW_LOADED = 1,
	UART_ERROR_CLK_GET_FAIL = 2,
	UART_ERROR_SE_CLK_RATE_FAIL = 3,
	UART_ERROR_SE_RESOURCES_INIT_FAIL = 4,
	UART_ERROR_SE_RESOURCES_ON_FAIL = 5,
	UART_ERROR_SE_RESOURCES_OFF_FAIL = 6,
	UART_ERROR_TX_DMA_MAP_FAIL = 7,
	UART_ERROR_TX_CANCEL_FAIL = 8,
	UART_ERROR_TX_ABORT_FAIL = 9,
	UART_ERROR_TX_FSM_RESET_FAIL = 10,
	UART_ERROR_RX_CANCEL_FAIL = 11,
	UART_ERROR_RX_ABORT_FAIL = 12,
	UART_ERROR_RX_FSM_RESET_FAIL = 13,
	UART_ERROR_RX_TTY_INSERT_FAIL = 14,
	UART_ERROR_ILLEGAL_INTERRUPT = 15,
	UART_ERROR_BUFFER_OVERRUN = 16,
	UART_ERROR_RX_PARITY_ERROR = 17,
	UART_ERROR_RX_BREAK_ERROR = 18,
	UART_ERROR_RX_SBE_ERROR = 19,
	UART_ERROR_RTS_HIGH = 20,
	UART_ERROR_FLOW_OFF = 21,
	UART_ERROR_RX_FRAMING_ERR = 22,
	UART_ERROR_RX_DMA_MAP_FAIL = 23,

	/* keep last */
	UART_ERROR_CODE_MAX,
};

struct qcom_geni_device_data {
	bool console;
	enum geni_se_xfer_mode mode;
	struct dev_pm_domain_attach_data pd_data;
	int (*geni_serial_pwr_rsc_init)(struct uart_port *uport);
	int (*geni_serial_set_rate)(struct uart_port *uport, unsigned long clk_freq);
	int (*geni_serial_switch_power_state)(struct uart_port *uport, bool state);
};

struct qcom_geni_private_data {
	/* NOTE: earlycon port will have NULL here */
	struct uart_driver *drv;

	u32 poll_cached_bytes;
	unsigned int poll_cached_bytes_cnt;

	u32 write_cached_bytes;
	unsigned int write_cached_bytes_cnt;
};

struct qcom_geni_serial_port {
	struct uart_port uport;
	struct geni_se se;
	const char *name;
	u32 tx_fifo_depth;
	u32 tx_fifo_width;
	u32 rx_fifo_depth;
	dma_addr_t tx_dma_addr;
	dma_addr_t rx_dma_addr;
	bool setup;
	unsigned long poll_timeout_us;
	unsigned long clk_rate;
	void *rx_buf;
	u32 loopback;
	bool brk;
	unsigned int cur_baud;

	unsigned int tx_remaining;
	unsigned int tx_queued;
	unsigned int tx_stuck_count; /* consecutive stuck TX attempts */
	int wakeup_irq;
	bool rx_tx_swap;
	bool cts_rts_swap;
	bool oversampling_10x;  /* DT flag for 10x oversampling */

	struct qcom_geni_private_data private_data;
	const struct qcom_geni_device_data *dev_data;
	struct dev_pm_domain_list *pd_list;

	/* Data dump control */
	int max_data_dump_size;
	spinlock_t data_dump_lock; /* Protects data dump operations */

	atomic_t wakeup_ref_held;    /* 1 = wakeup thread claimed this suspend cycle */
	atomic_t wakeup_irq_enabled; /* 1 = wakeup IRQ currently enabled (balance guard) */
	atomic_t main_irq_enabled;   /* 1 = uport->irq currently enabled (balance guard) */
	atomic_t sys_manual_resumed; /* 1 = manually resumed HW in system resume */
	atomic_t flush_buffers;      /* 1 = flush_buffer() cancelled TX, block ISR re-arm */
	struct mutex resource_lock;  /* Serializes SE resource vote with dependent HW access */

	/* Error tracking */
	enum uart_error_code uart_error;
};

static const struct uart_ops qcom_geni_console_pops;
static const struct uart_ops qcom_geni_uart_pops;
static struct uart_driver qcom_geni_console_driver;
static struct uart_driver qcom_geni_uart_driver;

static void __qcom_geni_serial_cancel_tx_cmd(struct uart_port *uport);
static void qcom_geni_serial_cancel_tx_cmd(struct uart_port *uport);
static int qcom_geni_serial_port_setup(struct uart_port *uport);
static void qcom_geni_serial_handle_rx_dma(struct uart_port *uport, bool drop);

static ssize_t uart_log_level_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", uart_log_level);
}

static ssize_t uart_log_level_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val) != 0 || val < LOG_LVL_ERROR || val >= LOG_LVL_MAX)
		return -EINVAL;

	uart_log_level = val;
	return count;
}
static DEVICE_ATTR_RW(uart_log_level);

static ssize_t uart_max_dump_size_show(struct device *dev,
				       struct device_attribute *attr, char *buf)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", port->max_data_dump_size);
}

static ssize_t uart_max_dump_size_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf, size_t count)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);
	int val;

	if (kstrtoint(buf, 10, &val) != 0 || val < 0)
		return -EINVAL;

	port->max_data_dump_size = val;
	return count;
}
static DEVICE_ATTR_RW(uart_max_dump_size);

static ssize_t uart_error_code_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", port->uart_error);
}

static ssize_t uart_error_code_store(struct device *dev,
				     struct device_attribute *attr,
				     const char *buf, size_t count)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);

	/* Allow clearing the error code by writing 0 */
	if (!port->dev_data->console && count > 0 && buf[0] == '0')
		port->uart_error = UART_ERROR_DEFAULT;

	return count;
}
static DEVICE_ATTR_RW(uart_error_code);

static inline struct qcom_geni_serial_port *to_dev_port(struct uart_port *uport)
{
	return container_of(uport, struct qcom_geni_serial_port, uport);
}

/**
 * qcom_geni_update_uart_error_code - Update UART error code
 * @port: Pointer to the serial port
 * @error_code: Error code to set
 *
 * Updates the UART error code for non-console ports. This allows
 * tracking of various error conditions for debugging and diagnostics.
 */
static void qcom_geni_update_uart_error_code(struct qcom_geni_serial_port *port,
					     enum uart_error_code error_code)
{
	if (!port->dev_data->console) {
		port->uart_error = error_code;
		UART_DBG_LOG(LOG_LVL_DEBUG, port->uport.dev,
			     "UART error code updated: %d\n", error_code);
	}
}

static inline bool qcom_geni_serial_port_ready(struct qcom_geni_serial_port *port)
{
	return port->setup && !port->dev_data->console;
}

static inline bool qcom_geni_serial_has_wakeup_irq(struct qcom_geni_serial_port *port)
{
	return qcom_geni_serial_port_ready(port) && port->wakeup_irq > 0;
}

/*
 * True when the SE clocks are guaranteed on, so a register access is safe.
 * The console is never runtime-gated in this driver. For HS-UART the clocks
 * are live when the PM framework reports runtime-active, or when the
 * Client-idle system-resume path manually resumed the HW (sys_manual_resumed)
 * while the framework state is still RPM_SUSPENDED. This mirrors the hw_active
 * predicate used in qcom_geni_serial_shutdown().
 */
static inline bool qcom_geni_serial_hw_active(struct qcom_geni_serial_port *port)
{
	return port->dev_data->console || pm_runtime_active(port->uport.dev) ||
	       atomic_read(&port->sys_manual_resumed);
}

/*
 * uport->irq is enabled/disabled from several independent contexts (startup(),
 * runtime_suspend/resume(), system suspend/resume()). Route every enable and
 * disable through these idempotent helpers so a second enable (or disable)
 * racing in from another context is a no-op.
 */
static void qcom_geni_serial_enable_main_irq(struct uart_port *uport, const char *ctx)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (atomic_cmpxchg(&port->main_irq_enabled, 0, 1) == 0) {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "IRQ enabled (%s)\n", ctx);
		enable_irq(uport->irq);
	}
}

static void qcom_geni_serial_disable_main_irq(struct uart_port *uport, const char *ctx)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (atomic_cmpxchg(&port->main_irq_enabled, 1, 0) == 1) {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "IRQ disabled (%s)\n", ctx);
		disable_irq(uport->irq);
	}
}

static void dump_ipc(struct uart_port *uport, char *prefix,
		     char *string, u64 addr, int size)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	char buf[DATA_BYTES_PER_LINE * 2];
	char data[DATA_BYTES_PER_LINE * 3];
	int len = 0;
	int offset = 0;
	int total_bytes = size;

	/* Only dump data for non-console (DMA mode) */
	if (uart_console(uport))
		return;

	if (!string)
		return;

	spin_lock(&port->data_dump_lock);

	/* Limit dump size if configured; 0 means no limit */
	if (port->max_data_dump_size > 0 && size > port->max_data_dump_size)
		size = port->max_data_dump_size;

	while (size > 0) {
		len = min(size, DATA_BYTES_PER_LINE);
		hex_dump_to_buffer(string + offset, len, DATA_BYTES_PER_LINE, 1, buf,
				   sizeof(buf), false);
		scnprintf(data, sizeof(data), "%s[0x%.10x:%d] : %s", prefix,
			  (unsigned int)(addr + offset), total_bytes, buf);
		geni_trace_log(uport->dev, "serial", "%s", data);
		offset += len;
		size -= len;
	}

	spin_unlock(&port->data_dump_lock);
}

static struct qcom_geni_serial_port qcom_geni_uart_ports[GENI_UART_PORTS] = {
	[0] = {
		.uport = {
			.iotype = UPIO_MEM,
			.ops = &qcom_geni_uart_pops,
			.flags = UPF_BOOT_AUTOCONF,
			.line = 0,
		},
	},
	[1] = {
		.uport = {
			.iotype = UPIO_MEM,
			.ops = &qcom_geni_uart_pops,
			.flags = UPF_BOOT_AUTOCONF,
			.line = 1,
		},
	},
	[2] = {
		.uport = {
			.iotype = UPIO_MEM,
			.ops = &qcom_geni_uart_pops,
			.flags = UPF_BOOT_AUTOCONF,
			.line = 2,
		},
	},
};

static struct qcom_geni_serial_port qcom_geni_console_port = {
	.uport = {
		.iotype = UPIO_MEM,
		.ops = &qcom_geni_console_pops,
		.flags = UPF_BOOT_AUTOCONF,
		.line = 0,
	},
};

static const struct serial_rs485 qcom_geni_rs485_supported = {
	.flags = SER_RS485_ENABLED | SER_RS485_RTS_AFTER_SEND | SER_RS485_RTS_ON_SEND,
};

/**
 * qcom_geni_set_rs485_mode - Set RTS pin state for RS485 mode
 * @uport: UART port
 * @flag: RS485 flag to determine RTS polarity
 *
 * Enables manual RTS control for RS485. Sets RTS to READY or NOT_READY
 * based on the specified flag if RS485 mode is enabled.
 */
static void qcom_geni_set_rs485_mode(struct uart_port *uport, u32 flag)
{
	if (!(uport->rs485.flags & SER_RS485_ENABLED))
		return;

	u32 rfr = UART_MANUAL_RFR_EN;

	if (uport->rs485.flags & flag)
		rfr |= UART_RFR_NOT_READY;
	else
		rfr |= UART_RFR_READY;

	writel(rfr, uport->membase + SE_UART_MANUAL_RFR);
}

static int qcom_geni_serial_request_port(struct uart_port *uport)
{
	struct platform_device *pdev = to_platform_device(uport->dev);
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	uport->membase = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(uport->membase))
		return PTR_ERR(uport->membase);
	port->se.base = uport->membase;
	return 0;
}

static void qcom_geni_serial_config_port(struct uart_port *uport, int cfg_flags)
{
	if (cfg_flags & UART_CONFIG_TYPE) {
		uport->type = PORT_MSM;
		qcom_geni_serial_request_port(uport);
	}
}

static unsigned int qcom_geni_serial_get_mctrl(struct uart_port *uport)
{
	unsigned int mctrl = TIOCM_DSR | TIOCM_CAR;
	u32 geni_ios;
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (uart_console(uport) || !qcom_geni_serial_hw_active(port)) {
		mctrl |= TIOCM_CTS;
	} else {
		geni_ios = readl(uport->membase + SE_GENI_IOS);
		if (!(geni_ios & IO2_DATA_IN)) {
			mctrl |= TIOCM_CTS;
		} else {
			/* CTS is high: remote peer is not ready to receive */
			qcom_geni_update_uart_error_code(port, UART_ERROR_RTS_HIGH);
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "get_mctrl: CTS is high, geni_ios=0x%x\n",  geni_ios);
		}
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "get_mctrl: geni_ios=0x%x, mctrl=0x%x\n", geni_ios, mctrl);
	}

	return mctrl;
}

static void qcom_geni_serial_set_mctrl(struct uart_port *uport,
							unsigned int mctrl)
{
	u32 uart_manual_rfr = 0;
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (uart_console(uport))
		return;

	if (mctrl & TIOCM_LOOP)
		port->loopback = RX_TX_CTS_RTS_SORTED;

	/*
	 * Reachable from the close path (tty_port_close_start lowers DTR/RTS)
	 * which can run while the client has gated the SE clocks via runtime PM.
	 * runtime_suspend() already releases the manual RFR before gating, and
	 * runtime_resume()/startup() restore flow control, so skip the register
	 * write when the HW is not clocked to avoid a synchronous external abort.
	 */
	if (!qcom_geni_serial_hw_active(port))
		return;

	if (!(mctrl & TIOCM_RTS) && !uport->suspended)
		uart_manual_rfr = UART_MANUAL_RFR_EN | UART_RFR_NOT_READY;
	writel(uart_manual_rfr, uport->membase + SE_UART_MANUAL_RFR);
	if (uart_manual_rfr)
		qcom_geni_update_uart_error_code(port, UART_ERROR_FLOW_OFF);
	else if (port->uart_error == UART_ERROR_FLOW_OFF)
		qcom_geni_update_uart_error_code(port, UART_ERROR_DEFAULT);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "set_mctrl: mctrl=0x%x, manual_rfr=0x%x, rts=%s, suspended=%d\n",
		     mctrl, uart_manual_rfr, (mctrl & TIOCM_RTS) ? "ON" : "OFF", uport->suspended);
}

static const char *qcom_geni_serial_get_type(struct uart_port *uport)
{
	return "MSM";
}

static struct qcom_geni_serial_port *get_port_from_line(int line, bool console)
{
	struct qcom_geni_serial_port *port;
	int nr_ports = console ? GENI_UART_CONS_PORTS : GENI_UART_PORTS;

	if (console) {
		if (line < 0 || line >= nr_ports)
			return ERR_PTR(-ENXIO);

		port = &qcom_geni_console_port;
	} else {
		int max_alias_num = of_alias_get_highest_id("serial");

		if (line < 0 || line >= nr_ports)
			line = ida_alloc_range(&port_ida, max_alias_num + 1, nr_ports, GFP_KERNEL);
		else
			line = ida_alloc_range(&port_ida, line, nr_ports, GFP_KERNEL);

		if (line < 0)
			return ERR_PTR(-ENXIO);

		port = &qcom_geni_uart_ports[line];
	}

	return port;
}

static bool qcom_geni_serial_main_active(struct uart_port *uport)
{
	return readl(uport->membase + SE_GENI_STATUS) & M_GENI_CMD_ACTIVE;
}

static bool qcom_geni_serial_secondary_active(struct uart_port *uport)
{
	return readl(uport->membase + SE_GENI_STATUS) & S_GENI_CMD_ACTIVE;
}

static bool qcom_geni_serial_poll_bitfield(struct uart_port *uport,
					   unsigned int offset, u32 field, u32 val)
{
	u32 reg;
	struct qcom_geni_serial_port *port;
	unsigned long timeout_us = 20000;
	struct qcom_geni_private_data *private_data = uport->private_data;

	if (private_data->drv) {
		port = to_dev_port(uport);
		if (port->poll_timeout_us)
			timeout_us = port->poll_timeout_us;
	}

	/*
	 * Use custom implementation instead of readl_poll_atomic since ktimer
	 * is not ready at the time of early console.
	 */
	timeout_us = DIV_ROUND_UP(timeout_us, 10) * 10;
	while (timeout_us) {
		reg = readl(uport->membase + offset);
		if ((reg & field) == val)
			return true;
		udelay(10);
		timeout_us -= 10;
	}
	return false;
}

static bool qcom_geni_serial_poll_bit(struct uart_port *uport,
				      unsigned int offset, u32 field, bool set)
{
	return qcom_geni_serial_poll_bitfield(uport, offset, field, set ? field : 0);
}

static void qcom_geni_serial_setup_tx(struct uart_port *uport, u32 xmit_size)
{
	u32 m_cmd;

	writel(xmit_size, uport->membase + SE_UART_TX_TRANS_LEN);
	m_cmd = UART_START_TX << M_OPCODE_SHFT;
	writel(m_cmd, uport->membase + SE_GENI_M_CMD0);
}

static void qcom_geni_serial_poll_tx_done(struct uart_port *uport)
{
	int done;

	done = qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
						M_CMD_DONE_EN, true);
	if (!done) {
		writel(M_GENI_CMD_ABORT, uport->membase +
						SE_GENI_M_CMD_CTRL_REG);
		qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
							M_CMD_ABORT_EN, true);
		writel(M_CMD_ABORT_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
	}
}

static bool qcom_geni_serial_abort_rx(struct uart_port *uport)
{
	u32 irq_clear = S_CMD_DONE_EN | S_CMD_ABORT_EN;
	bool done;

	writel(S_GENI_CMD_ABORT, uport->membase + SE_GENI_S_CMD_CTRL_REG);
	done = qcom_geni_serial_poll_bit(uport, SE_GENI_S_CMD_CTRL_REG,
					S_GENI_CMD_ABORT, false);
	writel(irq_clear, uport->membase + SE_GENI_S_IRQ_CLEAR);
	writel(FORCE_DEFAULT, uport->membase + GENI_FORCE_DEFAULT_REG);

	return done;
}

#ifdef CONFIG_CONSOLE_POLL
static int qcom_geni_serial_get_char(struct uart_port *uport)
{
	struct qcom_geni_private_data *private_data = uport->private_data;
	u32 status;
	u32 word_cnt;
	int ret;

	if (!private_data->poll_cached_bytes_cnt) {
		status = readl(uport->membase + SE_GENI_M_IRQ_STATUS);
		writel(status, uport->membase + SE_GENI_M_IRQ_CLEAR);

		status = readl(uport->membase + SE_GENI_S_IRQ_STATUS);
		writel(status, uport->membase + SE_GENI_S_IRQ_CLEAR);

		status = readl(uport->membase + SE_GENI_RX_FIFO_STATUS);
		word_cnt = status & RX_FIFO_WC_MSK;
		if (!word_cnt)
			return NO_POLL_CHAR;

		if (word_cnt == 1 && (status & RX_LAST))
			/*
			 * NOTE: If RX_LAST_BYTE_VALID is 0 it needs to be
			 * treated as if it was BYTES_PER_FIFO_WORD.
			 */
			private_data->poll_cached_bytes_cnt =
				(status & RX_LAST_BYTE_VALID_MSK) >>
				RX_LAST_BYTE_VALID_SHFT;

		if (private_data->poll_cached_bytes_cnt == 0)
			private_data->poll_cached_bytes_cnt = BYTES_PER_FIFO_WORD;

		private_data->poll_cached_bytes =
			readl(uport->membase + SE_GENI_RX_FIFOn);
	}

	private_data->poll_cached_bytes_cnt--;
	ret = private_data->poll_cached_bytes & 0xff;
	private_data->poll_cached_bytes >>= 8;

	return ret;
}

static void qcom_geni_serial_poll_put_char(struct uart_port *uport,
							unsigned char c)
{
	if (qcom_geni_serial_main_active(uport)) {
		qcom_geni_serial_poll_tx_done(uport);
		__qcom_geni_serial_cancel_tx_cmd(uport);
	}

	writel(M_CMD_DONE_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
	qcom_geni_serial_setup_tx(uport, 1);
	writel(c, uport->membase + SE_GENI_TX_FIFOn);
	qcom_geni_serial_poll_tx_done(uport);
}

static int qcom_geni_serial_poll_init(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	int ret;

	if (!port->setup) {
		ret = qcom_geni_serial_port_setup(uport);
		if (ret)
			return ret;
	}

	if (!qcom_geni_serial_secondary_active(uport))
		geni_se_setup_s_cmd(&port->se, UART_START_READ, 0);

	return 0;
}
#endif

#ifdef CONFIG_SERIAL_QCOM_GENI_CONSOLE
static void qcom_geni_serial_drain_fifo(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	qcom_geni_serial_poll_bitfield(uport, SE_GENI_M_GP_LENGTH, GP_LENGTH,
			port->tx_queued);
}

static void qcom_geni_serial_wr_char(struct uart_port *uport, unsigned char ch)
{
	struct qcom_geni_private_data *private_data = uport->private_data;

	private_data->write_cached_bytes =
		(private_data->write_cached_bytes >> 8) | (ch << 24);
	private_data->write_cached_bytes_cnt++;

	if (private_data->write_cached_bytes_cnt == BYTES_PER_FIFO_WORD) {
		writel(private_data->write_cached_bytes,
		       uport->membase + SE_GENI_TX_FIFOn);
		private_data->write_cached_bytes_cnt = 0;
	}
}

static void
__qcom_geni_serial_console_write(struct uart_port *uport, const char *s,
				 unsigned int count)
{
	struct qcom_geni_private_data *private_data = uport->private_data;

	int i;
	u32 bytes_to_send = count;

	for (i = 0; i < count; i++) {
		/*
		 * uart_console_write() adds a carriage return for each newline.
		 * Account for additional bytes to be written.
		 */
		if (s[i] == '\n')
			bytes_to_send++;
	}

	writel(DEF_TX_WM, uport->membase + SE_GENI_TX_WATERMARK_REG);
	writel(M_CMD_DONE_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
	qcom_geni_serial_setup_tx(uport, bytes_to_send);
	for (i = 0; i < count; ) {
		size_t chars_to_write = 0;
		size_t avail = DEF_FIFO_DEPTH_WORDS - DEF_TX_WM;

		/*
		 * If the WM bit never set, then the Tx state machine is not
		 * in a valid state, so break, cancel/abort any existing
		 * command. Unfortunately the current data being written is
		 * missed.
		 */
		if (!qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
						M_TX_FIFO_WATERMARK_EN, true))
			break;
		chars_to_write = min_t(size_t, count - i, avail / 2);
		uart_console_write(uport, s + i, chars_to_write,
						qcom_geni_serial_wr_char);
		writel(M_TX_FIFO_WATERMARK_EN, uport->membase +
							SE_GENI_M_IRQ_CLEAR);
		i += chars_to_write;
	}

	if (private_data->write_cached_bytes_cnt) {
		private_data->write_cached_bytes >>= BITS_PER_BYTE *
			(BYTES_PER_FIFO_WORD - private_data->write_cached_bytes_cnt);
		writel(private_data->write_cached_bytes,
		       uport->membase + SE_GENI_TX_FIFOn);
		private_data->write_cached_bytes_cnt = 0;
	}

	qcom_geni_serial_poll_tx_done(uport);
}

static void qcom_geni_serial_console_write(struct console *co, const char *s,
			      unsigned int count)
{
	struct uart_port *uport;
	struct qcom_geni_serial_port *port;
	u32 m_irq_en, s_irq_en;
	bool locked = true;
	unsigned long flags;

	WARN_ON(co->index < 0 || co->index >= GENI_UART_CONS_PORTS);

	port = get_port_from_line(co->index, true);
	if (IS_ERR(port))
		return;

	uport = &port->uport;
	if (oops_in_progress)
		locked = uart_port_trylock_irqsave(uport, &flags);
	else
		uart_port_lock_irqsave(uport, &flags);

	m_irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
	s_irq_en = readl(uport->membase + SE_GENI_S_IRQ_EN);
	writel(0, uport->membase + SE_GENI_M_IRQ_EN);
	writel(0, uport->membase + SE_GENI_S_IRQ_EN);

	if (qcom_geni_serial_main_active(uport)) {
		/* Wait for completion or drain FIFO */
		if (!locked || port->tx_remaining == 0)
			qcom_geni_serial_poll_tx_done(uport);
		else
			qcom_geni_serial_drain_fifo(uport);

		qcom_geni_serial_cancel_tx_cmd(uport);
	}

	__qcom_geni_serial_console_write(uport, s, count);

	writel(m_irq_en, uport->membase + SE_GENI_M_IRQ_EN);
	writel(s_irq_en, uport->membase + SE_GENI_S_IRQ_EN);

	if (locked)
		uart_port_unlock_irqrestore(uport, flags);
}

static void handle_rx_console(struct uart_port *uport, u32 bytes, bool drop)
{
	u32 i;
	unsigned char buf[sizeof(u32)];
	struct tty_port *tport;
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	tport = &uport->state->port;
	for (i = 0; i < bytes; ) {
		int c;
		int chunk = min_t(int, bytes - i, BYTES_PER_FIFO_WORD);

		ioread32_rep(uport->membase + SE_GENI_RX_FIFOn, buf, 1);
		i += chunk;
		if (drop)
			continue;

		for (c = 0; c < chunk; c++) {
			int sysrq;

			uport->icount.rx++;
			if (port->brk && buf[c] == 0) {
				port->brk = false;
				if (uart_handle_break(uport))
					continue;
			}

			sysrq = uart_prepare_sysrq_char(uport, buf[c]);

			if (!sysrq)
				tty_insert_flip_char(tport, buf[c], TTY_NORMAL);
		}
	}
	if (!drop)
		tty_flip_buffer_push(tport);
}
#else
static void handle_rx_console(struct uart_port *uport, u32 bytes, bool drop)
{

}
#endif /* CONFIG_SERIAL_QCOM_GENI_CONSOLE */

static void handle_rx_uart(struct uart_port *uport, u32 bytes)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	struct tty_port *tport = &uport->state->port;
	int ret;

	ret = tty_insert_flip_string(tport, port->rx_buf, bytes);
	if (ret != bytes) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_RX_TTY_INSERT_FAIL);
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "failed to push data (%d < %u)\n",
			     ret, bytes);
	}
	uport->icount.rx += ret;
	tty_flip_buffer_push(tport);

	/* Log RX data for debugging */
	dump_ipc(uport, "DMA Rx", (char *)port->rx_buf, 0, ret);
}

static unsigned int qcom_geni_serial_tx_empty(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	/*
	 * The serial core calls tx_empty() from the close path
	 * (uart_wait_until_sent()) before ->shutdown() runs. With sysfs-driven
	 * runtime PM the client may have gated the SE clocks (echo auto) while
	 * the port is still open, so reading SE_GENI_TX_FIFO_STATUS here would
	 * fault with a synchronous external abort. runtime_suspend() drains and
	 * stops TX before gating clocks, so a suspended SE is by definition empty.
	 */
	if (!qcom_geni_serial_hw_active(port))
		return TIOCSER_TEMT;

	return !readl(uport->membase + SE_GENI_TX_FIFO_STATUS);
}

/**
 * qcom_geni_serial_dump_regs - Dump GENI SE UART registers for TX diagnosis
 * @uport: UART port
 * @context: label string identifying the call site (e.g. "tx_start", "tx_done")
 *
 * Reads and logs all GENI SE, DMA, and UART configuration registers relevant
 * to TX DMA operation. NOTE: the dump only fires while pm_runtime_active()
 * is true; the runtime_suspend/runtime_resume call sites below are no-ops
 * under the current guard (status is RPM_SUSPENDING/RPM_RESUMING there, not
 * RPM_ACTIVE) and do not currently capture post suspend/resume state.
 * Only active for non-console (DMA mode) ports.
 */
static void qcom_geni_serial_dump_regs(struct uart_port *uport, const char *context)
{
	void __iomem *base = uport->membase;
	u32 m_cmd0, m_irq_status, s_cmd0, s_irq_status, geni_status;
	u32 geni_ios, dma_tx_irq, dma_rx_irq, rx_fifo_status;
	u32 tx_fifo_status, m_cmd_ctrl, se_dma_tx_len, se_dma_tx_len_in;
	u32 se_dma_rx_len, se_dma_rx_len_in, geni_m_irq_en, geni_s_irq_en;
	u32 geni_dma_tx_irq_en, geni_dma_rx_irq_en, ser_m_clk_cfg, ser_s_clk_cfg;
	u32 dma_mode_en, se_dma_dbg, tx_trans_cfg, manual_rfr;
	u32 dma_tx_ptr_l, dma_tx_ptr_h, dma_tx_attr, dma_rx_ptr_l;
	u32 dma_rx_ptr_h, dma_rx_attr, m_gp_length, s_gp_length;
	u32 geni_clk_ctrl, fifo_if_disable, m_cmd_err, m_fw_err;
	u32 loopback_cfg, io_macro_ctrl, rx_trans_cfg, tx_word_len;
	u32 stop_bit_len, tx_trans_len, rx_word_len, rx_stale_cnt;
	u32 tx_parity_cfg, rx_parity_cfg, tx_watermark, rx_watermark;
	u32 rx_watermark_rfr, se_geni_general_cfg, dma_tx_max_burst;
	u32 dma_rx_max_burst, dma_if_en, se_irq_en;

	if (uart_console(uport) || !pm_runtime_active(uport->dev))
		return;

	m_cmd0             = readl(base + SE_GENI_M_CMD0);
	m_irq_status       = readl(base + SE_GENI_M_IRQ_STATUS);
	s_cmd0             = readl(base + SE_GENI_S_CMD0);
	s_irq_status       = readl(base + SE_GENI_S_IRQ_STATUS);
	geni_status        = readl(base + SE_GENI_STATUS);
	geni_ios           = readl(base + SE_GENI_IOS);
	dma_tx_irq         = readl(base + SE_DMA_TX_IRQ_STAT);
	dma_rx_irq         = readl(base + SE_DMA_RX_IRQ_STAT);
	rx_fifo_status     = readl(base + SE_GENI_RX_FIFO_STATUS);
	tx_fifo_status     = readl(base + SE_GENI_TX_FIFO_STATUS);
	se_dma_dbg         = readl(base + SE_DMA_DEBUG_REG0);
	m_cmd_ctrl         = readl(base + SE_GENI_M_CMD_CTRL_REG);
	se_dma_tx_len      = readl(base + SE_DMA_TX_LEN);
	se_dma_tx_len_in   = readl(base + SE_DMA_TX_LEN_IN);
	se_dma_rx_len      = readl(base + SE_DMA_RX_LEN);
	se_dma_rx_len_in   = readl(base + SE_DMA_RX_LEN_IN);
	geni_m_irq_en      = readl(base + SE_GENI_M_IRQ_EN);
	geni_s_irq_en      = readl(base + SE_GENI_S_IRQ_EN);
	geni_dma_tx_irq_en = readl(base + SE_DMA_TX_IRQ_EN);
	geni_dma_rx_irq_en = readl(base + SE_DMA_RX_IRQ_EN);
	ser_m_clk_cfg      = readl(base + GENI_SER_M_CLK_CFG);
	ser_s_clk_cfg      = readl(base + GENI_SER_S_CLK_CFG);
	dma_mode_en        = readl(base + SE_GENI_DMA_MODE_EN);
	tx_trans_cfg       = readl(base + SE_UART_TX_TRANS_CFG);
	manual_rfr         = readl(base + SE_UART_MANUAL_RFR);
	dma_tx_ptr_l       = readl(base + SE_DMA_TX_PTR_L);
	dma_tx_ptr_h       = readl(base + SE_DMA_TX_PTR_H);
	dma_tx_attr        = readl(base + SE_DMA_TX_ATTR);
	dma_rx_ptr_l       = readl(base + SE_DMA_RX_PTR_L);
	dma_rx_ptr_h       = readl(base + SE_DMA_RX_PTR_H);
	dma_rx_attr        = readl(base + SE_DMA_RX_ATTR);
	m_gp_length        = readl(base + SE_GENI_M_GP_LENGTH);
	s_gp_length        = readl(base + SE_GENI_S_GP_LENGTH);
	geni_clk_ctrl      = readl(base + GENI_CLK_CTRL_RO);
	fifo_if_disable    = readl(base + GENI_IF_DISABLE_RO);
	m_cmd_err          = readl(base + M_CMD_ERR_STATUS);
	m_fw_err           = readl(base + M_FW_ERR_STATUS);
	loopback_cfg       = readl(base + SE_UART_LOOPBACK_CFG);
	io_macro_ctrl      = readl(base + SE_UART_IO_MACRO_CTRL);
	rx_trans_cfg       = readl(base + SE_UART_RX_TRANS_CFG);
	tx_word_len        = readl(base + SE_UART_TX_WORD_LEN);
	stop_bit_len       = readl(base + SE_UART_TX_STOP_BIT_LEN);
	tx_trans_len       = readl(base + SE_UART_TX_TRANS_LEN);
	rx_word_len        = readl(base + SE_UART_RX_WORD_LEN);
	rx_stale_cnt       = readl(base + SE_UART_RX_STALE_CNT);
	tx_parity_cfg      = readl(base + SE_UART_TX_PARITY_CFG);
	rx_parity_cfg      = readl(base + SE_UART_RX_PARITY_CFG);
	tx_watermark       = readl(base + SE_GENI_TX_WATERMARK_REG);
	rx_watermark       = readl(base + SE_GENI_RX_WATERMARK_REG);
	rx_watermark_rfr   = readl(base + SE_GENI_RX_RFR_WATERMARK_REG);
	se_geni_general_cfg = readl(base + SE_GENI_GENERAL_CFG);
	dma_tx_max_burst   = readl(base + SE_DMA_TX_MAX_BURST);
	dma_rx_max_burst   = readl(base + SE_DMA_RX_MAX_BURST);
	dma_if_en          = readl(base + SE_DMA_IF_EN);
	se_irq_en          = readl(base + SE_IRQ_EN);

	UART_DBG_LOG(LOG_LVL_INFO, uport->dev,
		     "DUMP[%s]: m_cmd0=0x%x s_cmd0=0x%x geni_status=0x%x geni_ios=0x%x\n",
		     context, m_cmd0, s_cmd0, geni_status, geni_ios);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: m_irq_sts=0x%x s_irq_sts=0x%x m_irq_en=0x%x s_irq_en=0x%x\n",
		     context, m_irq_status, s_irq_status, geni_m_irq_en, geni_s_irq_en);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: dma_tx_irq=0x%x dma_rx_irq=0x%x dma_tx_irq_en=0x%x dma_rx_irq_en=0x%x\n",
		     context, dma_tx_irq, dma_rx_irq, geni_dma_tx_irq_en, geni_dma_rx_irq_en);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: dma_tx_len=0x%x dma_tx_len_in=0x%x dma_rx_len=0x%x dma_rx_len_in=0x%x\n",
		     context, se_dma_tx_len, se_dma_tx_len_in, se_dma_rx_len, se_dma_rx_len_in);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: dma_tx_ptr=0x%x:0x%x dma_tx_attr=0x%x dma_rx_ptr=0x%x:0x%x dma_rx_attr=0x%x\n",
		     context, dma_tx_ptr_h, dma_tx_ptr_l, dma_tx_attr,
		     dma_rx_ptr_h, dma_rx_ptr_l, dma_rx_attr);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: m_cmd_ctrl=0x%x dma_mode_en=0x%x se_dma_dbg=0x%x\n",
		     context, m_cmd_ctrl, dma_mode_en, se_dma_dbg);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: ser_m_clk=0x%x ser_s_clk=0x%x tx_trans_cfg=0x%x manual_rfr=0x%x\n",
		     context, ser_m_clk_cfg, ser_s_clk_cfg, tx_trans_cfg, manual_rfr);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: tx_fifo_sts=0x%x rx_fifo_sts=0x%x m_gp_len=0x%x s_gp_len=0x%x\n",
		     context, tx_fifo_status, rx_fifo_status, m_gp_length, s_gp_length);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: clk_ctrl_ro=0x%x fifo_if_dis=0x%x m_cmd_err=0x%x m_fw_err=0x%x\n",
		     context, geni_clk_ctrl, fifo_if_disable, m_cmd_err, m_fw_err);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: loopback=0x%x io_macro=0x%x rx_trans_cfg=0x%x tx_word_len=0x%x\n",
		     context, loopback_cfg, io_macro_ctrl, rx_trans_cfg, tx_word_len);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: stop_bit=0x%x tx_trans_len=0x%x rx_word_len=0x%x rx_stale=0x%x\n",
		     context, stop_bit_len, tx_trans_len, rx_word_len, rx_stale_cnt);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: tx_parity=0x%x rx_parity=0x%x tx_wm=0x%x rx_wm=0x%x\n",
		     context, tx_parity_cfg, rx_parity_cfg, tx_watermark, rx_watermark);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: rx_rfr_wm=0x%x general_cfg=0x%x dma_tx_max_burst=0x%x\n",
		     context, rx_watermark_rfr, se_geni_general_cfg, dma_tx_max_burst);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "DUMP[%s]: dma_rx_max_burst=0x%x dma_if_en=0x%x se_irq_en=0x%x\n",
		     context, dma_rx_max_burst, dma_if_en, se_irq_en);
}

static void __qcom_geni_serial_stop_tx_dma(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	bool done;

	if (!qcom_geni_serial_main_active(uport))
		return;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Stopping TX DMA\n");

	if (port->tx_dma_addr) {
		geni_se_tx_dma_unprep(&port->se, port->tx_dma_addr,
				      port->tx_remaining);
		port->tx_dma_addr = 0;
		port->tx_remaining = 0;
	}

	geni_se_cancel_m_cmd(&port->se);

	done = qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
					 M_CMD_CANCEL_EN, true);
	if (!done) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_TX_CANCEL_FAIL);
		geni_se_abort_m_cmd(&port->se);
		done = qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
						 M_CMD_ABORT_EN, true);
		if (!done) {
			qcom_geni_update_uart_error_code(port, UART_ERROR_TX_ABORT_FAIL);
			dev_err_ratelimited(uport->dev, "M_CMD_ABORT_EN not set");
		}
		writel(M_CMD_ABORT_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
	}

	writel(M_CMD_CANCEL_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
}

/*
 * .stop_tx ops entry. The serial core can call this from uart_stop()
 * (userspace flow-control / Ctrl-S) with no runtime-PM resume, so it may run
 * while the client has gated the SE clocks (echo auto) on an open port. Skip
 * the SE access when not clocked to avoid a synchronous external abort; a
 * suspended SE has already stopped TX. Internal PM/lifecycle callers invoke
 * __qcom_geni_serial_stop_tx_dma() directly, where clocks are known to be on.
 */
static void qcom_geni_serial_stop_tx_dma(struct uart_port *uport)
{
	if (!qcom_geni_serial_hw_active(to_dev_port(uport)))
		return;

	__qcom_geni_serial_stop_tx_dma(uport);
}

static void qcom_geni_serial_start_tx_dma(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	struct tty_port *tport = &uport->state->port;
	unsigned int xmit_size;
	u8 *tail;
	int ret;
	u32 geni_ios;

	/*
	 * New data supersedes a stale flush_buffer() request. Only meaningful
	 * here (the .start_tx entry point) -- the internal re-arm call from
	 * qcom_geni_serial_handle_tx_dma() already checked the flag is clear.
	 */
	atomic_set(&port->flush_buffers, 0);

	if (port->tx_dma_addr) {
		port->tx_stuck_count++;
		if (port->tx_stuck_count == 1 || (port->tx_stuck_count % 20) == 0)
			qcom_geni_serial_dump_regs(uport, "tx_stuck");
		return;
	}

	if (kfifo_is_empty(&tport->xmit_fifo))
		return;

	xmit_size = kfifo_out_linear_ptr(&tport->xmit_fifo, &tail,
			UART_XMIT_SIZE);

	geni_ios = readl(uport->membase + SE_GENI_IOS);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "start_tx_dma: size=%u, geni_ios=0x%x, cts=%s, cts_count=%u\n",
		     xmit_size, geni_ios, (geni_ios & IO2_DATA_IN) ? "High" : "Low",
		     uport->icount.cts);

	/* Log TX data for debugging */
	dump_ipc(uport, "DMA Tx", (char *)tail, 0, xmit_size);

	qcom_geni_set_rs485_mode(uport, SER_RS485_RTS_ON_SEND);

	qcom_geni_serial_setup_tx(uport, xmit_size);

	ret = geni_se_tx_dma_prep(&port->se, tail, xmit_size, &port->tx_dma_addr);
	if (ret) {
		port->tx_dma_addr = 0;
		qcom_geni_update_uart_error_code(port, UART_ERROR_TX_DMA_MAP_FAIL);
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "unable to start TX SE DMA: %d\n", ret);
		__qcom_geni_serial_stop_tx_dma(uport);
		return;
	}

	port->tx_remaining = xmit_size;
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "TX DMA started - size=%u, dma_addr=0x%llx\n",
		     xmit_size, (unsigned long long)port->tx_dma_addr);
}

static void qcom_geni_serial_start_tx_fifo(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	unsigned char c;
	u32 irq_en;

	atomic_set(&port->flush_buffers, 0);

	/*
	 * Start a new transfer in case the previous command was cancelled and
	 * left data in the FIFO which may prevent the watermark interrupt
	 * from triggering. Note that the stale data is discarded.
	 */
	if (!qcom_geni_serial_main_active(uport) &&
	    !qcom_geni_serial_tx_empty(uport)) {
		if (uart_fifo_out(uport, &c, 1) == 1) {
			writel(M_CMD_DONE_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
			qcom_geni_serial_setup_tx(uport, 1);
			writel(c, uport->membase + SE_GENI_TX_FIFOn);
		}
	}

	irq_en = readl(uport->membase +	SE_GENI_M_IRQ_EN);
	irq_en |= M_TX_FIFO_WATERMARK_EN | M_CMD_DONE_EN;
	writel(DEF_TX_WM, uport->membase + SE_GENI_TX_WATERMARK_REG);
	writel(irq_en, uport->membase +	SE_GENI_M_IRQ_EN);
}

static void qcom_geni_serial_stop_tx_fifo(struct uart_port *uport)
{
	u32 irq_en;

	irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
	irq_en &= ~(M_CMD_DONE_EN | M_TX_FIFO_WATERMARK_EN);
	writel(0, uport->membase + SE_GENI_TX_WATERMARK_REG);
	writel(irq_en, uport->membase + SE_GENI_M_IRQ_EN);
}

static void __qcom_geni_serial_cancel_tx_cmd(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	geni_se_cancel_m_cmd(&port->se);
	if (!qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
						M_CMD_CANCEL_EN, true)) {
		geni_se_abort_m_cmd(&port->se);
		qcom_geni_serial_poll_bit(uport, SE_GENI_M_IRQ_STATUS,
						M_CMD_ABORT_EN, true);
		writel(M_CMD_ABORT_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
	}
	writel(M_CMD_CANCEL_EN, uport->membase + SE_GENI_M_IRQ_CLEAR);
}

static void qcom_geni_serial_cancel_tx_cmd(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (!qcom_geni_serial_main_active(uport))
		return;

	__qcom_geni_serial_cancel_tx_cmd(uport);

	port->tx_remaining = 0;
	port->tx_queued = 0;
}

static void qcom_geni_serial_handle_rx_fifo(struct uart_port *uport, bool drop)
{
	u32 status;
	u32 word_cnt;
	u32 last_word_byte_cnt;
	u32 last_word_partial;
	u32 total_bytes;

	status = readl(uport->membase +	SE_GENI_RX_FIFO_STATUS);
	word_cnt = status & RX_FIFO_WC_MSK;
	last_word_partial = status & RX_LAST;
	last_word_byte_cnt = (status & RX_LAST_BYTE_VALID_MSK) >>
						RX_LAST_BYTE_VALID_SHFT;

	if (!word_cnt)
		return;
	total_bytes = BYTES_PER_FIFO_WORD * (word_cnt - 1);
	if (last_word_partial && last_word_byte_cnt)
		total_bytes += last_word_byte_cnt;
	else
		total_bytes += BYTES_PER_FIFO_WORD;
	handle_rx_console(uport, total_bytes, drop);
}

static void qcom_geni_serial_stop_rx_fifo(struct uart_port *uport)
{
	u32 irq_en;
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	u32 s_irq_status;

	irq_en = readl(uport->membase + SE_GENI_S_IRQ_EN);
	irq_en &= ~(S_RX_FIFO_WATERMARK_EN | S_RX_FIFO_LAST_EN);
	writel(irq_en, uport->membase + SE_GENI_S_IRQ_EN);

	irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
	irq_en &= ~(M_RX_FIFO_WATERMARK_EN | M_RX_FIFO_LAST_EN);
	writel(irq_en, uport->membase + SE_GENI_M_IRQ_EN);

	if (!qcom_geni_serial_secondary_active(uport))
		return;

	geni_se_cancel_s_cmd(&port->se);
	qcom_geni_serial_poll_bit(uport, SE_GENI_S_IRQ_STATUS,
					S_CMD_CANCEL_EN, true);
	/*
	 * If timeout occurs secondary engine remains active
	 * and Abort sequence is executed.
	 */
	s_irq_status = readl(uport->membase + SE_GENI_S_IRQ_STATUS);
	/* Flush the Rx buffer */
	if (s_irq_status & S_RX_FIFO_LAST_EN)
		qcom_geni_serial_handle_rx_fifo(uport, true);
	writel(s_irq_status, uport->membase + SE_GENI_S_IRQ_CLEAR);

	if (qcom_geni_serial_secondary_active(uport))
		qcom_geni_serial_abort_rx(uport);
}

static void qcom_geni_serial_start_rx_fifo(struct uart_port *uport)
{
	u32 irq_en;
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (qcom_geni_serial_secondary_active(uport))
		qcom_geni_serial_stop_rx_fifo(uport);

	geni_se_setup_s_cmd(&port->se, UART_START_READ, 0);

	irq_en = readl(uport->membase + SE_GENI_S_IRQ_EN);
	irq_en |= S_RX_FIFO_WATERMARK_EN | S_RX_FIFO_LAST_EN;
	writel(irq_en, uport->membase + SE_GENI_S_IRQ_EN);

	irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
	irq_en |= M_RX_FIFO_WATERMARK_EN | M_RX_FIFO_LAST_EN;
	writel(irq_en, uport->membase + SE_GENI_M_IRQ_EN);
}

static bool qcom_geni_serial_check_transfers_inflight(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	struct tty_port *tport = &uport->state->port;
	bool tx_active = qcom_geni_serial_main_active(uport) || port->tx_dma_addr;
	bool rx_active = readl(uport->membase + SE_DMA_RX_LEN_IN) != 0;
	bool tx_pending = !kfifo_is_empty(&tport->xmit_fifo);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Inflight: tx_active=%d rx_active=%d tx_pending=%d\n",
		      tx_active, rx_active, tx_pending);

	return tx_active || rx_active || !kfifo_is_empty(&tport->xmit_fifo);
}

static int qcom_geni_serial_wait_for_transfers_inflight(struct uart_port *uport)
{
	int iter = 0;

	while (iter < WAIT_XFER_MAX_ITER) {
		if (!qcom_geni_serial_check_transfers_inflight(uport))
			break;
		usleep_range(WAIT_XFER_MIN_TIMEOUT_US, WAIT_XFER_MAX_TIMEOUT_US);
		iter++;
	}

	if (qcom_geni_serial_check_transfers_inflight(uport)) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
			     "wait_for_transfers_inflight geni_status=0x%x\n",
			     readl(uport->membase + SE_GENI_STATUS));
		return -EBUSY;
	}

	return 0;
}

static void __qcom_geni_serial_stop_rx_dma(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	bool done;
	u32 stale_delay;
	u32 dma_rx_status, s_irq_status;
	u32 status;
	int ret;

	if (!qcom_geni_serial_secondary_active(uport))
		return;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Stopping RX DMA\n");

	if (!uart_console(uport) && port->cur_baud) {
		/*
		 * Wait for the stale timeout to happen if there is any data
		 * pending in the rx fifo.
		 * Have a safety factor of 2 to include the interrupt and
		 * system latencies, add 500usec delay for interrupt latency
		 * or system delay.
		 * This will help to handle incoming rx data in stop_rx for
		 * interrupt latency or system delay cases.
		 */
		stale_delay = (STALE_COUNT * SEC_TO_USEC) / port->cur_baud;
		stale_delay = (2 * stale_delay) + SYSTEM_DELAY;
		if (stale_delay > STALE_DELAY_MAX)
			stale_delay = STALE_DELAY_MAX;
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "stale_delay = %d usecs\n", stale_delay);

		ret = readl_poll_timeout_atomic(
				uport->membase + SE_DMA_RX_IRQ_STAT,
				status, status & RX_DMA_DONE, 10, stale_delay);
		if (ret)
			UART_WARN_LOG(LOG_LVL_INFO, uport->dev,
				      "Timed out waiting for RX DMA completion: %#x\n", status);
		/*
		 * The transfer is completed at HW level and the completion
		 * interrupt is delayed. So process the transfer completion
		 * before issuing the cancel command to resolve the race
		 * btw cancel RX and completion interrupt.
		 */
		dma_rx_status = readl(uport->membase + SE_DMA_RX_IRQ_STAT);
		if (dma_rx_status & (RX_DMA_DONE | RX_EOT)) {
			s_irq_status = readl(uport->membase + SE_GENI_S_IRQ_STATUS);
			writel(s_irq_status, uport->membase + SE_GENI_S_IRQ_CLEAR);
			qcom_geni_serial_dump_regs(uport, "stop_rx_dma");
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Interrupt delay\n");
			qcom_geni_serial_handle_rx_dma(uport, true);
			/*
			 * handle_rx_dma() re-arms RX DMA for the next transfer,
			 * but this path is stopping RX, so tear it back down.
			 */
			if (port->rx_dma_addr) {
				geni_se_rx_dma_unprep(&port->se, port->rx_dma_addr,
						      DMA_RX_BUF_SIZE);
				port->rx_dma_addr = 0;
			}
		}
	}

	geni_se_cancel_s_cmd(&port->se);
	done = qcom_geni_serial_poll_bit(uport, SE_DMA_RX_IRQ_STAT,
			RX_EOT, true);
	if (done) {
		writel(RX_EOT | RX_DMA_DONE,
				uport->membase + SE_DMA_RX_IRQ_CLR);
	} else {
		qcom_geni_update_uart_error_code(port, UART_ERROR_RX_CANCEL_FAIL);
		if (!qcom_geni_serial_abort_rx(uport))
			qcom_geni_update_uart_error_code(port, UART_ERROR_RX_ABORT_FAIL);

		writel(1, uport->membase + SE_DMA_RX_FSM_RST);
		done = qcom_geni_serial_poll_bit(uport, SE_DMA_RX_IRQ_STAT, RX_RESET_DONE, true);
		if (!done) {
			qcom_geni_update_uart_error_code(port, UART_ERROR_RX_FSM_RESET_FAIL);
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "RX DMA teardown failed: cancel/abort/FSM reset did not complete\n");
		}
		writel(RX_RESET_DONE | RX_DMA_DONE,
				uport->membase + SE_DMA_RX_IRQ_CLR);
	}

	if (port->rx_dma_addr) {
		geni_se_rx_dma_unprep(&port->se, port->rx_dma_addr,
				      DMA_RX_BUF_SIZE);
		port->rx_dma_addr = 0;
	}
}

/*
 * .stop_rx ops entry. Reachable from the serial core (e.g. throttle path,
 * termios hw-flow transitions) without a runtime-PM resume, so it may run
 * while the SE clocks are gated on an open port. Skip the SE access when not
 * clocked to avoid a synchronous external abort; a suspended SE has already
 * stopped RX. Internal PM/lifecycle callers invoke
 * __qcom_geni_serial_stop_rx_dma() directly, where clocks are known to be on.
 */
static void qcom_geni_serial_stop_rx_dma(struct uart_port *uport)
{
	if (!qcom_geni_serial_hw_active(to_dev_port(uport)))
		return;

	__qcom_geni_serial_stop_rx_dma(uport);
}

static void qcom_geni_serial_start_rx_dma(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	u32 irq_en;
	int ret;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Starting RX DMA mode\n");

	if (qcom_geni_serial_secondary_active(uport))
		__qcom_geni_serial_stop_rx_dma(uport);

	geni_se_setup_s_cmd(&port->se, UART_START_READ,
			    UART_PARAM_RFR_OPEN | UART_PARAM_SKIP_BREAK_CHAR |
			    UART_PARAM_SKIP_FRAME_ERR_CHAR);

	/*
	 * DMA-mode RX completes via RX_DMA_DONE/RX_EOT. The GENI HW layer
	 * leaves the FIFO-watermark IRQ enables set for UART proto, but the
	 * ISR services S_RX_FIFO_WATERMARK only in its FIFO branch, which is
	 * never taken while DMA_MODE_EN is set. Clear the watermark enables
	 * so a byte landing in the RX FIFO cannot raise a level-triggered
	 * interrupt the ISR can never drain (IRQ storm).
	 */
	irq_en = readl(uport->membase + SE_GENI_S_IRQ_EN);
	irq_en &= ~(S_RX_FIFO_WATERMARK_EN | S_RX_FIFO_LAST_EN);
	writel(irq_en, uport->membase + SE_GENI_S_IRQ_EN);

	irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
	irq_en &= ~(M_RX_FIFO_WATERMARK_EN | M_RX_FIFO_LAST_EN);
	writel(irq_en, uport->membase + SE_GENI_M_IRQ_EN);

	ret = geni_se_rx_dma_prep(&port->se, port->rx_buf,
				  DMA_RX_BUF_SIZE,
				  &port->rx_dma_addr);
	if (ret) {
		port->rx_dma_addr = 0;
		qcom_geni_update_uart_error_code(port, UART_ERROR_RX_DMA_MAP_FAIL);
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "unable to start RX SE DMA: %d\n", ret);
		__qcom_geni_serial_stop_rx_dma(uport);
	} else {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "RX DMA started - buf_size=%d, dma_addr=0x%llx\n",
			     DMA_RX_BUF_SIZE, (unsigned long long)port->rx_dma_addr);
	}
}

static void qcom_geni_serial_handle_rx_dma(struct uart_port *uport, bool drop)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	u32 rx_in;
	int ret;

	if (!qcom_geni_serial_secondary_active(uport))
		return;

	if (!port->rx_dma_addr)
		return;

	geni_se_rx_dma_unprep(&port->se, port->rx_dma_addr, DMA_RX_BUF_SIZE);
	port->rx_dma_addr = 0;

	rx_in = readl(uport->membase + SE_DMA_RX_LEN_IN);
	if (!rx_in) {
		UART_WARN_LOG(LOG_LVL_ERROR, uport->dev,
			      "Serial engine reports 0 RX bytes in!\n");
	} else if (!drop) {
		handle_rx_uart(uport, rx_in);
	}

	ret = geni_se_rx_dma_prep(&port->se, port->rx_buf,
				  DMA_RX_BUF_SIZE,
				  &port->rx_dma_addr);
	if (ret) {
		port->rx_dma_addr = 0;
		qcom_geni_update_uart_error_code(port, UART_ERROR_RX_DMA_MAP_FAIL);
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "unable to start RX SE DMA: %d\n", ret);
		__qcom_geni_serial_stop_rx_dma(uport);
	}
}

static void qcom_geni_serial_start_rx(struct uart_port *uport)
{
	uport->ops->start_rx(uport);
}

static void qcom_geni_serial_stop_rx(struct uart_port *uport)
{
	uport->ops->stop_rx(uport);
}

static void qcom_geni_serial_stop_tx(struct uart_port *uport)
{
	uport->ops->stop_tx(uport);
}

static void qcom_geni_serial_send_chunk_fifo(struct uart_port *uport,
					     unsigned int chunk)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	unsigned int tx_bytes, remaining = chunk;
	u8 buf[BYTES_PER_FIFO_WORD];

	while (remaining) {
		memset(buf, 0, sizeof(buf));
		tx_bytes = min(remaining, BYTES_PER_FIFO_WORD);

		uart_fifo_out(uport, buf, tx_bytes);

		iowrite32_rep(uport->membase + SE_GENI_TX_FIFOn, buf, 1);

		remaining -= tx_bytes;
		port->tx_remaining -= tx_bytes;
	}
}

static void qcom_geni_serial_handle_tx_fifo(struct uart_port *uport,
					    bool done, bool active)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	struct tty_port *tport = &uport->state->port;
	size_t avail;
	size_t pending;
	u32 status;
	u32 irq_en;
	unsigned int chunk;

	status = readl(uport->membase + SE_GENI_TX_FIFO_STATUS);

	/* Complete the current tx command before taking newly added data */
	if (active)
		pending = port->tx_remaining;
	else
		pending = kfifo_len(&tport->xmit_fifo);

	/* All data has been transmitted or command has been cancelled */
	if (!pending && done) {
		qcom_geni_serial_stop_tx_fifo(uport);
		goto out_write_wakeup;
	}

	if (active)
		avail = port->tx_fifo_depth - (status & TX_FIFO_WC);
	else
		avail = port->tx_fifo_depth;

	avail *= BYTES_PER_FIFO_WORD;

	chunk = min(avail, pending);
	if (!chunk)
		goto out_write_wakeup;

	if (!active) {
		qcom_geni_serial_setup_tx(uport, pending);
		port->tx_remaining = pending;
		port->tx_queued = 0;

		irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
		if (!(irq_en & M_TX_FIFO_WATERMARK_EN))
			writel(irq_en | M_TX_FIFO_WATERMARK_EN,
					uport->membase + SE_GENI_M_IRQ_EN);
	}

	qcom_geni_serial_send_chunk_fifo(uport, chunk);
	port->tx_queued += chunk;

	/*
	 * The tx fifo watermark is level triggered and latched. Though we had
	 * cleared it in qcom_geni_serial_isr it will have already reasserted
	 * so we must clear it again here after our writes.
	 */
	writel(M_TX_FIFO_WATERMARK_EN,
			uport->membase + SE_GENI_M_IRQ_CLEAR);

out_write_wakeup:
	if (!port->tx_remaining) {
		irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);
		if (irq_en & M_TX_FIFO_WATERMARK_EN)
			writel(irq_en & ~M_TX_FIFO_WATERMARK_EN,
					uport->membase + SE_GENI_M_IRQ_EN);
	}

	if (kfifo_len(&tport->xmit_fifo) < WAKEUP_CHARS)
		uart_write_wakeup(uport);
}

static void qcom_geni_serial_handle_tx_dma(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	struct tty_port *tport = &uport->state->port;

	uart_xmit_advance(uport, port->tx_remaining);
	geni_se_tx_dma_unprep(&port->se, port->tx_dma_addr, port->tx_remaining);
	port->tx_dma_addr = 0;
	port->tx_remaining = 0;
	port->tx_stuck_count = 0;

	/* Do not re-arm on a port that is closing/closed. serial_core clears
	 * tty_port_initialized() before ->shutdown(), so a TX_DMA_DONE that
	 * lands after teardown must not map a fresh buffer and issue a new
	 * M_CMD -- the mapping is torn down under it, and the SE then fetches
	 * a stale IOVA (SMMU ASF fault, dma_tx TX_SBE).
	 */
	if (!tty_port_initialized(tport))
		return;

	if (!kfifo_is_empty(&tport->xmit_fifo) && !atomic_read(&port->flush_buffers))
		qcom_geni_serial_start_tx_dma(uport);

	if (kfifo_len(&tport->xmit_fifo) < WAKEUP_CHARS)
		uart_write_wakeup(uport);
}

static irqreturn_t qcom_geni_serial_isr(int isr, void *dev)
{
	u32 m_irq_en;
	u32 m_irq_status;
	u32 s_irq_status;
	u32 geni_status;
	u32 dma;
	u32 dma_tx_status;
	u32 dma_rx_status;
	struct uart_port *uport = dev;
	bool drop_rx = false;
	struct tty_port *tport = &uport->state->port;
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (uport->suspended)
		return IRQ_NONE;

	uart_port_lock(uport);

	m_irq_status = readl(uport->membase + SE_GENI_M_IRQ_STATUS);
	s_irq_status = readl(uport->membase + SE_GENI_S_IRQ_STATUS);
	dma_tx_status = readl(uport->membase + SE_DMA_TX_IRQ_STAT);
	dma_rx_status = readl(uport->membase + SE_DMA_RX_IRQ_STAT);
	geni_status = readl(uport->membase + SE_GENI_STATUS);
	dma = readl(uport->membase + SE_GENI_DMA_MODE_EN);
	m_irq_en = readl(uport->membase + SE_GENI_M_IRQ_EN);

	/* Log ISR details only for non-console (DMA mode) */
	if (!uart_console(uport)) {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "ISR: m_irq=0x%x, s_irq=0x%x, dma_tx=0x%x, dma_rx=0x%x, geni_status=0x%x\n",
			     m_irq_status, s_irq_status, dma_tx_status, dma_rx_status, geni_status);
	}

	writel(m_irq_status, uport->membase + SE_GENI_M_IRQ_CLEAR);
	writel(s_irq_status, uport->membase + SE_GENI_S_IRQ_CLEAR);
	writel(dma_tx_status, uport->membase + SE_DMA_TX_IRQ_CLR);
	writel(dma_rx_status, uport->membase + SE_DMA_RX_IRQ_CLR);

	if (WARN_ON(m_irq_status & M_ILLEGAL_CMD_EN)) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
			     "Illegal interrupt: m_irq=0x%x, s_irq=0x%x\n",
			     m_irq_status, s_irq_status);
		qcom_geni_update_uart_error_code(port, UART_ERROR_ILLEGAL_INTERRUPT);
		goto out_unlock;
	}

	if (m_irq_status & (M_IO_DATA_ASSERT_EN | M_IO_DATA_DEASSERT_EN))
		uport->icount.cts++;

	if (s_irq_status & S_RX_FIFO_WR_ERR_EN) {
		uport->icount.overrun++;
		tty_insert_flip_char(tport, 0, TTY_OVERRUN);
		qcom_geni_update_uart_error_code(port, UART_ERROR_BUFFER_OVERRUN);
		if (!uart_console(uport)) {
			UART_WARN_LOG(LOG_LVL_INFO, uport->dev,
				      "RX FIFO overrun, icount.overrun=%u\n",
				      uport->icount.overrun);
		}
	}

	if (s_irq_status & (S_GP_IRQ_0_EN | S_GP_IRQ_1_EN)) {
		if (s_irq_status & S_GP_IRQ_0_EN) {
			uport->icount.parity++;
			qcom_geni_update_uart_error_code(port, UART_ERROR_RX_PARITY_ERROR);
			if (!uart_console(uport)) {
				UART_WARN_LOG(LOG_LVL_INFO, uport->dev,
					      "Parity error, icount.parity=%u\n",
					      uport->icount.parity);
			}
		}
		drop_rx = true;
	} else if (s_irq_status & (S_GP_IRQ_2_EN | S_GP_IRQ_3_EN)) {
		uport->icount.brk++;
		port->brk = true;
		qcom_geni_update_uart_error_code(port, UART_ERROR_RX_BREAK_ERROR);
		if (!uart_console(uport)) {
			UART_WARN_LOG(LOG_LVL_INFO, uport->dev,
				      "Break condition, icount.brk=%u\n", uport->icount.brk);
		}
	}

	if (dma) {
		if (dma_tx_status & TX_DMA_DONE) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "TX DMA done\n");
			qcom_geni_serial_handle_tx_dma(uport);
			qcom_geni_set_rs485_mode(uport, SER_RS485_RTS_AFTER_SEND);
		}

		if (dma_rx_status) {
			if (dma_rx_status & RX_RESET_DONE)
				goto out_unlock;

			if (dma_rx_status & RX_DMA_PARITY_ERR) {
				uport->icount.parity++;
				drop_rx = true;
				qcom_geni_update_uart_error_code(port, UART_ERROR_RX_PARITY_ERROR);
				UART_WARN_LOG(LOG_LVL_INFO, uport->dev,
					      "RX DMA parity error\n");
			}

			if (dma_rx_status & RX_DMA_BREAK) {
				uport->icount.brk++;
				qcom_geni_update_uart_error_code(port, UART_ERROR_RX_BREAK_ERROR);
				UART_WARN_LOG(LOG_LVL_INFO, uport->dev,
					      "RX DMA break\n");
			}

			if (dma_rx_status & RX_SBE) {
				qcom_geni_update_uart_error_code(port, UART_ERROR_RX_SBE_ERROR);
				UART_WARN_LOG(LOG_LVL_ERROR, uport->dev, "RX DMA SBE error\n");
			}

			if (dma_rx_status & (RX_DMA_DONE | RX_EOT)) {
				UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
					     "RX DMA done/EOT\n");
				qcom_geni_serial_handle_rx_dma(uport, drop_rx);
			}
		}
	} else {
		if (m_irq_status & m_irq_en &
		    (M_TX_FIFO_WATERMARK_EN | M_CMD_DONE_EN))
			qcom_geni_serial_handle_tx_fifo(uport,
					m_irq_status & M_CMD_DONE_EN,
					geni_status & M_GENI_CMD_ACTIVE);

		if (s_irq_status & (S_RX_FIFO_WATERMARK_EN | S_RX_FIFO_LAST_EN))
			qcom_geni_serial_handle_rx_fifo(uport, drop_rx);
	}

out_unlock:
	uart_unlock_and_check_sysrq(uport);

	return IRQ_HANDLED;
}

static int setup_fifos(struct qcom_geni_serial_port *port)
{
	struct uart_port *uport;
	u32 old_rx_fifo_depth = port->rx_fifo_depth;

	uport = &port->uport;
	port->tx_fifo_depth = geni_se_get_tx_fifo_depth(&port->se);
	port->tx_fifo_width = geni_se_get_tx_fifo_width(&port->se);
	port->rx_fifo_depth = geni_se_get_rx_fifo_depth(&port->se);
	uport->fifosize =
		(port->tx_fifo_depth * port->tx_fifo_width) / BITS_PER_BYTE;

	if (port->rx_buf && (old_rx_fifo_depth != port->rx_fifo_depth) && port->rx_fifo_depth) {
		/*
		 * Use krealloc rather than krealloc_array because rx_buf is
		 * accessed as 1 byte entries as well as 4 byte entries so it's
		 * not necessarily an array.
		 */
		port->rx_buf = devm_krealloc(uport->dev, port->rx_buf,
					     port->rx_fifo_depth * sizeof(u32),
					     GFP_KERNEL);
		if (!port->rx_buf)
			return -ENOMEM;
	}

	return 0;
}

static void qcom_geni_serial_shutdown(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	bool manual_resumed = atomic_read(&port->sys_manual_resumed);
	bool hw_active = pm_runtime_active(uport->dev) || manual_resumed;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Entry - Port shutdown begin usage=%d manual_resumed=%d\n",
		     pm_runtime_active(uport->dev), manual_resumed);

	/* Don't let a stale flush_buffers request from this session latch
	 * into the next open.
	 */
	atomic_set(&port->flush_buffers, 0);

	/*
	 * IRQ disable is owned by runtime_suspend() for the normal path - do
	 * not call disable_irq() here to avoid depth imbalance; runtime_suspend()
	 * disables it after shutdown returns.
	 *
	 * Only tear down the HW when it is actually live:
	 *  - console: never runtime-gated in this driver, so clocks are on and
	 *    runtime_suspend() never runs to quiesce it - tear down here on close.
	 *  - HS-UART: live when the framework says runtime-active, or when the
	 *    Client-idle system-resume path manually resumed it (sys_manual_resumed):
	 *    there pm_runtime_active() is false even though clocks/IRQ/RX-DMA are on,
	 *    and no runtime_suspend() will fire to rebalance.
	 */
	if (uart_console(uport) || hw_active) {
		uart_port_lock_irq(uport);
		qcom_geni_serial_stop_tx(uport);
		qcom_geni_serial_stop_rx(uport);
		qcom_geni_serial_cancel_tx_cmd(uport);
		uart_port_unlock_irq(uport);

		/*
		 * Client-idle manual-resume state: the framework stays
		 * RPM_SUSPENDED, so no runtime_suspend() will fire to quiesce the
		 * IRQ after close. Disable it here (idempotent cmpxchg guard) and
		 * clear the flag so RX-DMA and the main IRQ are not left running on
		 * a closed port, and a later re-open resumes cleanly.
		 */
		if (manual_resumed) {
			qcom_geni_serial_disable_main_irq(uport, "shutdown: manual_resumed");
			atomic_set(&port->sys_manual_resumed, 0);
		}
	}

	/*
	 * Drop the wake arm and the GIC-level arm taken while the port was open.
	 *
	 * device_wakeup_disable() makes device_may_wakeup() false, which is the
	 * gate dev_pm_arm_wake_irq() checks, so the PM core stops calling
	 * enable_irq_wake() on this line for subsequent system suspends. Without
	 * this the line stays wake-armed on a closed port and a float/glitch on
	 * the wakeup GPIO keeps resuming the AP - visible as repeated
	 * "Resume caused by IRQ <n>, uart_wakeup" with a zero IRQ count, because
	 * the wake path is the PDC/wake-detect bit, not this driver's handler.
	 *
	 * The runtime_suspend() "skip arming when port closed" guard only covers
	 * the *arm* path; it never disarms an IRQ already armed while the port was
	 * open. When the device is already runtime-suspended at close time (the
	 * common client-off-while-idle case) no further runtime_suspend() fires to
	 * hit that guard, so drop the enable_irq() depth here too. The cmpxchg
	 * keeps the depth balanced against runtime_suspend()/runtime_resume().
	 *
	 * uart_suspend_port() also calls ->shutdown() on every system suspend
	 * while the port is still open, as part of its own logical close/reopen
	 * around the sleep window, and it sets uport->suspended before doing
	 * so. Skip the disarm in that case - disarming here would make
	 * device_may_wakeup() false before the PM core's own wake-irq arming
	 * runs later in the suspend sequence, so the wake source the client
	 * still has open never gets armed and cannot wake the AP. The real
	 * close path (uport->suspended == 0) still disarms as before.
	 */
	if (qcom_geni_serial_has_wakeup_irq(port) && !uport->suspended) {
		device_wakeup_disable(uport->dev);
		if (atomic_cmpxchg(&port->wakeup_irq_enabled, 1, 0) == 1) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "shutdown: wakeup IRQ disarmed (port closed)\n");
			disable_irq(port->wakeup_irq);
		}
	}

	/*
	 * Release the open-duration hold taken in startup() so the SE can gate
	 * once the port is closed. pm_runtime_allow() is an idempotent
	 * runtime_auto latch: if the client already dropped the hold via
	 * 'echo auto', this is a no-op and does not underflow the usage count.
	 */
	if (!port->dev_data->console)
		pm_runtime_allow(uport->dev);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Port shutdown complete - tx_count=%u, rx_count=%u\n",
		     uport->icount.tx, uport->icount.rx);
}

static void qcom_geni_serial_flush_buffer(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	atomic_set(&port->flush_buffers, 1);

	/*
	 * Userspace reaches here through TCFLSH -> uart_flush_buffer(),
	 * check if the client have gated the SE clocks on a still-open port.
	 */
	if (!qcom_geni_serial_hw_active(port))
		return;

	qcom_geni_serial_cancel_tx_cmd(uport);
}

static void qcom_geni_serial_config_oversampling(struct uart_port *uport)
{
	u32 cfg_reg96;

	/* Configure TX sequencer */
	writel(GENI_CFG_REG95_10X_VAL, uport->membase + GENI_CFG_REG95);

	/* Configure RX sequencer - clear bits [2] and [5] only */
	cfg_reg96 = readl(uport->membase + GENI_CFG_REG96);
	cfg_reg96 &= ~GENI_CFG_REG96_10X_CLEAR_MASK;
	writel(cfg_reg96, uport->membase + GENI_CFG_REG96);
	writel(GENI_CFG_REG103_10X_VAL, uport->membase + GENI_CFG_REG103);
	writel(GENI_CFG_REG104_10X_VAL, uport->membase + GENI_CFG_REG104);
}

static int qcom_geni_serial_port_setup(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	u32 rxstale = DEFAULT_BITS_PER_CHAR * STALE_TIMEOUT;
	u32 proto;
	u32 pin_swap;
	int ret;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Entry - Port setup begin\n");

	proto = geni_se_read_proto(&port->se);
	if (proto != GENI_SE_UART) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_INVALID_FW_LOADED);
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "Invalid FW loaded, proto: %d\n", proto);
		return -ENXIO;
	}

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Protocol verified: UART (proto=%d)\n", proto);

	qcom_geni_serial_stop_rx(uport);

	ret = setup_fifos(port);
	if (ret) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "setup_fifos failed: %d\n", ret);
		return ret;
	}

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "FIFO setup: tx_depth=%u, tx_width=%u, rx_depth=%u, fifosize=%u\n",
		     port->tx_fifo_depth, port->tx_fifo_width,
		     port->rx_fifo_depth, uport->fifosize);

	writel(rxstale, uport->membase + SE_UART_RX_STALE_CNT);

	pin_swap = readl(uport->membase + SE_UART_IO_MACRO_CTRL);
	if (port->rx_tx_swap) {
		pin_swap &= ~DEFAULT_IO_MACRO_IO2_IO3_MASK;
		pin_swap |= IO_MACRO_IO2_IO3_SWAP;
	}
	if (port->cts_rts_swap) {
		pin_swap &= ~DEFAULT_IO_MACRO_IO0_IO1_MASK;
		pin_swap |= IO_MACRO_IO0_SEL;
	}
	/* Configure this register if RX-TX, CTS-RTS pins are swapped */
	if (port->rx_tx_swap || port->cts_rts_swap)
		writel(pin_swap, uport->membase + SE_UART_IO_MACRO_CTRL);

	/*
	 * Make an unconditional cancel on the main sequencer to reset
	 * it else we could end up in data loss scenarios.
	 */
	if (uart_console(uport))
		qcom_geni_serial_poll_tx_done(uport);
	geni_se_config_packing(&port->se, BITS_PER_BYTE, BYTES_PER_FIFO_WORD,
			       false, true, true);
	geni_se_init(&port->se, UART_RX_WM, port->rx_fifo_depth - 2);
	geni_se_select_mode(&port->se, port->dev_data->mode);

	/* Configure GENI CFG registers for 10x oversampling (one-time setup) */
	if (port->oversampling_10x)
		qcom_geni_serial_config_oversampling(uport);

	port->setup = true;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Port setup complete - mode=%d, rx_wm=%d\n",
		     port->dev_data->mode, UART_RX_WM);

	return 0;
}

static int qcom_geni_serial_startup(struct uart_port *uport)
{
	int ret;
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	bool irq_enabled = false;
	bool manual_resumed;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Entry - Port startup begin\n");
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "startup: runtime_active=%d suspended=%d setup=%d\n",
		     pm_runtime_active(uport->dev), uport->suspended, port->setup);

	/*
	 * Clear any error code latched by the previous session so a stale code
	 * is not misread as belonging to this one. Console ports do not track
	 * error codes, so the helper leaves them untouched.
	 */
	qcom_geni_update_uart_error_code(port, UART_ERROR_DEFAULT);

	/*
	 * Guarantee clocks are on before touching SE registers. resume_and_get()
	 * covers the first open (device starts RPM_SUSPENDED from probe) and
	 * re-opens after runtime suspend. The matching pm_runtime_forbid() below
	 * then holds the device active for the open duration; put_noidle drops the
	 * get reference without forcing a suspend, and forbid keeps clocks on
	 * until the client opts into gating (echo auto) or the port is closed.
	 */
	manual_resumed = atomic_read(&port->sys_manual_resumed);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "manual_resumed = %d\n", manual_resumed);
	if (!port->dev_data->console && !manual_resumed) {
		ret = pm_runtime_resume_and_get(uport->dev);
		if (ret < 0) {
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "startup: pm_runtime_resume_and_get failed: %d\n", ret);
			return ret;
		}
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "startup: resumed, runtime_active=%d\n",
			     pm_runtime_active(uport->dev));
	}

	if (!port->setup) {
		ret = qcom_geni_serial_port_setup(uport);
		if (ret) {
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "%s: port_setup failed ret=%d\n", __func__, ret);
			if (!port->dev_data->console && !manual_resumed)
				pm_runtime_put_noidle(uport->dev);
			return ret;
		}
		/*
		 * First open: IRQ starts disabled (IRQ_NOAUTOEN at probe).
		 * enable_irq() here is the first arm. Subsequent opens:
		 * runtime_resume() handles enable_irq().
		 */
		if (atomic_cmpxchg(&port->main_irq_enabled, 0, 1) == 0) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "IRQ enabled (first open)\n");
			enable_irq(uport->irq);
			irq_enabled = true;
		}
	}

	uart_port_lock_irq(uport);
	/*
	 * Only start RX DMA if not already running -- runtime_resume may have
	 * already started it (e.g. after wakeup IRQ). Restarting it causes a
	 * brief gap during which the attached UART device's responses can be missed.
	 */
	if (!qcom_geni_serial_secondary_active(uport))
		qcom_geni_serial_start_rx(uport);
	uart_port_unlock_irq(uport);

	/*
	 * Hold the device active for the open duration so a client that does not
	 * manage power via sysfs behaves like an always-clocked port: clocks stay
	 * on and RX stays armed while the port is open. A client that wants idle
	 * gating opts in with 'echo auto' (pm_runtime_allow), which drops this
	 * hold and lets the device suspend. shutdown() calls pm_runtime_allow() to
	 * release this on close. Both forbid/allow are idempotent runtime_auto
	 * latches, so an interleaved client 'echo auto' does not unbalance the
	 * usage count.
	 */
	if (!port->dev_data->console && !manual_resumed)
		pm_runtime_forbid(uport->dev);

	/*
	 * Arm the wake source for the open duration. device_may_wakeup() is the
	 * only gate dev_pm_arm_wake_irq() applies before calling
	 * enable_irq_wake(), and that arming happens in the PM core on every
	 * system suspend, independent of this driver's callbacks. Enabling it
	 * here (rather than at probe) means a closed port is never a wake
	 * source, so a floating or glitching wakeup GPIO cannot resume the AP
	 * once the client has closed the port.
	 */
	if (qcom_geni_serial_has_wakeup_irq(port))
		device_wakeup_enable(uport->dev);

	if (!port->dev_data->console && !manual_resumed)
		pm_runtime_put_noidle(uport->dev);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Port startup complete - tx_fifo=%u, rx_fifo=%u, mode=%d\n",
		     port->tx_fifo_depth, port->rx_fifo_depth, port->dev_data->mode);

	return 0;
}

static unsigned long find_clk_rate_in_tol(struct clk *clk, unsigned int desired_clk,
			unsigned int *clk_div, unsigned int percent_tol)
{
	unsigned long freq;
	unsigned long div, maxdiv;
	u64 mult;
	unsigned long offset, abs_tol, achieved;

	abs_tol = div_u64((u64)desired_clk * percent_tol, 100);
	maxdiv = CLK_DIV_MSK >> CLK_DIV_SHFT;
	div = 1;
	while (div <= maxdiv) {
		mult = (u64)div * desired_clk;
		if (mult != (unsigned long)mult)
			break;

		offset = div * abs_tol;
		freq = clk_round_rate(clk, mult - offset);

		/* Can only get lower if we're done */
		if (freq < mult - offset)
			break;

		/*
		 * Re-calculate div in case rounding skipped rates but we
		 * ended up at a good one, then check for a match.
		 */
		div = DIV_ROUND_CLOSEST(freq, desired_clk);
		achieved = DIV_ROUND_CLOSEST(freq, div);
		if (achieved <= desired_clk + abs_tol &&
		    achieved >= desired_clk - abs_tol) {
			*clk_div = div;
			return freq;
		}

		div = DIV_ROUND_UP(freq, desired_clk);
	}

	return 0;
}

static unsigned long get_clk_div_rate(struct clk *clk, unsigned int baud,
			unsigned int sampling_rate, unsigned int *clk_div)
{
	unsigned long ser_clk;
	unsigned long desired_clk;

	desired_clk = baud * sampling_rate;
	if (!desired_clk)
		return 0;

	/*
	 * try to find a clock rate within 2% tolerance, then within 5%
	 */
	ser_clk = find_clk_rate_in_tol(clk, desired_clk, clk_div, 2);
	if (!ser_clk)
		ser_clk = find_clk_rate_in_tol(clk, desired_clk, clk_div, 5);

	return ser_clk;
}

static int geni_serial_set_rate(struct uart_port *uport, unsigned long baud)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	unsigned long clk_rate;
	unsigned int avg_bw_core;
	unsigned int clk_div;
	u32 ver, sampling_rate;
	u32 ser_clk_cfg;

	/* Determine sampling rate based on HW version and DT flag */
	sampling_rate = UART_OVERSAMPLING;  /* 32 */
	ver = geni_se_get_qup_hw_version(&port->se);
	if (ver >= QUP_SE_VERSION_2_5)
		sampling_rate /= 2;  /* 16x for version >= 2.5 */

	/* Override with 10x if DT flag is set */
	if (port->oversampling_10x)
		sampling_rate = 10;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Using %dx oversampling\n", sampling_rate);

	clk_rate = get_clk_div_rate(port->se.clk, baud,
		sampling_rate, &clk_div);
	if (!clk_rate) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_CLK_RATE_FAIL);
		dev_err(port->se.dev,
			"Couldn't find suitable clock rate for %lu\n",
			baud * sampling_rate);
		return -EINVAL;
	}

	dev_dbg(port->se.dev, "desired_rate = %lu, clk_rate = %lu, clk_div = %u\n",
			baud * sampling_rate, clk_rate, clk_div);

	uport->uartclk = clk_rate;
	port->clk_rate = clk_rate;
	dev_pm_opp_set_rate(uport->dev, clk_rate);
	ser_clk_cfg = SER_CLK_EN;
	ser_clk_cfg |= clk_div << CLK_DIV_SHFT;

	/*
	 * Bump up BW vote on CPU and CORE path as driver supports FIFO mode
	 * only.
	 */
	avg_bw_core = (baud > 115200) ? Bps_to_icc(CORE_2X_50_MHZ)
						: GENI_DEFAULT_BW;
	port->se.icc_paths[GENI_TO_CORE].avg_bw = avg_bw_core;
	port->se.icc_paths[CPU_TO_GENI].avg_bw = Bps_to_icc(baud);
	/* Add GENI_TO_DDR ICC voting only for non-console (DMA mode) */
	if (!uart_console(uport))
		port->se.icc_paths[GENI_TO_DDR].avg_bw = DEFAULT_SE_CLK * DEFAULT_BUS_WIDTH;

	geni_icc_set_bw(&port->se);

	writel(ser_clk_cfg, uport->membase + GENI_SER_M_CLK_CFG);
	writel(ser_clk_cfg, uport->membase + GENI_SER_S_CLK_CFG);
	return 0;
}

static int geni_serial_pm_opp_set_level(struct device *dev, unsigned int level)
{
	struct dev_pm_opp *opp = dev_pm_opp_find_level_exact(dev, level);
	int ret = 0;

	if (IS_ERR(opp))
		return -EINVAL;

	ret = dev_pm_opp_set_opp(dev, opp);
	dev_pm_opp_put(opp);

	return ret;
}

static int geni_serial_set_level(struct uart_port *uport, unsigned long baud)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	struct device *perf_dev = port->pd_list->pd_devs[DOMAIN_IDX_PERF];

	/*
	 * The performance protocol sets UART communication
	 * speeds by selecting different performance levels
	 * through the OPP framework.
	 *
	 * Supported perf levels for baudrates in firmware are below
	 * +---------------------+--------------------+
	 * |  Perf level value   |  Baudrate values   |
	 * +---------------------+--------------------+
	 * |      300            |      300           |
	 * |      1200           |      1200          |
	 * |      2400           |      2400          |
	 * |      4800           |      4800          |
	 * |      9600           |      9600          |
	 * |      19200          |      19200         |
	 * |      38400          |      38400         |
	 * |      57600          |      57600         |
	 * |      115200         |      115200        |
	 * |      230400         |      230400        |
	 * |      460800         |      460800        |
	 * |      921600         |      921600        |
	 * |      2000000        |      2000000       |
	 * |      3000000        |      3000000       |
	 * |      3200000        |      3200000       |
	 * |      4000000        |      4000000       |
	 * |      8000000        |      8000000       |
	 * |      10000000       |     10000000       |
	 * +---------------------+--------------------+
	 */

	return geni_serial_pm_opp_set_level(perf_dev, baud);
}

static void qcom_geni_serial_set_termios(struct uart_port *uport,
					 struct ktermios *termios,
					 const struct ktermios *old)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	unsigned int baud;
	unsigned long timeout;
	u32 bits_per_char;
	u32 tx_trans_cfg;
	u32 tx_parity_cfg;
	u32 rx_trans_cfg;
	u32 rx_parity_cfg;
	u32 stop_bit_len;
	bool resume_rpm = false;
	int ret = 0;

	/*
	 * The serial core calls set_termios() from tcsetattr() on an open fd
	 * without resuming the device (unlike start_tx(), which the core only
	 * issues when pm_runtime_active()). With sysfs-driven runtime PM the
	 * client may have gated the SE clocks (echo auto) while the port stays
	 * open, so the clock/config register writes below would fault with a
	 * synchronous external abort. Resume the SE for the duration of the
	 * programming and let it idle again afterwards. Runs in sleepable
	 * (port-mutex) context, so pm_runtime_resume_and_get() is safe here.
	 */
	if (qcom_geni_serial_port_ready(port) && !qcom_geni_serial_hw_active(port)) {
		ret = pm_runtime_resume_and_get(uport->dev);
		if (ret < 0) {
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "set_termios: resume failed: %d\n", ret);
			return;
		}
		resume_rpm = true;
	}

	/* baud rate */
	baud = uart_get_baud_rate(uport, termios, old, 300, 10000000);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Entry - Setting termios, baud=%u\n", baud);

	ret = port->dev_data->geni_serial_set_rate(uport, baud);
	if (ret) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
			     "set_rate failed for baud=%u, ret=%d\n", baud, ret);
		goto out_put;
	}

	port->cur_baud = baud;

	/* parity */
	tx_trans_cfg = readl(uport->membase + SE_UART_TX_TRANS_CFG);
	tx_parity_cfg = readl(uport->membase + SE_UART_TX_PARITY_CFG);
	rx_trans_cfg = readl(uport->membase + SE_UART_RX_TRANS_CFG);
	rx_parity_cfg = readl(uport->membase + SE_UART_RX_PARITY_CFG);
	if (termios->c_cflag & PARENB) {
		tx_trans_cfg |= UART_TX_PAR_EN;
		rx_trans_cfg |= UART_RX_PAR_EN;
		tx_parity_cfg |= PAR_CALC_EN;
		rx_parity_cfg |= PAR_CALC_EN;
		if (termios->c_cflag & PARODD) {
			tx_parity_cfg |= PAR_ODD;
			rx_parity_cfg |= PAR_ODD;
		} else if (termios->c_cflag & CMSPAR) {
			tx_parity_cfg |= PAR_SPACE;
			rx_parity_cfg |= PAR_SPACE;
		} else {
			tx_parity_cfg |= PAR_EVEN;
			rx_parity_cfg |= PAR_EVEN;
		}
	} else {
		tx_trans_cfg &= ~UART_TX_PAR_EN;
		rx_trans_cfg &= ~UART_RX_PAR_EN;
		tx_parity_cfg &= ~PAR_CALC_EN;
		rx_parity_cfg &= ~PAR_CALC_EN;
	}

	/* bits per char */
	bits_per_char = tty_get_char_size(termios->c_cflag);

	/* stop bits */
	if (termios->c_cflag & CSTOPB)
		stop_bit_len = TX_STOP_BIT_LEN_2;
	else
		stop_bit_len = TX_STOP_BIT_LEN_1;

	/* flow control, clear the CTS_MASK bit if using flow control. */
	if (termios->c_cflag & CRTSCTS)
		tx_trans_cfg &= ~UART_CTS_MASK;
	else
		tx_trans_cfg |= UART_CTS_MASK;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Config: bits=%u, stop=%u, parity=%s, flow_ctrl=%s, tx_trans_cfg=0x%x\n",
		     bits_per_char, stop_bit_len,
		     (termios->c_cflag & PARENB) ?
		     ((termios->c_cflag & PARODD) ? "odd" : "even") : "none",
		     (termios->c_cflag & CRTSCTS) ? "enabled" : "disabled", tx_trans_cfg);
	if (tx_trans_cfg & UART_CTS_MASK)
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "CTS line signal is being ignored during TX\n");

	if (baud) {
		uart_update_timeout(uport, termios->c_cflag, baud);

		/*
		 * Make sure that qcom_geni_serial_poll_bitfield() waits for
		 * the FIFO, two-word intermediate transfer register and shift
		 * register to clear.
		 *
		 * Note that uart_fifo_timeout() also adds a 20 ms margin.
		 */
		timeout = jiffies_to_usecs(uart_fifo_timeout(uport));
		timeout += 3 * timeout / port->tx_fifo_depth;
		WRITE_ONCE(port->poll_timeout_us, timeout);
	}

	if (!uart_console(uport))
		writel(port->loopback,
				uport->membase + SE_UART_LOOPBACK_CFG);
	writel(tx_trans_cfg, uport->membase + SE_UART_TX_TRANS_CFG);
	writel(tx_parity_cfg, uport->membase + SE_UART_TX_PARITY_CFG);
	writel(rx_trans_cfg, uport->membase + SE_UART_RX_TRANS_CFG);
	writel(rx_parity_cfg, uport->membase + SE_UART_RX_PARITY_CFG);
	writel(bits_per_char, uport->membase + SE_UART_TX_WORD_LEN);
	writel(bits_per_char, uport->membase + SE_UART_RX_WORD_LEN);
	writel(stop_bit_len, uport->membase + SE_UART_TX_STOP_BIT_LEN);

out_put:
	/*
	 * Drop the reference taken above. put_noidle (not put_autosuspend)
	 * so we do not force an immediate suspend here; the client's echo auto
	 * still drives the idle transition, matching startup()'s pattern.
	 */
	if (resume_rpm)
		pm_runtime_put_noidle(uport->dev);
}

#ifdef CONFIG_SERIAL_QCOM_GENI_CONSOLE
static int qcom_geni_console_setup(struct console *co, char *options)
{
	struct uart_port *uport;
	struct qcom_geni_serial_port *port;
	int baud = 115200;
	int bits = 8;
	int parity = 'n';
	int flow = 'n';
	int ret;

	if (co->index >= GENI_UART_CONS_PORTS  || co->index < 0)
		return -ENXIO;

	port = get_port_from_line(co->index, true);
	if (IS_ERR(port)) {
		pr_err("Invalid line %d\n", co->index);
		return PTR_ERR(port);
	}

	uport = &port->uport;

	if (unlikely(!uport->membase))
		return -ENXIO;

	if (!port->setup) {
		ret = qcom_geni_serial_port_setup(uport);
		if (ret)
			return ret;
	}

	if (options)
		uart_parse_options(options, &baud, &parity, &bits, &flow);

	return uart_set_options(uport, co, baud, parity, bits, flow);
}

static void qcom_geni_serial_earlycon_write(struct console *con,
					const char *s, unsigned int n)
{
	struct earlycon_device *dev = con->data;

	__qcom_geni_serial_console_write(&dev->port, s, n);
}

#ifdef CONFIG_CONSOLE_POLL
static int qcom_geni_serial_earlycon_read(struct console *con,
					  char *s, unsigned int n)
{
	struct earlycon_device *dev = con->data;
	struct uart_port *uport = &dev->port;
	int num_read = 0;
	int ch;

	while (num_read < n) {
		ch = qcom_geni_serial_get_char(uport);
		if (ch == NO_POLL_CHAR)
			break;
		s[num_read++] = ch;
	}

	return num_read;
}

static void __init qcom_geni_serial_enable_early_read(struct geni_se *se,
						      struct console *con)
{
	geni_se_setup_s_cmd(se, UART_START_READ, 0);
	con->read = qcom_geni_serial_earlycon_read;
}
#else
static inline void qcom_geni_serial_enable_early_read(struct geni_se *se,
						      struct console *con) { }
#endif

static struct qcom_geni_private_data earlycon_private_data;

static int __init qcom_geni_serial_earlycon_setup(struct earlycon_device *dev,
								const char *opt)
{
	struct uart_port *uport = &dev->port;
	u32 tx_trans_cfg;
	u32 tx_parity_cfg = 0;	/* Disable Tx Parity */
	u32 rx_trans_cfg = 0;
	u32 rx_parity_cfg = 0;	/* Disable Rx Parity */
	u32 stop_bit_len = 0;	/* Default stop bit length - 1 bit */
	u32 bits_per_char;
	struct geni_se se;

	if (!uport->membase)
		return -EINVAL;

	uport->private_data = &earlycon_private_data;

	memset(&se, 0, sizeof(se));
	se.base = uport->membase;
	if (geni_se_read_proto(&se) != GENI_SE_UART)
		return -ENXIO;
	/*
	 * Ignore Flow control.
	 * n = 8.
	 */
	tx_trans_cfg = UART_CTS_MASK;
	bits_per_char = BITS_PER_BYTE;

	/*
	 * Make an unconditional cancel on the main sequencer to reset
	 * it else we could end up in data loss scenarios.
	 */
	qcom_geni_serial_poll_tx_done(uport);
	qcom_geni_serial_abort_rx(uport);
	geni_se_config_packing(&se, BITS_PER_BYTE, BYTES_PER_FIFO_WORD,
			       false, true, true);
	geni_se_init(&se, DEF_FIFO_DEPTH_WORDS / 2, DEF_FIFO_DEPTH_WORDS - 2);
	geni_se_select_mode(&se, GENI_SE_FIFO);

	writel(tx_trans_cfg, uport->membase + SE_UART_TX_TRANS_CFG);
	writel(tx_parity_cfg, uport->membase + SE_UART_TX_PARITY_CFG);
	writel(rx_trans_cfg, uport->membase + SE_UART_RX_TRANS_CFG);
	writel(rx_parity_cfg, uport->membase + SE_UART_RX_PARITY_CFG);
	writel(bits_per_char, uport->membase + SE_UART_TX_WORD_LEN);
	writel(bits_per_char, uport->membase + SE_UART_RX_WORD_LEN);
	writel(stop_bit_len, uport->membase + SE_UART_TX_STOP_BIT_LEN);

	dev->con->write = qcom_geni_serial_earlycon_write;
	dev->con->setup = NULL;
	qcom_geni_serial_enable_early_read(&se, dev->con);

	return 0;
}
OF_EARLYCON_DECLARE(qcom_geni, "qcom,geni-debug-uart-msm",
				qcom_geni_serial_earlycon_setup);

static int __init console_register(struct uart_driver *drv)
{
	return uart_register_driver(drv);
}

static void console_unregister(struct uart_driver *drv)
{
	uart_unregister_driver(drv);
}

static struct console cons_ops = {
	.name = "ttyMSM",
	.write = qcom_geni_serial_console_write,
	.device = uart_console_device,
	.setup = qcom_geni_console_setup,
	.flags = CON_PRINTBUFFER,
	.index = -1,
	.data = &qcom_geni_console_driver,
};

static struct uart_driver qcom_geni_console_driver = {
	.owner = THIS_MODULE,
	.driver_name = "qcom_geni_console_msm",
	.dev_name = "ttyMSM",
	.nr =  GENI_UART_CONS_PORTS,
	.cons = &cons_ops,
};
#else
static int console_register(struct uart_driver *drv)
{
	return 0;
}

static void console_unregister(struct uart_driver *drv)
{
}
#endif /* CONFIG_SERIAL_QCOM_GENI_CONSOLE */

static struct uart_driver qcom_geni_uart_driver = {
	.owner = THIS_MODULE,
	.driver_name = "qcom_geni_uart_msm",
	.dev_name = "ttyHS",
	.nr =  GENI_UART_PORTS,
};

static int geni_serial_resources_off(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	int ret;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Entry Resources Off\n");
	dev_pm_opp_set_rate(uport->dev, 0);
	ret = geni_se_resources_off(&port->se);
	if (ret)
		return ret;

	geni_icc_disable(&port->se);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Exit Resources Off ret=%d\n", ret);

	return ret;
}

static int geni_serial_resources_on(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	int ret;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Entry Resources On\n");
	ret = geni_icc_enable(&port->se);
	if (ret)
		return ret;

	ret = geni_se_resources_on(&port->se);
	if (ret) {
		geni_icc_disable(&port->se);
		return ret;
	}

	if (port->clk_rate)
		dev_pm_opp_set_rate(uport->dev, port->clk_rate);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Exit Resources On ret=%d\n", ret);

	return ret;
}

static int geni_serial_resource_state(struct uart_port *uport, bool power_on)
{
	return power_on ? geni_serial_resources_on(uport) : geni_serial_resources_off(uport);
}

static int geni_serial_pwr_init(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	int ret;

	ret = dev_pm_domain_attach_list(port->se.dev,
					&port->dev_data->pd_data, &port->pd_list);
	if (ret <= 0)
		return -EINVAL;

	return 0;
}

static int geni_serial_resource_init(struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	bool is_console = uart_console(uport);
	int ret;

	port->se.clk = devm_clk_get(port->se.dev, "se");
	if (IS_ERR(port->se.clk)) {
		ret = PTR_ERR(port->se.clk);
		qcom_geni_update_uart_error_code(port, UART_ERROR_CLK_GET_FAIL);
		dev_err(port->se.dev, "Err getting SE Core clk %d\n", ret);
		return ret;
	}

	ret = geni_icc_get(&port->se, is_console ? NULL : "qup-memory");
	if (ret) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_RESOURCES_INIT_FAIL);
		dev_err(port->se.dev, "Failed to get ICC path: %d\n", ret);
		return ret;
	}

	port->se.icc_paths[GENI_TO_CORE].avg_bw = GENI_DEFAULT_BW;
	port->se.icc_paths[CPU_TO_GENI].avg_bw = GENI_DEFAULT_BW;
	/* Add GENI_TO_DDR ICC voting only for non-console (DMA mode) */
	if (!uart_console(uport))
		port->se.icc_paths[GENI_TO_DDR].avg_bw = GENI_DEFAULT_BW;

	/* Set BW for register access */
	ret = geni_icc_set_bw(&port->se);
	if (ret) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_RESOURCES_INIT_FAIL);
		dev_err(port->se.dev, "Failed to set ICC bandwidth: %d\n", ret);
		return ret;
	}

	ret = devm_pm_opp_set_clkname(port->se.dev, "se");
	if (ret) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_RESOURCES_INIT_FAIL);
		dev_err(port->se.dev, "Failed to set OPP clk name: %d\n", ret);
		return ret;
	}

	/* OPP table is optional */
	ret = devm_pm_opp_of_add_table(port->se.dev);
	if (ret && ret != -ENODEV) {
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_RESOURCES_INIT_FAIL);
		dev_err(port->se.dev, "invalid OPP table in device tree\n");
		return ret;
	}

	return 0;
}
static void qcom_geni_serial_pm(struct uart_port *uport,
		unsigned int new_state, unsigned int old_state)
{
	/* If we've never been called, treat it as off */
	if (old_state == UART_PM_STATE_UNDEFINED)
		old_state = UART_PM_STATE_OFF;

	/*
	 * For non-console ports, power management is always driven by sysfs
	 * power/control (echo on/auto). The pm() callback is a no-op regardless
	 * of whether runtime PM is enabled or temporarily disabled (e.g. during
	 * the manual system-resume sequence). The pm_runtime_resume_and_get()
	 * fallback below is only valid for console ports which do not use
	 * runtime PM.
	 */
	if (!uart_console(uport)) {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "pm(%s): no-op (sysfs-driven)\n",
			     new_state == UART_PM_STATE_ON ? "ON" : "OFF");
		return;
	}

	if (new_state == UART_PM_STATE_ON && old_state == UART_PM_STATE_OFF) {
		int ret = pm_runtime_resume_and_get(uport->dev);

		if (ret < 0)
			dev_err(uport->dev, "Failed to resume device in pm ops:%d\n", ret);
	} else if (new_state == UART_PM_STATE_OFF &&
		   old_state == UART_PM_STATE_ON) {
		pm_runtime_put_sync(uport->dev);
	}
}

/**
 * qcom_geni_rs485_config - Configure RS485 settings for the UART port
 * @uport: Pointer to the UART port structure
 * @termios: Pointer to the termios structure
 * @rs485: Pointer to the RS485 configuration structure
 * This function configures the RTS (Request to Send) pin behavior for RS485 mode.
 * When RS485 mode is enabled, the RTS pin is kept in default ACTIVE HIGH state.
 * Return: Always returns 0.
 */

static int qcom_geni_rs485_config(struct uart_port *uport,
				  struct ktermios *termios, struct serial_rs485 *rs485)
{
	qcom_geni_set_rs485_mode(uport, SER_RS485_ENABLED);

	return 0;
}

static const struct uart_ops qcom_geni_console_pops = {
	.tx_empty = qcom_geni_serial_tx_empty,
	.stop_tx = qcom_geni_serial_stop_tx_fifo,
	.start_tx = qcom_geni_serial_start_tx_fifo,
	.stop_rx = qcom_geni_serial_stop_rx_fifo,
	.start_rx = qcom_geni_serial_start_rx_fifo,
	.set_termios = qcom_geni_serial_set_termios,
	.startup = qcom_geni_serial_startup,
	.request_port = qcom_geni_serial_request_port,
	.config_port = qcom_geni_serial_config_port,
	.shutdown = qcom_geni_serial_shutdown,
	.flush_buffer = qcom_geni_serial_flush_buffer,
	.type = qcom_geni_serial_get_type,
	.set_mctrl = qcom_geni_serial_set_mctrl,
	.get_mctrl = qcom_geni_serial_get_mctrl,
#ifdef CONFIG_CONSOLE_POLL
	.poll_get_char	= qcom_geni_serial_get_char,
	.poll_put_char	= qcom_geni_serial_poll_put_char,
	.poll_init = qcom_geni_serial_poll_init,
#endif
	.pm = qcom_geni_serial_pm,
};

static const struct uart_ops qcom_geni_uart_pops = {
	.tx_empty = qcom_geni_serial_tx_empty,
	.stop_tx = qcom_geni_serial_stop_tx_dma,
	.start_tx = qcom_geni_serial_start_tx_dma,
	.start_rx = qcom_geni_serial_start_rx_dma,
	.stop_rx = qcom_geni_serial_stop_rx_dma,
	.set_termios = qcom_geni_serial_set_termios,
	.startup = qcom_geni_serial_startup,
	.request_port = qcom_geni_serial_request_port,
	.config_port = qcom_geni_serial_config_port,
	.shutdown = qcom_geni_serial_shutdown,
	.flush_buffer = qcom_geni_serial_flush_buffer,
	.type = qcom_geni_serial_get_type,
	.set_mctrl = qcom_geni_serial_set_mctrl,
	.get_mctrl = qcom_geni_serial_get_mctrl,
	.pm = qcom_geni_serial_pm,
};

/* Wakeup ISR hardirq - just wake the thread, no PM calls (hardirq can't sleep) */
static irqreturn_t qcom_geni_serial_wakeup_isr(int irq, void *dev)
{
	return IRQ_WAKE_THREAD;
}

/*
 * Wakeup IRQ thread - runs in process context where pm_runtime_forbid is safe.
 * IRQF_ONESHOT keeps the IRQ masked until this returns, so it fires once per
 * suspend cycle. pm_runtime_forbid resumes the device and holds it active; the
 * app's echo auto (pm_runtime_allow) symmetrically releases it to suspend again.
 */
static irqreturn_t qcom_geni_serial_wakeup_thread(int irq, void *dev)
{
	struct uart_port *uport = dev;
	struct qcom_geni_serial_port *port = to_dev_port(uport);

	if (atomic_cmpxchg(&port->wakeup_ref_held, 0, 1) != 0)
		return IRQ_HANDLED;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Wakeup IRQ thread irq=%d rpm_active=%d\n",
		     irq, pm_runtime_active(uport->dev));

	/*
	 * Disable the wakeup IRQ before resuming - it has done its job for
	 * this suspend cycle. runtime_suspend re-enables it next time.
	 * Guard with wakeup_irq_enabled so we never unbalance the depth.
	 */
	if (atomic_cmpxchg(&port->wakeup_irq_enabled, 1, 0) == 1)
		disable_irq_nosync(port->wakeup_irq);

	/* Resume + hold device active; app's echo auto releases via pm_runtime_allow */
	pm_runtime_forbid(uport->dev);

	/* Ready for the next suspend cycle */
	atomic_set(&port->wakeup_ref_held, 0);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Wakeup IRQ thread: pm_runtime_forbid done usage=%d\n",
		     pm_runtime_active(uport->dev));

	return IRQ_HANDLED;
}

static int qcom_geni_serial_setup_wakeup_irq(struct platform_device *pdev, struct uart_port *uport)
{
	struct qcom_geni_serial_port *port = to_dev_port(uport);
	int ret;

	/*
	 * Mark the device wakeup-capable but leave wakeup *disabled*. Using
	 * device_init_wakeup(dev, true) here would also call
	 * device_wakeup_enable(), making device_may_wakeup() true from probe
	 * for the lifetime of the device. dev_pm_arm_wake_irq() gates only on
	 * device_may_wakeup(), so every system suspend would then call
	 * enable_irq_wake() on this line even while the port is closed. The
	 * wake arm is taken per-open in startup() and dropped in shutdown()
	 * instead, mirroring the pm_runtime_forbid()/allow() lifecycle.
	 */
	device_set_wakeup_capable(&pdev->dev, true);
	irq_set_status_flags(port->wakeup_irq, IRQ_NOAUTOEN);
	ret = devm_request_threaded_irq(uport->dev, port->wakeup_irq, qcom_geni_serial_wakeup_isr,
					qcom_geni_serial_wakeup_thread,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT, "uart_wakeup", uport);
	if (ret) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "Failed to request wakeup IRQ: %d\n", ret);
		goto err_wakeup;
	}

	ret = dev_pm_set_wake_irq(&pdev->dev, port->wakeup_irq);
	if (ret)
		goto err_wakeup;

	return 0;

err_wakeup:
	device_set_wakeup_capable(&pdev->dev, false);
	return ret;
}

static int qcom_geni_serial_probe(struct platform_device *pdev)
{
	int ret = 0;
	int line;
	struct qcom_geni_serial_port *port;
	struct uart_port *uport;
	struct resource *res;
	int irq;
	struct uart_driver *drv;
	const struct qcom_geni_device_data *data;
	bool port_added = false;

	data = of_device_get_match_data(&pdev->dev);
	if (!data)
		return -EINVAL;

	if (data->console) {
		drv = &qcom_geni_console_driver;
		line = of_alias_get_id(pdev->dev.of_node, "serial");
	} else {
		drv = &qcom_geni_uart_driver;
		line = of_alias_get_id(pdev->dev.of_node, "serial");
		if (line == -ENODEV) /* compat with non-standard aliases */
			line = of_alias_get_id(pdev->dev.of_node, "hsuart");
	}

	port = get_port_from_line(line, data->console);
	if (IS_ERR(port)) {
		dev_err(&pdev->dev, "Invalid line %d\n", line);
		return PTR_ERR(port);
	}

	uport = &port->uport;
	/* Don't allow 2 drivers to access the same port */
	if (uport->private_data)
		return -ENODEV;

	uport->dev = &pdev->dev;
	port->dev_data = data;
	port->se.dev = &pdev->dev;
	port->se.wrapper = dev_get_drvdata(pdev->dev.parent);

	ret = port->dev_data->geni_serial_pwr_rsc_init(uport);
	if (ret)
		return ret;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		ret = -EINVAL;
		goto error;
	}

	uport->mapbase = res->start;

	port->tx_fifo_depth = DEF_FIFO_DEPTH_WORDS;
	port->rx_fifo_depth = DEF_FIFO_DEPTH_WORDS;
	port->tx_fifo_width = DEF_FIFO_WIDTH_BITS;

	if (!data->console) {
		port->rx_buf = devm_kzalloc(uport->dev,
					    DMA_RX_BUF_SIZE, GFP_KERNEL);
		if (!port->rx_buf) {
			ret = -ENOMEM;
			goto error;
		}
	}

	port->name = devm_kasprintf(uport->dev, GFP_KERNEL,
			"qcom_geni_serial_%s%d",
			uart_console(uport) ? "console" : "uart", uport->line);
	if (!port->name) {
		ret = -ENOMEM;
		goto error;
	}

	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		ret = irq;
		goto error;
	}

	uport->irq = irq;
	uport->has_sysrq = IS_ENABLED(CONFIG_SERIAL_QCOM_GENI_CONSOLE);

	if (!data->console)
		port->wakeup_irq = platform_get_irq_optional(pdev, 1);

	atomic_set(&port->wakeup_ref_held, 0);
	atomic_set(&port->wakeup_irq_enabled, 0);
	atomic_set(&port->main_irq_enabled, 0);
	atomic_set(&port->sys_manual_resumed, 0);
	mutex_init(&port->resource_lock);

	/* Initialize data dump control (non-console/DMA mode only uses it) */
	spin_lock_init(&port->data_dump_lock);
	if (!data->console)
		port->max_data_dump_size = DEFAULT_MAX_DATA_DUMP_SIZE;

	if (of_property_read_bool(pdev->dev.of_node, "rx-tx-swap"))
		port->rx_tx_swap = true;

	if (of_property_read_bool(pdev->dev.of_node, "cts-rts-swap"))
		port->cts_rts_swap = true;

	/* Read oversampling configuration from DT */
	port->oversampling_10x =
		of_property_read_bool(pdev->dev.of_node, "qcom,oversampling-10x");
	if (port->oversampling_10x)
		UART_INFO_LOG(LOG_LVL_INFO, &pdev->dev, "10x oversampling enabled\n");

	port->private_data.drv = drv;
	uport->private_data = &port->private_data;
	platform_set_drvdata(pdev, port);

	irq_set_status_flags(uport->irq, IRQ_NOAUTOEN);
	ret = devm_request_irq(uport->dev, uport->irq, qcom_geni_serial_isr,
			IRQF_TRIGGER_HIGH, port->name, uport);
	if (ret) {
		dev_err(uport->dev, "Failed to get IRQ ret %d\n", ret);
		goto error;
	}

	uport->rs485_config = qcom_geni_rs485_config;
	uport->rs485_supported = qcom_geni_rs485_supported;

	devm_pm_runtime_enable(port->se.dev);

	/*
	 * Do not force the device active here: leaving it RPM_SUSPENDED keeps the
	 * SE clocks off when the port is never opened. The "hold active while the
	 * port is open" decision is made per-open in startup()/shutdown()
	 * (pm_runtime_forbid on open, pm_runtime_allow on close), not at probe.
	 */

	ret = uart_get_rs485_mode(uport);
	if (ret)
		goto error;
	ret = uart_add_one_port(drv, uport);
	if (ret)
		goto error;
	port_added = true;

	if (port->wakeup_irq > 0) {
		ret = qcom_geni_serial_setup_wakeup_irq(pdev, uport);
		if (ret)
			goto error;
	}

	ret = device_create_file(&pdev->dev, &dev_attr_uart_log_level);
	if (ret)
		UART_ERR_LOG(LOG_LVL_ERROR, &pdev->dev,
			     "Failed to create uart_log_level sysfs entry ret:%d\n", ret);

	/* Only create max_dump_size and error_code sysfs for non-console (DMA mode) */
	if (!data->console) {
		ret = device_create_file(&pdev->dev, &dev_attr_uart_max_dump_size);
		if (ret)
			UART_ERR_LOG(LOG_LVL_ERROR, &pdev->dev,
				     "Failed to create uart_max_dump_size sysfs entry ret:%d\n",
				     ret);

		ret = device_create_file(&pdev->dev, &dev_attr_uart_error_code);
		if (ret)
			UART_ERR_LOG(LOG_LVL_ERROR, &pdev->dev,
				     "Failed to create uart_error_code sysfs entry ret:%d\n",
				     ret);
	}

	UART_INFO_LOG(LOG_LVL_INFO, &pdev->dev,
		      "Probe complete - line=%d, irq=%d, wakeup_irq=%d, mode=%d, console=%d\n",
		      uport->line, uport->irq, port->wakeup_irq,
		      port->dev_data->mode, port->dev_data->console);

	return 0;

error:
	if (port_added)
		uart_remove_one_port(drv, uport);
	if (!data->console)
		ida_free(&port_ida, uport->line);
	if (port->pd_list)
		dev_pm_domain_detach_list(port->pd_list);
	return ret;
}

static void qcom_geni_serial_remove(struct platform_device *pdev)
{
	struct qcom_geni_serial_port *port = platform_get_drvdata(pdev);
	struct uart_port *uport = &port->uport;
	struct uart_driver *drv = port->private_data.drv;

	UART_DBG_LOG(LOG_LVL_DEBUG, &pdev->dev, "Entry - Remove begin, line=%d\n", uport->line);

	device_remove_file(&pdev->dev, &dev_attr_uart_log_level);

	/* Only remove max_dump_size and error_code sysfs for non-console */
	if (!port->dev_data->console) {
		device_remove_file(&pdev->dev, &dev_attr_uart_max_dump_size);
		device_remove_file(&pdev->dev, &dev_attr_uart_error_code);
	}
	if (port->wakeup_irq > 0) {
		dev_pm_clear_wake_irq(&pdev->dev);
		device_init_wakeup(&pdev->dev, false);
	}
	ida_free(&port_ida, uport->line);
	uart_remove_one_port(drv, &port->uport);
	dev_pm_domain_detach_list(port->pd_list);
	mutex_destroy(&port->resource_lock);

	UART_DBG_LOG(LOG_LVL_DEBUG, &pdev->dev, "Remove complete\n");
}

static int qcom_geni_serial_runtime_suspend(struct device *dev)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);
	struct uart_port *uport = &port->uport;
	int ret = 0;
	bool suspended = uport->suspended;
	bool tx_active = false;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Entry - Runtime suspend: usage_count=%d suspended=%d setup=%d\n",
		     atomic_read(&dev->power.usage_count), suspended, port->setup);

	if (qcom_geni_serial_port_ready(port)) {
		u32 geni_status;

		ret = qcom_geni_serial_wait_for_transfers_inflight(uport);
		if (ret) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime suspend: transfers inflight, deferring: %d\n", ret);
			return ret;
		}

		/*
		 * Only the register state that needs mutual exclusion (the RFR
		 * write and the geni_status read/decision, to avoid a race with
		 * start_tx) is done under the port lock. The poll-heavy
		 * stop_rx_dma()/stop_tx() calls below -- which busy-wait via
		 * udelay() loops of up to poll_timeout_us, exceeding a second at
		 * low baud rates -- run outside the lock so local IRQs are not
		 * disabled for that long on every autosuspend cycle.
		 */
		uart_port_lock_irq(uport);
		suspended = uport->suspended;
		if (!suspended) {
			writel(UART_MANUAL_RFR_EN | UART_RFR_NOT_READY,
			       uport->membase + SE_UART_MANUAL_RFR);
			if (port->uart_error == UART_ERROR_DEFAULT)
				qcom_geni_update_uart_error_code(port, UART_ERROR_FLOW_OFF);
			UART_INFO_LOG(LOG_LVL_INFO, uport->dev,
				     "Runtime suspend: flow OFF (manual_rfr=0x%lx)\n",
				     UART_MANUAL_RFR_EN | UART_RFR_NOT_READY);
			/*
			 * Ensure that the manual flow on writes go through before
			 * doing a stop_rx.
			 */
			mb();
			geni_status = readl(uport->membase + SE_GENI_STATUS);
			tx_active = geni_status & M_GENI_CMD_ACTIVE;
		}
		uart_port_unlock_irq(uport);

		if (suspended) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime suspend: skip HW ops (sys-suspend path)\n");
			goto skip_hw;
		}

		/*
		 * Disable the main IRQ FIRST. disable_irq() is synchronous and
		 * waits for any in-flight ISR to return, so the stop_rx_dma()/
		 * stop_tx() calls below cannot race the ISR mutating rx_dma_addr
		 * or issuing SE cancel/abort commands. stop_rx_dma() polls the SE
		 * status registers directly, so it works with the IRQ disabled.
		 */
		qcom_geni_serial_disable_main_irq(uport, "runtime suspend");

		__qcom_geni_serial_stop_rx_dma(uport);
		if (tx_active)
			__qcom_geni_serial_stop_tx_dma(uport);

		/*
		 * RFR register write is safe without uart_port_lock because
		 * uport->irq is disabled above - ISR cannot race here.
		 */
		writel(UART_MANUAL_RFR_EN | UART_RFR_READY,
		       uport->membase + SE_UART_MANUAL_RFR);
		writel(0, uport->membase + SE_UART_MANUAL_RFR);
		if (port->uart_error == UART_ERROR_FLOW_OFF)
			qcom_geni_update_uart_error_code(port, UART_ERROR_DEFAULT);
		/*
		 * Ensure that the manual flow on writes go through.
		 */
		mb();
		UART_INFO_LOG(LOG_LVL_INFO, uport->dev,
			     "Runtime suspend: flow ON, manual RFR override released=0x%x\n",
			     readl(uport->membase + SE_UART_MANUAL_RFR));
	}
skip_hw:

	if (port->dev_data->geni_serial_switch_power_state) {
		ret = port->dev_data->geni_serial_switch_power_state(uport, false);
		/*
		 * Clear sys_manual_resumed unconditionally here, not only inside the
		 * port_ready() block above - the flag tracks clock state, not port
		 * setup state, and the clock-off call right below always runs. A
		 * port that has never completed its first open takes the skip_hw
		 * path (port_ready() is false while port->setup is still 0), which
		 * would otherwise leave the flag desynced from the HW it describes.
		 */
		if (atomic_xchg(&port->sys_manual_resumed, 0))
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime suspend: cleared manual_resumed flag\n");
	}

	if (ret) {
		/* Power state switch failed - undo IRQ changes to stay consistent */
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_RESOURCES_OFF_FAIL);
		if (qcom_geni_serial_port_ready(port) && !suspended) {
			qcom_geni_serial_enable_main_irq(uport, "runtime suspend failed, restore");
			/*
			 * Device stays RPM_ACTIVE on error, so runtime_resume (the
			 * sole owner of start_rx_dma) will not fire to re-arm RX.
			 * Restart it here so RX is not left permanently dead.
			 */
			uart_port_lock_irq(uport);
			qcom_geni_serial_start_rx_dma(uport);
			uart_port_unlock_irq(uport);
		}
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "Runtime suspend failed: %d\n", ret);
		return ret;
	}

	if (qcom_geni_serial_has_wakeup_irq(port)) {
		/*
		 * Only arm the wakeup IRQ when the port is open (BT ON).
		 * When the port is closed (BT OFF), GPIO27 may float or glitch
		 * causing spurious falling edges - enabling the IRQ here would
		 * cause the wakeup thread to fire continuously and incorrectly
		 * hold the device active via pm_runtime_forbid() with nobody to
		 * release it via pm_runtime_allow().
		 */
		if (tty_port_initialized(&uport->state->port)) {
			if (atomic_cmpxchg(&port->wakeup_irq_enabled, 0, 1) == 0) {
				UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Wakeup IRQ enabled\n");
				enable_irq(port->wakeup_irq);
			}
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime suspend: wakeup_irq=%d enabled (runtime wakeup)\n",
				     port->wakeup_irq);
		} else {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime suspend: wakeup_irq=%d skip (port closed)\n",
				     port->wakeup_irq);
		}
	}

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Runtime suspend complete: clocks off, usage_count=%d\n",
		     atomic_read(&dev->power.usage_count));

	return ret;
}

static int qcom_geni_serial_runtime_resume(struct device *dev)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);
	struct uart_port *uport = &port->uport;
	int ret = 0;
	u32 m_irq, s_irq;
	bool manual_resumed;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Entry - Runtime resume: usage_count=%d suspended=%d setup=%d\n",
		     atomic_read(&dev->power.usage_count), uport->suspended, port->setup);

	if (qcom_geni_serial_has_wakeup_irq(port)) {
		/*
		 * If the wakeup thread fired, it already disabled the IRQ and
		 * cleared wakeup_irq_enabled - nothing to do. If this resume was
		 * from sysfs echo on (thread never ran), the IRQ is still enabled;
		 * disable it here. cmpxchg guards against the deadlock case where
		 * the thread's pm_runtime_forbid drove this very resume.
		 */
		if (atomic_cmpxchg(&port->wakeup_irq_enabled, 1, 0) == 1) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Wakeup IRQ disabled\n");
			disable_irq(port->wakeup_irq);
		}
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "Runtime resume: usage=%d ref_held=%d\n",
			     pm_runtime_active(uport->dev), atomic_read(&port->wakeup_ref_held));
	}

	/* After the disable_irq() above: it waits on the wakeup thread */
	mutex_lock(&port->resource_lock);

	/* Re-read: both blocking calls above can outlast the flag's validity */
	manual_resumed = atomic_read(&port->sys_manual_resumed);

	if (port->dev_data->geni_serial_switch_power_state && !manual_resumed)
		ret = port->dev_data->geni_serial_switch_power_state(uport, true);
	else if (manual_resumed)
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "Runtime resume: skip RESOURCES ON (manual_resumed already)\n");

	if (ret) {
		/* Unlock: the re-armed wakeup IRQ re-enters via pm_runtime_forbid() */
		mutex_unlock(&port->resource_lock);
		/* Power-on failed - restore wakeup IRQ so device stays wakeable */
		qcom_geni_update_uart_error_code(port, UART_ERROR_SE_RESOURCES_ON_FAIL);
		if (qcom_geni_serial_has_wakeup_irq(port)) {
			if (atomic_cmpxchg(&port->wakeup_irq_enabled, 0, 1) == 0) {
				UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "Wakeup IRQ enabled\n");
				enable_irq(port->wakeup_irq);
			}
		}
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "Runtime resume failed: %d\n", ret);
		return ret;
	}

	if (qcom_geni_serial_port_ready(port)) {
		/*
		 * runtime_resume() is the single owner of enable_irq(uport->irq)
		 * and RX-DMA restart. This path runs on both pure runtime resumes
		 * (echo on / wakeup IRQ) and on the manual call from system resume
		 * when force_resume() skipped the callback (Client-idle case). Run HW
		 * ops unconditionally here - do not gate on uport->suspended, which
		 * would mask IRQ and stop RX after system-resume-from-Client-idle.
		 *
		 * IRQ status read/clear is safe without uart_port_lock because
		 * uport->irq is still disabled at this point (runtime_suspend or
		 * system suspend disabled it before clocks went off).
		 *
		 * main_irq_enabled is an atomic cmpxchg guard, so a second call
		 * to qcom_geni_serial_enable_main_irq() -- e.g. from startup()'s
		 * pm_runtime_resume_and_get() re-entering here while the system
		 * resume path already enabled the IRQ manually -- is a no-op
		 * instead of an "Unbalanced enable for IRQ" warning.
		 */
		if (atomic_read(&port->main_irq_enabled)) {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime resume: IRQ already enabled (manual_resumed=%d)\n",
				     manual_resumed);
		} else {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "Runtime resume: enable_irq (suspended=%d irq=%d)\n",
				     uport->suspended, uport->irq);

			m_irq = readl(uport->membase + SE_GENI_M_IRQ_STATUS);
			s_irq = readl(uport->membase + SE_GENI_S_IRQ_STATUS);
			if (m_irq)
				writel(m_irq, uport->membase + SE_GENI_M_IRQ_CLEAR);
			if (s_irq)
				writel(s_irq, uport->membase + SE_GENI_S_IRQ_CLEAR);

			qcom_geni_serial_enable_main_irq(uport, "runtime resume");
		}

		/*
		 * Tear down any still-active RX DMA before taking the port lock,
		 * so the lock is only held for the short register writes that
		 * issue the new start command, not for stop_rx_dma()'s internal
		 * busy-wait polling.
		 */
		if (qcom_geni_serial_secondary_active(uport))
			__qcom_geni_serial_stop_rx_dma(uport);
		uart_port_lock_irq(uport);
		qcom_geni_serial_start_rx_dma(uport);
		uart_port_unlock_irq(uport);

		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "Runtime resume complete: clocks on, usage_count=%d\n",
			     atomic_read(&dev->power.usage_count));
	}

	mutex_unlock(&port->resource_lock);

	return ret;
}

static int qcom_geni_serial_suspend(struct device *dev)
{
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);
	struct uart_port *uport = &port->uport;
	struct qcom_geni_private_data *private_data = uport->private_data;
	int ret;
	int power_off_ret;
	bool clocks_turned_on = false;
	bool was_manual_resumed;
	bool irq_disabled_here = false;
	bool lock_held = false;

	was_manual_resumed = atomic_read(&port->sys_manual_resumed);

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Entry - System suspend: rpm_active=%d suspended=%d manual_resumed=%d usage_count=%d\n",
		     pm_runtime_active(dev), uport->suspended,
		     was_manual_resumed, atomic_read(&dev->power.usage_count));

	if (uart_console(uport))
		geni_icc_set_bw(&port->se);

	/*
	 * Disable the IRQ before calling uart_suspend_port() to prevent
	 * spurious interrupt firing. Only call if device is currently
	 * runtime-active - if already runtime-suspended, runtime_suspend()
	 * has already called disable_irq() and we must not double-disable.
	 *
	 * Special case: if the previous system resume manually resumed HW
	 * (Client-idle case, sys_manual_resumed=true) the PM framework
	 * state is still RPM_SUSPENDED, but the IRQ is enabled. Use the
	 * flag to detect this and call disable_irq().
	 */
	if (!uart_console(uport) && (pm_runtime_active(dev) || was_manual_resumed)) {
		qcom_geni_serial_disable_main_irq(uport, "system suspend");
		irq_disabled_here = true;
		atomic_set(&port->sys_manual_resumed, 0);
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "System suspend: disable_irq (rpm_active=%d manual_resumed=%d)\n",
			     pm_runtime_active(dev), was_manual_resumed);
	} else if (!uart_console(uport)) {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "System suspend: skip disable_irq (rpm_active=%d manual_resumed=%d)\n",
			     pm_runtime_active(dev), was_manual_resumed);
	}

	/*
	 * uart_suspend_port() calls stop_tx(), stop_rx() and tx_empty()
	 * unconditionally when tty_port_initialized()=true (port is open).
	 * These access QUP registers.
	 *
	 * Ensure QUP resources are in a known-good state before
	 * uart_suspend_port() runs, and release them after.
	 *
	 * Two sub-cases:
	 * 1. was_manual_resumed=false: clocks are OFF (runtime_suspend gated
	 *    them) - turn ON now, uart_suspend_port(), turn OFF after.
	 * 2. was_manual_resumed=true: clocks are already ON from manual
	 *    runtime_resume() - skip turn-on (avoids double vote), but
	 *    still turn OFF after to release that existing vote before sleep.
	 *
	 * geni_serial_switch_power_state is optional (NULL on e.g. sa8255p);
	 * only enter this block when it exists, matching every other caller.
	 */
	if (!uart_console(uport) && port->setup &&
	    pm_runtime_status_suspended(dev) &&
	    port->dev_data->geni_serial_switch_power_state) {
		mutex_lock(&port->resource_lock);
		lock_held = true;
		if (!was_manual_resumed) {
			ret = port->dev_data->geni_serial_switch_power_state(uport, true);
			if (ret) {
				mutex_unlock(&port->resource_lock);
				lock_held = false;
				UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
					     "System suspend: clock-on failed: %d\n", ret);
				if (irq_disabled_here)
					qcom_geni_serial_enable_main_irq
						(uport, "system suspend clock-on failed");
				return ret;
			}
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "System suspend: clocks turned on for uart_suspend_port\n");
		} else {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "System suspend: clocks already on (manual_resumed)\n");
		}
		clocks_turned_on = true;
	}

	/* uart_suspend_port() -> shutdown() -> pm_runtime_allow() re-enters this */
	if (lock_held) {
		mutex_unlock(&port->resource_lock);
		lock_held = false;
	}

	ret = uart_suspend_port(private_data->drv, uport);

	if (clocks_turned_on) {
		power_off_ret = 0;
		mutex_lock(&port->resource_lock);
		lock_held = true;
		/*
		 * A runtime resume may have re-voted the SE on while the lock was
		 * dropped; do not revoke a vote that path now owns.
		 */
		if (pm_runtime_status_suspended(dev)) {
			power_off_ret =
				port->dev_data->geni_serial_switch_power_state(uport, false);
			if (power_off_ret)
				UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
					     "System suspend: clock-off failed: %d\n",
					     power_off_ret);
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "System suspend: clocks gated after uart_suspend_port\n");
		}
	}

	/* pm_runtime_force_suspend() below can re-enter runtime_suspend() */
	if (lock_held) {
		mutex_unlock(&port->resource_lock);
		lock_held = false;
	}

	if (ret) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev, "System suspend failed: %d\n", ret);
		/*
		 * Undo the disable_irq() called above - disable_irq may have been
		 * called because sys_manual_resumed was set (device was
		 * manually resumed, framework still RPM_SUSPENDED).
		 * pm_runtime_active() would be false in that case and the IRQ
		 * would be left unbalanced.
		 */
		if (irq_disabled_here)
			qcom_geni_serial_enable_main_irq(uport, "system suspend failed");
		return ret;
	}

	if (!console_suspend_enabled && uart_console(uport))
		return 0;

	ret = pm_runtime_force_suspend(dev);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "System suspend: complete force_suspend=%d rpm_status=%d usage_count=%d\n",
		     ret, pm_runtime_status_suspended(dev), atomic_read(&dev->power.usage_count));
	return ret;
}

static int qcom_geni_serial_resume(struct device *dev)
{
	int ret;
	int icc_ret;
	struct qcom_geni_serial_port *port = dev_get_drvdata(dev);
	struct uart_port *uport = &port->uport;
	struct qcom_geni_private_data *private_data = uport->private_data;
	bool did_manual_resume = false;

	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "Entry - System resume (rpm_status_suspended=%d manual_resumed=%d)\n",
		     pm_runtime_status_suspended(dev), atomic_read(&port->sys_manual_resumed));

	ret = pm_runtime_force_resume(dev);
	UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
		     "System resume: force_resume rpm_status_suspended=%d usage_count=%d\n",
		     pm_runtime_status_suspended(dev), atomic_read(&dev->power.usage_count));
	if (ret) {
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
			     "pm_runtime_force_resume failed: %d\n", ret);
		return ret;
	}

	/*
	 * pm_runtime_force_resume() is a no-op when needs_force_resume=0,
	 * which happens when the device was already runtime-suspended before
	 * system suspend (Client-idle case) - pm_runtime_force_suspend() never
	 * ran, so the flag was never set, and the HW is still gated.
	 * Resume manually and re-register the device as RPM_ACTIVE.
	 *
	 * pm_runtime_set_active() requires disable_depth > 0 to succeed.
	 * Call pm_runtime_disable() first, then re-enable AFTER
	 * uart_resume_port() clears uport->suspended. This ensures that
	 * the idle-triggered runtime_suspend() fires with suspended=0 and
	 * calls disable_irq(), keeping the IRQ depth balanced across cycles.
	 */
	if (pm_runtime_status_suspended(dev)) {
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "System resume: force_resume no-op, manually resuming HW\n");
		/*
		 * pm_runtime_force_resume() has already re-enabled runtime PM.
		 * Disable it now before manually invoking the callbacks so the
		 * PM core cannot schedule a concurrent runtime_resume() while
		 * the framework state is still RPM_SUSPENDED but HW is on.
		 * Without this, a racing startup() -> pm_runtime_resume_and_get()
		 * would re-enter the runtime_resume() callback concurrently -
		 * the callbacks are not re-entrant against the PM core.
		 * pm_runtime_enable() is called after the re-gate so the PM core
		 * resumes scheduling only once HW and framework state are both OFF.
		 *
		 * Guard with !uart_console: console ports never enter the re-gate
		 * block (did_manual_resume && !uart_console), so pm_runtime_enable
		 * would never be called, leaving disable_depth stuck at 1.
		 */
		if (!uart_console(uport))
			pm_runtime_disable(dev);
		ret = qcom_geni_serial_runtime_resume(dev);
		if (ret) {
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "System resume: manual runtime_resume failed: %d\n",
				     ret);
			if (!uart_console(uport))
				pm_runtime_enable(dev);
			return ret;
		}
		did_manual_resume = true;
		/*
		 * Do NOT call pm_runtime_set_active() here. It internally calls
		 * rpm_get_suppliers() which votes ICC/interconnect supplier paths
		 * active outside the normal rpm_resume()/rpm_suspend() pairing.
		 * These votes persist into the next system suspend and conflict
		 * with the RSC sleep sequence, causing a NOC fatal error.
		 *
		 * Instead, track the manual resume with a driver flag and let
		 * the PM framework state stay RPM_SUSPENDED. The next system
		 * suspend will see pm_runtime_active()=false and skip disable_irq
		 */
		atomic_set(&port->sys_manual_resumed, 1);
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
			     "System resume: manual resume done, HW active\n");
	}

	ret = uart_resume_port(private_data->drv, uport);
	if (uart_console(uport)) {
		icc_ret = geni_icc_set_bw(&port->se);
		if (icc_ret)
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "System resume: geni_icc_set_bw failed: %d\n", icc_ret);
	}

	/*
	 * Paired with the disable_irq() in qcom_geni_serial_suspend(). The
	 * atomic cmpxchg guard in qcom_geni_serial_enable_main_irq() makes
	 * this a no-op if runtime_resume() (invoked above, either via
	 * force_resume or the manual Client-idle path) already enabled the IRQ,
	 * so it is always safe to call here for the non-console case.
	 */
	if (!uart_console(uport))
		qcom_geni_serial_enable_main_irq(uport, "system resume");

	/*
	 * Client-idle case: the device was runtime-suspended (client 'echo auto')
	 * before system suspend, and we manually resumed the HW only so
	 * uart_resume_port() above could do its register access (startup/
	 * set_mctrl/start_tx). Now that it is done, gate the HW back OFF to honor
	 * the client's earlier autosuspend request instead of leaving clocks on
	 * until the next echo toggle.
	 *
	 * Invoke the runtime_suspend callback directly (symmetric with the manual
	 * runtime_resume above). It disables the main IRQ, stops RX/TX, powers the
	 * SE off, re-arms the wakeup IRQ and clears sys_manual_resumed - landing in
	 * exactly the same state a normal 'echo auto' leaves behind, with framework
	 * (RPM_SUSPENDED) and HW (off) now consistent. pm_runtime_set_active() is
	 * still never called, so no persistent ICC supplier vote / NOC issue.
	 */
	if (did_manual_resume && !uart_console(uport)) {
		int rgret = qcom_geni_serial_runtime_suspend(dev);

		/*
		 * Re-enable runtime PM now that HW and framework state are
		 * consistent (both gated OFF by runtime_suspend above). The PM
		 * core can safely schedule callbacks again from this point.
		 */
		pm_runtime_enable(dev);
		if (rgret) {
			UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
				     "System resume: re-gate to autosuspend failed: %d\n", rgret);
			/*
			 * Re-gate failed - HW state is uncertain. Propagate the
			 * error so the caller knows resume did not complete cleanly.
			 */
			if (!ret)
				ret = rgret;
		} else {
			UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev,
				     "System resume: HW gated off, honoring client echo auto\n");
		}
	}

	if (ret)
		UART_ERR_LOG(LOG_LVL_ERROR, uport->dev,
			     "System resume failed: %d\n", ret);
	else
		UART_DBG_LOG(LOG_LVL_DEBUG, uport->dev, "System resume complete\n");

	return ret;
}

static const struct qcom_geni_device_data qcom_geni_console_data = {
	.console = true,
	.mode = GENI_SE_FIFO,
	.geni_serial_pwr_rsc_init = geni_serial_resource_init,
	.geni_serial_set_rate = geni_serial_set_rate,
	.geni_serial_switch_power_state = geni_serial_resource_state,
};

static const struct qcom_geni_device_data qcom_geni_uart_data = {
	.console = false,
	.mode = GENI_SE_DMA,
	.geni_serial_pwr_rsc_init = geni_serial_resource_init,
	.geni_serial_set_rate = geni_serial_set_rate,
	.geni_serial_switch_power_state = geni_serial_resource_state,
};

static const struct qcom_geni_device_data sa8255p_qcom_geni_console_data = {
	.console = true,
	.mode = GENI_SE_FIFO,
	.pd_data = {
		.pd_flags = PD_FLAG_DEV_LINK_ON,
		.pd_names = (const char*[]) { "power", "perf" },
		.num_pd_names = 2,
	},
	.geni_serial_pwr_rsc_init = geni_serial_pwr_init,
	.geni_serial_set_rate = geni_serial_set_level,
};

static const struct qcom_geni_device_data sa8255p_qcom_geni_uart_data = {
	.console = false,
	.mode = GENI_SE_DMA,
	.pd_data = {
		.pd_flags = PD_FLAG_DEV_LINK_ON,
		.pd_names = (const char*[]) { "power", "perf" },
		.num_pd_names = 2,
	},
	.geni_serial_pwr_rsc_init = geni_serial_pwr_init,
	.geni_serial_set_rate = geni_serial_set_level,
};

static const struct dev_pm_ops qcom_geni_serial_pm_ops = {
	SET_RUNTIME_PM_OPS(qcom_geni_serial_runtime_suspend,
			   qcom_geni_serial_runtime_resume, NULL)
	SYSTEM_SLEEP_PM_OPS(qcom_geni_serial_suspend, qcom_geni_serial_resume)
};

static const struct of_device_id qcom_geni_serial_match_table[] = {
	{
		.compatible = "qcom,sa8255p-geni-debug-uart",
		.data = &sa8255p_qcom_geni_console_data,
	},
	{
		.compatible = "qcom,geni-uart-hs",
		.data = &qcom_geni_uart_data,
	},
	{
		.compatible = "qcom,sa8255p-geni-uart",
		.data = &sa8255p_qcom_geni_uart_data,
	},
	{}
};
MODULE_DEVICE_TABLE(of, qcom_geni_serial_match_table);

static struct platform_driver qcom_geni_serial_platform_driver = {
	.remove = qcom_geni_serial_remove,
	.probe = qcom_geni_serial_probe,
	.driver = {
		.name = "qcom_geni_serial_msm",
		.of_match_table = qcom_geni_serial_match_table,
		.pm = &qcom_geni_serial_pm_ops,
	},
};

static int __init qcom_geni_serial_init(void)
{
	int ret;

	ret = console_register(&qcom_geni_console_driver);
	if (ret)
		return ret;

	ret = uart_register_driver(&qcom_geni_uart_driver);
	if (ret) {
		console_unregister(&qcom_geni_console_driver);
		return ret;
	}

	ret = platform_driver_register(&qcom_geni_serial_platform_driver);
	if (ret) {
		console_unregister(&qcom_geni_console_driver);
		uart_unregister_driver(&qcom_geni_uart_driver);
	}
	return ret;
}
module_init(qcom_geni_serial_init);

static void __exit qcom_geni_serial_exit(void)
{
	platform_driver_unregister(&qcom_geni_serial_platform_driver);
	console_unregister(&qcom_geni_console_driver);
	uart_unregister_driver(&qcom_geni_uart_driver);
}
module_exit(qcom_geni_serial_exit);

MODULE_DESCRIPTION("Serial driver for GENI based QUP cores");
MODULE_LICENSE("GPL");
