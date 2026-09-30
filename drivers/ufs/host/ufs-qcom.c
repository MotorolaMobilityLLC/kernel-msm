// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2013-2021, Linux Foundation. All rights reserved.
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/acpi.h>
#include <linux/time.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interconnect.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/bitfield.h>
#include <linux/platform_device.h>
#include <linux/phy/phy.h>
#include <linux/gpio/consumer.h>
#include <linux/reset-controller.h>
#include <linux/interconnect.h>
#include <linux/phy/phy-qcom-ufs.h>
#include <linux/clk/qcom.h>
#include <linux/devfreq.h>
#include <linux/pm_opp.h>
#include <linux/cpu.h>
#include <linux/blk-mq.h>
#include <linux/blk_types.h>
#include <linux/kobject.h>
#include <linux/thermal.h>
#include <linux/cpufreq.h>
#include <linux/debugfs.h>
#include <linux/pm_domain.h>
#include <linux/unaligned.h>
#include <trace/hooks/ufshcd.h>
#include <linux/ipc_logging.h>
#include <soc/qcom/minidump.h>
#if IS_ENABLED(CONFIG_SCHED_WALT)
#include <linux/sched/walt.h>
#endif
#include <linux/nvmem-consumer.h>

#include <soc/qcom/ice.h>

#include <ufs/ufshcd.h>
#include <ufs/unipro.h>
#include "ufs-qcom.h"
#define CREATE_TRACE_POINTS
#include "ufs-qcom-trace.h"
#include <ufs/ufshci.h>
#include <ufs/ufs_quirks.h>
#include <ufs/ufshcd-crypto-qti.h>

#define MCQ_QCFGPTR_MASK	GENMASK(7, 0)
#define MCQ_QCFGPTR_UNIT	0x200
#define MCQ_SQATTR_OFFSET(c) \
	((((c) >> 16) & MCQ_QCFGPTR_MASK) * MCQ_QCFGPTR_UNIT)
#define MCQ_QCFG_SIZE	0x40

#define UFS_DDR "ufs-ddr"
#define CPU_UFS "cpu-ufs"
#define MAX_PROP_SIZE		   50
#define VDDP_REF_CLK_MIN_UV        1200000
#define VDDP_REF_CLK_MAX_UV        1200000
#define VCCQ_DEFAULT_1_2V	1200000

#define UFS_QCOM_LOAD_MON_DLY_MS 5

#define	ANDROID_BOOT_DEV_MAX	30

#define	UFS_QCOM_IRQ_PRIME_MASK	0x80
#define	UFS_QCOM_IRQ_SLVR_MASK	0x0f
#define	UFS_QCOM_ESI_AFFINITY_MASK	0xf0

#define UFS_QCOM_BER_TH_DEF_G1_G4	0
#define UFS_QCOM_BER_TH_DEF_G5	3
#define UFS_QCOM_BER_TH_DEF_G6	3
/*
 * Default time window of PHY BER monitor in millisecond.
 * Can be overridden by MODULE CmdLine and MODULE sysfs node.
 */
#define UFS_QCOM_BER_DUR_DEF_MS	(60*60*1000)

static const struct ufs_eom_eye_mask_range ufs_eom_eye_mask_range_g6_hw_ver_7 = {
	.t_step_left = -4,
	.t_step_right = 4,
	.v_step_top = 13,
	.v_step_bottom = -13,
};

static const struct ufs_eom_coord rx_fom_eom_coords_g6_hw_ver_7[] = {
	[0] = { -4, 13, UFS_EOM_EYE_MASK_U, true },
	[1] = { -2, 13, UFS_EOM_EYE_MASK_U, true },
	[2] = { 2, 13, UFS_EOM_EYE_MASK_U, true },
	[3] = { 4, 13, UFS_EOM_EYE_MASK_U, true },
	[4] = { -4, 7, UFS_EOM_EYE_MASK_U, true },
	[5] = { -2, 7, UFS_EOM_EYE_MASK_U, true },
	[6] = { 2, 7, UFS_EOM_EYE_MASK_U, true },
	[7] = { 4, 7, UFS_EOM_EYE_MASK_U, true },
	[8] = { -4, -7, UFS_EOM_EYE_MASK_U, true },
	[9] = { -2, -7, UFS_EOM_EYE_MASK_U, true },
	[10] = { 2, -7, UFS_EOM_EYE_MASK_U, true },
	[11] = { 4, -7, UFS_EOM_EYE_MASK_U, true },
	[12] = { -4, -13, UFS_EOM_EYE_MASK_U, true },
	[13] = { -2, -13, UFS_EOM_EYE_MASK_U, true },
	[14] = { 2, -13, UFS_EOM_EYE_MASK_U, true },
	[15] = { 4, -13, UFS_EOM_EYE_MASK_U, true },
};

/* HW-tuned constants from PHY SVE team for HS-G6 RX FOM scoring. */
static const struct ufs_qcom_rx_fom_profile rx_fom_profile_g6_hw_ver_7 = {
	.eye_mask_range = &ufs_eom_eye_mask_range_g6_hw_ver_7,
	.coords = rx_fom_eom_coords_g6_hw_ver_7,
	.num_coords = ARRAY_SIZE(rx_fom_eom_coords_g6_hw_ver_7),
	.target_test_count = 0x3F,
	.coord_weight = 28,
	.eye_width_inside_mask_weight = 39,
	.eye_width_outside_mask_weight = 12,
	.eye_height_inside_mask_weight = 9,
	.eye_height_outside_mask_weight = 3,
	.weight_div = 10,
};

/* Max number of log pages */
#define UFS_QCOM_MAX_LOG_SZ	10
#define ufs_qcom_log_str(host, fmt, ...)	\
	do {	\
		if (host->ufs_ipc_log_ctx && host->dbg_en)	\
			ipc_log_string(host->ufs_ipc_log_ctx,	\
				       ",%d,"fmt, raw_smp_processor_id(), \
				       ##__VA_ARGS__);	\
	} while (0)

#define ufs_qcom_genpd_set_always_on(h) \
	 ((h)->flags |= GENPD_FLAG_ALWAYS_ON)
#define ufs_qcom_genpd_clear_always_on(h) \
	 ((h)->flags &= ~GENPD_FLAG_ALWAYS_ON)

enum {
	UFS_QCOM_CMD_SEND,
	UFS_QCOM_CMD_COMPL,
};

enum {
	UFS_QCOM_SYSFS_NONE,
	UFS_QCOM_SYSFS_S2R,
	UFS_QCOM_SYSFS_DEEPSLEEP,
};

static char android_boot_dev[ANDROID_BOOT_DEV_MAX];

static DEFINE_PER_CPU(struct freq_qos_request, qos_min_req);

static int ufsqcom_dump_regs(struct ufs_hba *hba, size_t offset, size_t len,
		     const char *prefix, void __iomem *base)
{
	u32 *regs;
	size_t pos;

	if (offset % 4 != 0 || len % 4 != 0) /* keep readl happy */
		return -EINVAL;

	regs = kzalloc(len, GFP_ATOMIC);
	if (!regs)
		return -ENOMEM;

	for (pos = 0; pos < len; pos += 4)
		regs[pos / 4] = readl(base + offset + pos);

	print_hex_dump(KERN_ERR, prefix,
		       len > 4 ? DUMP_PREFIX_OFFSET : DUMP_PREFIX_NONE,
			   16, 4, regs, len, false);

	kfree(regs);

	return 0;
}

enum {
	TSTBUS_UAWM,
	TSTBUS_UARM,
	TSTBUS_TXUC,
	TSTBUS_RXUC,
	TSTBUS_DFC,
	TSTBUS_TRLUT,
	TSTBUS_TMRLUT,
	TSTBUS_OCSC,
	TSTBUS_UTP_HCI,
	TSTBUS_COMBINED,
	TSTBUS_WRAPPER,
	TSTBUS_UNIPRO,
	TSTBUS_MAX,
};

#define QCOM_UFS_MAX_GEAR 6
#define QCOM_UFS_MAX_LANE 2

enum {
	MODE_MIN,
	MODE_PWM,
	MODE_HS_RA,
	MODE_HS_RB,
	MODE_MAX,
};

static const struct __ufs_qcom_bw_table {
	u32 mem_bw;
	u32 cfg_bw;
} ufs_qcom_bw_table[MODE_MAX + 1][QCOM_UFS_MAX_GEAR + 1][QCOM_UFS_MAX_LANE + 1] = {
	[MODE_MIN][0][0]		   = { 0,		0 }, /* Bandwidth values in KB/s */
	[MODE_PWM][UFS_PWM_G1][UFS_LANE_1] = { 922,		1000 },
	[MODE_PWM][UFS_PWM_G2][UFS_LANE_1] = { 1844,		1000 },
	[MODE_PWM][UFS_PWM_G3][UFS_LANE_1] = { 3688,		1000 },
	[MODE_PWM][UFS_PWM_G4][UFS_LANE_1] = { 7376,		1000 },
	[MODE_PWM][UFS_PWM_G5][UFS_LANE_1] = { 14752,		1000 },
	[MODE_PWM][UFS_PWM_G6][UFS_LANE_1] = { 29504,		1000 },
	[MODE_PWM][UFS_PWM_G1][UFS_LANE_2] = { 1844,		1000 },
	[MODE_PWM][UFS_PWM_G2][UFS_LANE_2] = { 3688,		1000 },
	[MODE_PWM][UFS_PWM_G3][UFS_LANE_2] = { 7376,		1000 },
	[MODE_PWM][UFS_PWM_G4][UFS_LANE_2] = { 14752,		1000 },
	[MODE_PWM][UFS_PWM_G5][UFS_LANE_2] = { 29504,		1000 },
	[MODE_PWM][UFS_PWM_G6][UFS_LANE_2] = { 59008,		1000 },
	[MODE_HS_RA][UFS_HS_G1][UFS_LANE_1] = { 127796,		1000 },
	[MODE_HS_RA][UFS_HS_G2][UFS_LANE_1] = { 255591,		1000 },
	[MODE_HS_RA][UFS_HS_G3][UFS_LANE_1] = { 1492582,	102400 },
	[MODE_HS_RA][UFS_HS_G4][UFS_LANE_1] = { 2915200,	204800 },
	[MODE_HS_RA][UFS_HS_G5][UFS_LANE_1] = { 5836800,	409600 },
	[MODE_HS_RA][UFS_HS_G6][UFS_LANE_1] = { 11673600,	819200 },
	[MODE_HS_RA][UFS_HS_G1][UFS_LANE_2] = { 255591,		1000 },
	[MODE_HS_RA][UFS_HS_G2][UFS_LANE_2] = { 511181,		1000 },
	[MODE_HS_RA][UFS_HS_G3][UFS_LANE_2] = { 1492582,	204800 },
	[MODE_HS_RA][UFS_HS_G4][UFS_LANE_2] = { 2915200,	409600 },
	[MODE_HS_RA][UFS_HS_G5][UFS_LANE_2] = { 5836800,	819200 },
	[MODE_HS_RA][UFS_HS_G6][UFS_LANE_2] = { 11673600,	1638400 },
	[MODE_HS_RB][UFS_HS_G1][UFS_LANE_1] = { 149422,		1000 },
	[MODE_HS_RB][UFS_HS_G2][UFS_LANE_1] = { 298189,		1000 },
	[MODE_HS_RB][UFS_HS_G3][UFS_LANE_1] = { 1492582,	102400 },
	[MODE_HS_RB][UFS_HS_G4][UFS_LANE_1] = { 2915200,	204800 },
	[MODE_HS_RB][UFS_HS_G5][UFS_LANE_1] = { 5836800,	409600 },
	[MODE_HS_RB][UFS_HS_G6][UFS_LANE_1] = { 11673600,	819200 },
	[MODE_HS_RB][UFS_HS_G1][UFS_LANE_2] = { 298189,		1000 },
	[MODE_HS_RB][UFS_HS_G2][UFS_LANE_2] = { 596378,		1000 },
	[MODE_HS_RB][UFS_HS_G3][UFS_LANE_2] = { 1492582,	204800 },
	[MODE_HS_RB][UFS_HS_G4][UFS_LANE_2] = { 2915200,	409600 },
	[MODE_HS_RB][UFS_HS_G5][UFS_LANE_2] = { 5836800,	819200 },
	[MODE_HS_RB][UFS_HS_G6][UFS_LANE_2] = { 11673600,	1638400 },
	[MODE_MAX][0][0]		    = { 15286272,	1638400 },
};

static const char *pa_tfs_error_count_attr_id_to_name(u32 id)
{
	switch (id) {
	case PA_TFS_FECERRORCOUNT:	return "PA_TFS_FECErrorCount";
	case PA_TFS_CRCERRORCOUNT:	return "PA_TFS_CRCErrorCount";
	case PA_TFS_FORMATERRORCOUNT:	return "PA_TFS_FormatErrorCount";
	case PA_TFS_RECERRORCOUNTL:	return "PA_TFS_RecErrorCountL";
	case PA_TFS_RECERRORCOUNTH:	return "PA_TFS_RecErrorCountH";
	default:			return "UNKNOWN";
	}
};

static const u32 pa_tfs_error_count_attr_id[] = {
	PA_TFS_FECERRORCOUNT,
	PA_TFS_CRCERRORCOUNT,
	PA_TFS_FORMATERRORCOUNT,
	PA_TFS_RECERRORCOUNTL,
	PA_TFS_RECERRORCOUNTH,
};

static struct ufs_qcom_host *ufs_qcom_hosts[MAX_UFS_QCOM_HOSTS];

static void ufs_qcom_get_default_testbus_cfg(struct ufs_qcom_host *host);
static unsigned long ufs_qcom_opp_freq_to_clk_freq(struct ufs_hba *hba,
						   unsigned long freq, char *name);
static int ufs_qcom_core_clk_ctrl(struct ufs_hba *hba, bool is_scale_up, unsigned long freq);
static void ufs_qcom_parse_limits(struct ufs_qcom_host *host);
static void ufs_qcom_parse_lpm(struct ufs_qcom_host *host);
static void ufs_qcom_parse_wb(struct ufs_qcom_host *host);
static void ufs_qcom_parse_ber_monitor(struct ufs_qcom_host *host);
static int ufs_qcom_set_dme_vs_core_clk_ctrl_max_freq_mode(struct ufs_hba *hba);
static int ufs_qcom_init_sysfs(struct ufs_hba *hba);
static int ufs_qcom_scale_clks(struct ufs_hba *hba, unsigned long freq, bool scale_up);
static int ufs_qcom_update_qos_constraints(struct qos_cpu_group *qcg,
					   enum constraint type);
static int ufs_qcom_unvote_qos_all(struct ufs_hba *hba);
static void ufs_qcom_parse_g4_workaround_flag(struct ufs_qcom_host *host);
static int ufs_qcom_mod_min_cpufreq(unsigned int cpu, s32 new_val);
static int ufs_qcom_config_shared_ice(struct ufs_qcom_host *host);
static int ufs_qcom_ber_threshold_set(const char *val, const struct kernel_param *kp);
static int ufs_qcom_ber_duration_set(const char *val, const struct kernel_param *kp);
static void ufs_qcom_ber_mon_init(struct ufs_hba *hba);
static void ufs_qcom_enable_vccq_proxy_vote(struct ufs_hba *hba);
static int ufs_qcom_link_recovery(struct ufs_hba *hba);

#ifdef CONFIG_DEBUG_FS
static const struct file_operations ufs_qcom_dump_regs_fops;
#endif

static s64 idle_time[UFS_QCOM_BER_MODE_MAX];
static ktime_t idle_start;
static bool crash_on_ber;
static bool override_ber_threshold;
static bool override_ber_duration;
static int ber_threshold = UFS_QCOM_BER_TH_DEF_G1_G4;
static int ber_mon_dur_ms = UFS_QCOM_BER_DUR_DEF_MS;

static struct ufs_qcom_ber_table ber_table[] = {
	[UFS_HS_DONT_CHANGE] = {UFS_QCOM_BER_MODE_G1_G4, UFS_QCOM_BER_TH_DEF_G1_G4},
	[UFS_HS_G1] = {UFS_QCOM_BER_MODE_G1_G4, UFS_QCOM_BER_TH_DEF_G1_G4},
	[UFS_HS_G2] = {UFS_QCOM_BER_MODE_G1_G4, UFS_QCOM_BER_TH_DEF_G1_G4},
	[UFS_HS_G3] = {UFS_QCOM_BER_MODE_G1_G4, UFS_QCOM_BER_TH_DEF_G1_G4},
	[UFS_HS_G4] = {UFS_QCOM_BER_MODE_G1_G4, UFS_QCOM_BER_TH_DEF_G1_G4},
	[UFS_HS_G5] = {UFS_QCOM_BER_MODE_G5, UFS_QCOM_BER_TH_DEF_G5},
	[UFS_HS_G6] = {UFS_QCOM_BER_MODE_G6, UFS_QCOM_BER_TH_DEF_G6},
};

module_param(crash_on_ber, bool, 0644);
MODULE_PARM_DESC(crash_on_ber, "Crash if PHY BER exceeds threshold. the default value is false");

static const struct kernel_param_ops ber_threshold_ops = {
	.set = ufs_qcom_ber_threshold_set,
	.get = param_get_int,
};

module_param_cb(ber_threshold, &ber_threshold_ops, &ber_threshold, 0644);
MODULE_PARM_DESC(ber_threshold, "Set UFS BER threshold, should be less than 16.\n"
								"The default value is 3 for G5/G6 and 0 for Non G5.");

static int ufs_qcom_ber_threshold_set(const char *val, const struct kernel_param *kp)
{
	unsigned int n;
	int ret;

	ret = kstrtou32(val, 0, &n);
	if (ret != 0 || n > (UFS_QCOM_EVT_LEN - 1))
		return -EINVAL;
	if (n)
		override_ber_threshold = true;
	else
		override_ber_threshold = false;

	return param_set_int(val, kp);
}

static const struct kernel_param_ops ber_duration_ops = {
	.set = ufs_qcom_ber_duration_set,
	.get = param_get_int,
};

module_param_cb(ber_duration_ms, &ber_duration_ops, &ber_mon_dur_ms, 0644);
MODULE_PARM_DESC(ber_duration_ms, "Set the duration of BER monitor window.\n"
								"The default value is 3600000(1 hour)");

static int ufs_qcom_ber_duration_set(const char *val, const struct kernel_param *kp)
{
	s64 n;

	if (kstrtos64(val, 0, &n))
		return -EINVAL;

	if (n)
		override_ber_duration = true;
	else
		override_ber_duration = false;

	return param_set_int(val, kp);
}

static inline bool ufs_qcom_no_ah8_while_pmc(struct ufs_hba *hba)
{
	struct ufs_pa_layer_attr *pwr_info = &hba->max_pwr_info.info;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;

	return host->hw_ver.major == 0x7 && host->hw_ver.minor <= 0x1 &&
	       host_pwr_cap->hs_tx_gear > UFS_HS_G5 &&
	       pwr_info->gear_tx > UFS_HS_G5;
}

/**
 * Checks if the populated CPUs are the same as the SoC's max CPUs.
 * Return: 1 if some CPUs are not populated (partial); 0 otherwise.
 */
static inline bool ufs_qcom_partial_cpu_found(struct ufs_qcom_host *host)
{
	return cpumask_weight(cpu_possible_mask) != host->max_cpus;
}

/**
 * ufs_qcom_is_genpd_supported - Check if Generic Power Domain (genpd) is supported
 * @hba: Pointer to the UFS host bus adapter structure
 *
 * Return: true if genpd is supported, false otherwise.
 */
static inline bool ufs_qcom_is_genpd_supported(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;

	if (host->hw_ver.major >= 0x6 && host->hw_ver.minor >= 0x2)
		host->phy_retention = true;

	return !(IS_ERR_OR_NULL(hba->dev->pm_domain) ||
		 IS_ERR_OR_NULL(phy->dev.parent) ||
		 IS_ERR_OR_NULL(phy->dev.parent->pm_domain));
}

/**
 * ufs_qcom_save_regs - read register value and save to memory for specified domain.
 * If it is a new domain which never been saved, allocate memory for it and add to list.
 * @host - ufs_qcom_host
 * @offset - register address offest
 * @len - length or size
 * @prefix - domain name
 */
static int ufs_qcom_save_regs(struct ufs_qcom_host *host, size_t offset, size_t len,
		     const char *prefix)
{
	struct ufs_qcom_regs *regs = NULL;
	struct list_head *head = &host->regs_list_head;
	unsigned int noio_flag;
	size_t pos;

	if (offset % 4 != 0 || len % 4 != 0)
		return -EINVAL;

	/* find the node if this register domain has been saved before */
	list_for_each_entry(regs, head, list)
		if (regs->prefix && !strcmp(regs->prefix, prefix))
			break;

	/* create a new node and add it to list if this domain never been written */
	if (&regs->list == head) {
		/* use memalloc_noio_save() here as GFP_ATOMIC should not be invoked
		 * in an IO error context
		 */
		noio_flag = memalloc_noio_save();
		regs = devm_kzalloc(host->hba->dev, sizeof(*regs), GFP_ATOMIC);
		if (!regs)
			goto out;
		regs->ptr = devm_kzalloc(host->hba->dev, len, GFP_ATOMIC);
		if (!regs->ptr)
			goto out;
		memalloc_noio_restore(noio_flag);
		regs->prefix = prefix;
		regs->len = len;
		list_add_tail(&regs->list, &host->regs_list_head);
	}

	for (pos = 0; pos < len; pos += 4) {
		if (offset == 0 &&
		    pos >= REG_UIC_ERROR_CODE_PHY_ADAPTER_LAYER &&
		    pos <= REG_UIC_ERROR_CODE_DME)
			continue;
		regs->ptr[pos / 4] = ufshcd_readl(host->hba, offset + pos);
	}
	return 0;

out:
	memalloc_noio_restore(noio_flag);
	return -ENOMEM;
}

static int ufs_qcom_save_testbus(struct ufs_qcom_host *host)
{
	struct ufs_qcom_regs *regs = NULL;
	struct list_head *head = &host->regs_list_head;
	int i, j;
	int nminor = 32, testbus_len = nminor * sizeof(u32);
	unsigned int noio_flag;
	char *prefix;

	for (j = 0; j < TSTBUS_MAX; j++) {
		switch (j) {
		case TSTBUS_UAWM:
			prefix = "TSTBUS_UAWM ";
			break;
		case TSTBUS_UARM:
			prefix = "TSTBUS_UARM ";
			break;
		case TSTBUS_TXUC:
			prefix = "TSTBUS_TXUC ";
			break;
		case TSTBUS_RXUC:
			prefix = "TSTBUS_RXUC ";
			break;
		case TSTBUS_DFC:
			prefix = "TSTBUS_DFC ";
			break;
		case TSTBUS_TRLUT:
			prefix = "TSTBUS_TRLUT ";
			break;
		case TSTBUS_TMRLUT:
			prefix = "TSTBUS_TMRLUT ";
			break;
		case TSTBUS_OCSC:
			prefix = "TSTBUS_OCSC ";
			break;
		case TSTBUS_UTP_HCI:
			prefix = "TSTBUS_UTP_HCI ";
			break;
		case TSTBUS_COMBINED:
			prefix = "TSTBUS_COMBINED ";
			break;
		case TSTBUS_WRAPPER:
			prefix = "TSTBUS_WRAPPER ";
			break;
		case TSTBUS_UNIPRO:
			prefix = "TSTBUS_UNIPRO ";
			break;
		default:
			prefix = "UNKNOWN ";
			break;
		}

		/* find the node if this register domain has been saved before */
		list_for_each_entry(regs, head, list)
			if (regs->prefix && !strcmp(regs->prefix, prefix))
				break;

		/* create a new node and add it to list if this domain never been written */
		if (&regs->list == head) {
			noio_flag = memalloc_noio_save();
			regs = devm_kzalloc(host->hba->dev, sizeof(*regs), GFP_ATOMIC);
			if (!regs)
				goto out;
			regs->ptr = devm_kzalloc(host->hba->dev, testbus_len, GFP_ATOMIC);
			if (!regs->ptr)
				goto out;
			memalloc_noio_restore(noio_flag);
			regs->prefix = prefix;
			regs->len = testbus_len;
			list_add_tail(&regs->list, &host->regs_list_head);
		}

		host->testbus.select_major = j;
		for (i = 0; i < nminor; i++) {
			host->testbus.select_minor = i;
			ufs_qcom_testbus_config(host);
			regs->ptr[i] = ufshcd_readl(host->hba, UFS_TEST_BUS);
		}
	}
	return 0;

out:
	memalloc_noio_restore(noio_flag);
	return -ENOMEM;
}

static void ufs_qcom_queue_fwork(struct ufs_qcom_host *host,
				 unsigned int delay_in_ms)
{
	if (host->cpufreq_dis || !host->ufs_qos ||
	    atomic_read(&host->therm_mitigation) ||
	    atomic_read(&host->fwork_queued))
		return;

	queue_delayed_work(host->ufs_qos->workq, &host->fwork,
			   msecs_to_jiffies(delay_in_ms));

	atomic_set(&host->fwork_queued, 1);
}

static inline void cancel_dwork_unvote_cpufreq(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err, i;

	if (host->cpufreq_dis)
		return;

	if (host->dbg_en)
		trace_ufs_fwork(atomic_read(&host->num_reqs_threshold),
						host->cur_freq_vote,
						true);

	cancel_delayed_work_sync(&host->fwork);
	atomic_set(&host->fwork_queued, 0);
#if IS_ENABLED(CONFIG_SCHED_WALT)
	if (host->esi_mask.bits[0] && host->enforce_high_irq_cpus)
		walt_unset_enforce_high_irq_cpus(&host->esi_mask);
	sched_set_boost(STORAGE_BOOST_DISABLE);
	if (host->dbg_en)
		trace_ufs_set_storage_boost(STORAGE_BOOST_DISABLE);
#endif

	if (!host->cur_freq_vote)
		return;
	atomic_set(&host->num_reqs_threshold, 0);

	for (i = 0; i < host->num_cpus; i++) {
		err = ufs_qcom_mod_min_cpufreq(host->cpu_info[i].first_cpu,
				       host->cpu_info[i].min_cpu_scale_freq);
	if (err < 0)
		dev_err(hba->dev, "fail set cpufreq-fmin_def %d\n", err);
	else
		host->cur_freq_vote = false;
		dev_dbg(hba->dev, "%s: err=%d,cpu=%u\n", __func__, err,
			host->cpu_info[i].first_cpu);
	}
}

static int ufs_qcom_get_pwr_dev_param(struct ufs_qcom_dev_params *qcom_param,
				      const struct ufs_pa_layer_attr *dev_max,
				      struct ufs_pa_layer_attr *agreed_pwr)
{
	int min_qcom_gear;
	int min_dev_gear;
	bool is_dev_sup_hs = false;
	bool is_qcom_max_hs = false;
	struct ufs_qcom_host *host =
		container_of(qcom_param, struct ufs_qcom_host, host_pwr_cap);

	if (dev_max->pwr_rx == FAST_MODE)
		is_dev_sup_hs = true;

	if (qcom_param->desired_working_mode == FAST) {
		is_qcom_max_hs = true;
		min_qcom_gear = min_t(u32, qcom_param->hs_rx_gear,
				      qcom_param->hs_tx_gear);
	} else {
		min_qcom_gear = min_t(u32, qcom_param->pwm_rx_gear,
				      qcom_param->pwm_tx_gear);
	}

	/*
	 * device doesn't support HS but qcom_param->desired_working_mode is
	 * HS, thus device and qcom_param don't agree
	 */
	if (!is_dev_sup_hs && is_qcom_max_hs) {
		pr_err("%s: failed to agree on power mode (device doesn't support HS but requested power is HS)\n",
			__func__);
		return -EOPNOTSUPP;
	} else if (is_dev_sup_hs && is_qcom_max_hs) {
		/*
		 * since device supports HS, it supports FAST_MODE.
		 * since qcom_param->desired_working_mode is also HS
		 * then final decision (FAST/FASTAUTO) is done according
		 * to qcom_params as it is the restricting factor
		 */
		agreed_pwr->pwr_rx = agreed_pwr->pwr_tx =
						qcom_param->rx_pwr_hs;
	} else {
		/*
		 * here qcom_param->desired_working_mode is PWM.
		 * it doesn't matter whether device supports HS or PWM,
		 * in both cases qcom_param->desired_working_mode will
		 * determine the mode
		 */
		agreed_pwr->pwr_rx = agreed_pwr->pwr_tx =
			qcom_param->rx_pwr_pwm;
	}

	/*
	 * we would like tx to work in the minimum number of lanes
	 * between device capability and vendor preferences.
	 * the same decision will be made for rx
	 */
	agreed_pwr->lane_tx = min_t(u32, dev_max->lane_tx,
						qcom_param->tx_lanes);
	agreed_pwr->lane_rx = min_t(u32, dev_max->lane_rx,
						qcom_param->rx_lanes);

	/* device maximum gear is the minimum between device rx and tx gears */
	min_dev_gear = min_t(u32, dev_max->gear_rx, dev_max->gear_tx);

	/*
	 * if both device capabilities and vendor pre-defined preferences are
	 * both HS or both PWM then set the minimum gear to be the chosen
	 * working gear.
	 * if one is PWM and one is HS then the one that is PWM get to decide
	 * what is the gear, as it is the one that also decided previously what
	 * pwr the device will be configured to.
	 */
	if ((is_dev_sup_hs && is_qcom_max_hs) ||
	    (!is_dev_sup_hs && !is_qcom_max_hs))
		agreed_pwr->gear_rx = agreed_pwr->gear_tx =
			min_t(u32, min_dev_gear, min_qcom_gear);
	else if (!is_dev_sup_hs)
		agreed_pwr->gear_rx = agreed_pwr->gear_tx = min_dev_gear;
	else
		agreed_pwr->gear_rx = agreed_pwr->gear_tx = min_qcom_gear;

	if (host->cap_hs_gear_max && is_qcom_max_hs)
		agreed_pwr->gear_rx = agreed_pwr->gear_tx = min_t(u32,
						agreed_pwr->gear_rx, host->cap_hs_gear_max);

	agreed_pwr->hs_rate = qcom_param->hs_rate;
	return 0;
}

static struct ufs_qcom_host *rcdev_to_ufs_host(struct reset_controller_dev *rcd)
{
	return container_of(rcd, struct ufs_qcom_host, rcdev);
}

static void ufs_qcom_dump_regs_wrapper(struct ufs_hba *hba, int offset, int len,
				       const char *prefix, void *priv)
{
	ufshcd_dump_regs(hba, offset, len * 4, prefix);
}

static int ufs_qcom_get_connected_tx_lanes(struct ufs_hba *hba, u32 *tx_lanes)
{
	int err = 0;

	err = ufshcd_dme_get(hba,
			UIC_ARG_MIB(PA_CONNECTEDTXDATALANES), tx_lanes);
	if (err)
		dev_err(hba->dev, "%s: couldn't read PA_CONNECTEDTXDATALANES %d\n",
				__func__, err);

	return err;
}

static int ufs_qcom_get_connected_rx_lanes(struct ufs_hba *hba, u32 *rx_lanes)
{
	int err = 0;

	err = ufshcd_dme_get(hba,
			UIC_ARG_MIB(PA_CONNECTEDRXDATALANES), rx_lanes);
	if (err)
		dev_err(hba->dev, "%s: couldn't read PA_CONNECTEDRXDATALANES %d\n",
				__func__, err);

	return err;
}

#ifdef CONFIG_SCSI_UFS_CRYPTO

static inline void ufs_qcom_ice_enable(struct ufs_qcom_host *host)
{
	int err = 0;

	if (host->hba->caps & UFSHCD_CAP_CRYPTO)
		err = qcom_ice_enable(host->ice);

	if (err) {
		dev_warn(
			host->hba->dev,
			"ICE could not be enabled err=%d. Disabling inline encryption support.\n",
			err);
		host->hba->caps &= ~UFSHCD_CAP_CRYPTO;
	}
}

static const struct blk_crypto_ll_ops ufs_qcom_crypto_ops; /* forward decl */

static int ufs_qcom_ice_init(struct ufs_qcom_host *host)
{
	struct ufs_hba *hba = host->hba;
	struct blk_crypto_profile *profile = &hba->crypto_profile;
	struct device *dev = hba->dev;
	struct qcom_ice *ice;
	union ufs_crypto_capabilities caps;
	union ufs_crypto_cap_entry cap;
	int err;
	int i;

	ice = devm_of_qcom_ice_get(dev);
	if (ice == ERR_PTR(-EOPNOTSUPP)) {
		dev_warn(dev, "Disabling inline encryption support\n");
		ice = NULL;
	}

	if (IS_ERR_OR_NULL(ice))
		return PTR_ERR_OR_ZERO(ice);

	host->ice = ice;

	/* Initialize the blk_crypto_profile */

	caps.reg_val = cpu_to_le32(ufshcd_readl(hba, REG_UFS_CCAP));

	/* The number of keyslots supported is (CFGC+1) */
	err = devm_blk_crypto_profile_init(dev, profile, caps.config_count + 1);
	if (err)
		return err;

	profile->ll_ops = ufs_qcom_crypto_ops;
	profile->max_dun_bytes_supported = 8;
	profile->key_types_supported = qcom_ice_get_supported_key_type(ice);
	profile->dev = dev;

	/*
	 * Currently this driver only supports AES-256-XTS.  All known versions
	 * of ICE support it, but to be safe make sure it is really declared in
	 * the crypto capability registers.  The crypto capability registers
	 * also give the supported data unit size(s).
	 */
	for (i = 0; i < caps.num_crypto_cap; i++) {
		cap.reg_val = cpu_to_le32(ufshcd_readl(hba,
						       REG_UFS_CRYPTOCAP +
						       i * sizeof(__le32)));
		if (cap.algorithm_id == UFS_CRYPTO_ALG_AES_XTS &&
		    cap.key_size == UFS_CRYPTO_KEY_SIZE_256)
			profile->modes_supported[BLK_ENCRYPTION_MODE_AES_256_XTS] |=
				cap.sdus_mask * 512;
	}

	hba->caps |= UFSHCD_CAP_CRYPTO;
	hba->quirks |= UFSHCD_QUIRK_CUSTOM_CRYPTO_PROFILE;
	return 0;
}

static inline int ufs_qcom_ice_resume(struct ufs_qcom_host *host)
{
	int err = 0;

	if (host->hba->caps & UFSHCD_CAP_CRYPTO)
		err = qcom_ice_resume(host->ice);

	if (err) {
		dev_warn(
			host->hba->dev,
			"ICE could not be resumed err=%d. Disabling inline encryption support.\n",
			err);
		host->hba->caps &= ~UFSHCD_CAP_CRYPTO;
	}

	return err;
}

static inline int ufs_qcom_ice_suspend(struct ufs_qcom_host *host)
{
	if (host->hba->caps & UFSHCD_CAP_CRYPTO)
		return qcom_ice_suspend(host->ice);

	return 0;
}

static int ufs_qcom_ice_keyslot_program(struct blk_crypto_profile *profile,
					const struct blk_crypto_key *key,
					unsigned int slot)
{
	struct ufs_hba *hba = ufs_hba_from_crypto_profile(profile);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err;

	ufshcd_hold(hba);
	err = qcom_ice_program_key(host->ice, slot, key);
	ufshcd_release(hba);
	return err;
}

static int ufs_qcom_ice_keyslot_evict(struct blk_crypto_profile *profile,
				      const struct blk_crypto_key *key,
				      unsigned int slot)
{
	struct ufs_hba *hba = ufs_hba_from_crypto_profile(profile);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err;

	ufshcd_hold(hba);
	err = qcom_ice_evict_key(host->ice, slot);
	ufshcd_release(hba);
	return err;
}

static int ufs_qcom_ice_derive_sw_secret(struct blk_crypto_profile *profile,
					 const u8 *eph_key, size_t eph_key_size,
					 u8 sw_secret[BLK_CRYPTO_SW_SECRET_SIZE])
{
	struct ufs_hba *hba = ufs_hba_from_crypto_profile(profile);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return qcom_ice_derive_sw_secret(host->ice, eph_key, eph_key_size,
					 sw_secret);
}

static int ufs_qcom_ice_import_key(struct blk_crypto_profile *profile,
				   const u8 *raw_key, size_t raw_key_size,
				   u8 lt_key[BLK_CRYPTO_MAX_HW_WRAPPED_KEY_SIZE])
{
	struct ufs_hba *hba = ufs_hba_from_crypto_profile(profile);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return qcom_ice_import_key(host->ice, raw_key, raw_key_size, lt_key);
}

static int ufs_qcom_ice_generate_key(struct blk_crypto_profile *profile,
				     u8 lt_key[BLK_CRYPTO_MAX_HW_WRAPPED_KEY_SIZE])
{
	struct ufs_hba *hba = ufs_hba_from_crypto_profile(profile);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return qcom_ice_generate_key(host->ice, lt_key);
}

static int ufs_qcom_ice_prepare_key(struct blk_crypto_profile *profile,
				    const u8 *lt_key, size_t lt_key_size,
				    u8 eph_key[BLK_CRYPTO_MAX_HW_WRAPPED_KEY_SIZE])
{
	struct ufs_hba *hba = ufs_hba_from_crypto_profile(profile);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return qcom_ice_prepare_key(host->ice, lt_key, lt_key_size, eph_key);
}

static const struct blk_crypto_ll_ops ufs_qcom_crypto_ops = {
	.keyslot_program	= ufs_qcom_ice_keyslot_program,
	.keyslot_evict		= ufs_qcom_ice_keyslot_evict,
	.derive_sw_secret	= ufs_qcom_ice_derive_sw_secret,
	.import_key		= ufs_qcom_ice_import_key,
	.generate_key		= ufs_qcom_ice_generate_key,
	.prepare_key		= ufs_qcom_ice_prepare_key,
};

#else

#define ufs_qcom_ice_program_key NULL

static inline void ufs_qcom_ice_enable(struct ufs_qcom_host *host)
{
}

static int ufs_qcom_ice_init(struct ufs_qcom_host *host)
{
	return 0;
}

static inline int ufs_qcom_ice_resume(struct ufs_qcom_host *host)
{
	return 0;
}

static inline int ufs_qcom_ice_suspend(struct ufs_qcom_host *host)
{
	return 0;
}
#endif

static int ufs_qcom_host_clk_get(struct device *dev,
		const char *name, struct clk **clk_out, bool optional)
{
	struct clk *clk;
	int err = 0;

	clk = devm_clk_get(dev, name);
	if (!IS_ERR(clk)) {
		*clk_out = clk;
		return 0;
	}

	err = PTR_ERR(clk);

	if (optional && err == -ENOENT) {
		*clk_out = NULL;
		return 0;
	}

	if (err != -EPROBE_DEFER)
		dev_err(dev, "failed to get %s err %d\n", name, err);

	return err;
}

static int ufs_qcom_host_clk_enable(struct device *dev,
		const char *name, struct clk *clk)
{
	int err = 0;

	err = clk_prepare_enable(clk);
	if (err)
		dev_err(dev, "%s: %s enable failed %d\n", __func__, name, err);

	return err;
}

static void ufs_qcom_disable_lane_clks(struct ufs_qcom_host *host)
{
	if (!host->is_lane_clks_enabled)
		return;

	if (host->tx_l1_sync_clk)
		clk_disable_unprepare(host->tx_l1_sync_clk);
	clk_disable_unprepare(host->tx_l0_sync_clk);
	if (host->rx_l1_sync_clk)
		clk_disable_unprepare(host->rx_l1_sync_clk);
	clk_disable_unprepare(host->rx_l0_sync_clk);

	host->is_lane_clks_enabled = false;
}

static int ufs_qcom_enable_lane_clks(struct ufs_qcom_host *host)
{
	int err;
	struct device *dev = host->hba->dev;

	if (host->is_lane_clks_enabled)
		return 0;

	err = ufs_qcom_host_clk_enable(dev, "rx_lane0_sync_clk",
		host->rx_l0_sync_clk);
	if (err)
		return err;

	err = ufs_qcom_host_clk_enable(dev, "tx_lane0_sync_clk",
		host->tx_l0_sync_clk);
	if (err)
		goto disable_rx_l0;

	if (host->hba->lanes_per_direction > 1) {
		err = ufs_qcom_host_clk_enable(dev, "rx_lane1_sync_clk",
			host->rx_l1_sync_clk);
		if (err)
			goto disable_tx_l0;

		/* The tx lane1 clk could be muxed, hence keep this optional */
		if (host->tx_l1_sync_clk) {
			err = ufs_qcom_host_clk_enable(dev, "tx_lane1_sync_clk",
					host->tx_l1_sync_clk);
			if (err)
				goto disable_rx_l1;
		}
	}

	host->is_lane_clks_enabled = true;

	return 0;

disable_rx_l1:
	clk_disable_unprepare(host->rx_l1_sync_clk);
disable_tx_l0:
	clk_disable_unprepare(host->tx_l0_sync_clk);
disable_rx_l0:
	clk_disable_unprepare(host->rx_l0_sync_clk);

	return err;
}

static int ufs_qcom_init_lane_clks(struct ufs_qcom_host *host)
{
	int err = 0;
	struct device *dev = host->hba->dev;

	if (has_acpi_companion(dev))
		return 0;

	err = ufs_qcom_host_clk_get(dev, "rx_lane0_sync_clk",
					&host->rx_l0_sync_clk, false);

	if (err) {
		dev_err(dev, "%s: failed to get rx_lane0_sync_clk, err %d\n",
				__func__, err);
		return err;
	}

	err = ufs_qcom_host_clk_get(dev, "tx_lane0_sync_clk",
					&host->tx_l0_sync_clk, false);
	if (err) {
		dev_err(dev, "%s: failed to get tx_lane0_sync_clk, err %d\n",
				__func__, err);
		return err;
	}

	/* In case of single lane per direction, don't read lane1 clocks */
	if (host->hba->lanes_per_direction > 1) {
		err = ufs_qcom_host_clk_get(dev, "rx_lane1_sync_clk",
			&host->rx_l1_sync_clk, false);

		if (err) {
			dev_err(dev, "%s: failed to get rx_lane1_sync_clk, err %d\n",
					__func__, err);
			return err;
		}

		err = ufs_qcom_host_clk_get(dev, "tx_lane1_sync_clk",
			&host->tx_l1_sync_clk, true);
	}

	return err;
}

static int ufs_qcom_link_startup_post_change(struct ufs_hba *hba)
{
	u32 tx_lanes;
	int err = 0;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;

	err = ufs_qcom_get_connected_tx_lanes(hba, &tx_lanes);
	if (err)
		goto out;

	ufs_qcom_phy_set_tx_lane_enable(phy, tx_lanes);

	/*
	 * UFS controller has *clk_req output to GCC, for each of the clocks
	 * entering it. When *clk_req for a specific clock is de-asserted,
	 * a corresponding clock from GCC is stopped. UFS controller de-asserts
	 * *clk_req outputs when it is in Auto Hibernate state only if the
	 * Clock request feature is enabled.
	 * Enable the Clock request feature:
	 * - Enable HW clock control for UFS clocks in GCC (handled by the
	 *   clock driver as part of clk_prepare_enable).
	 * - Set the AH8_CFG.*CLK_REQ register bits to 1.
	 */
	if (ufshcd_is_auto_hibern8_supported(hba))
		ufshcd_writel(hba, ufshcd_readl(hba, UFS_AH8_CFG) |
				   UFS_HW_CLK_CTRL_EN,
				   UFS_AH8_CFG);
	/*
	 * Make sure clock request feature gets enabled for HW clk gating
	 * before further operations.
	 */
	mb();

out:
	return err;
}

static int ufs_qcom_check_hibern8(struct ufs_hba *hba)
{
	int err;
	u32 tx_fsm_val;
	unsigned long timeout = jiffies + msecs_to_jiffies(HBRN8_POLL_TOUT_MS);

	do {
		err = ufshcd_dme_get(hba,
				UIC_ARG_MIB_SEL(MPHY_TX_FSM_STATE,
					UIC_ARG_MPHY_TX_GEN_SEL_INDEX(0)),
				&tx_fsm_val);
		if (err || tx_fsm_val == TX_FSM_HIBERN8)
			break;

		/* sleep for max. 200us */
		usleep_range(100, 200);
	} while (time_before(jiffies, timeout));

	/*
	 * we might have scheduled out for long during polling so
	 * check the state again.
	 */
	if (time_after(jiffies, timeout))
		err = ufshcd_dme_get(hba,
				UIC_ARG_MIB_SEL(MPHY_TX_FSM_STATE,
					UIC_ARG_MPHY_TX_GEN_SEL_INDEX(0)),
				&tx_fsm_val);

	if (err) {
		dev_err(hba->dev, "%s: unable to get TX_FSM_STATE, err %d\n",
				__func__, err);
	} else if (tx_fsm_val != TX_FSM_HIBERN8) {
		err = tx_fsm_val;
		dev_err(hba->dev, "%s: invalid TX_FSM_STATE = %d\n",
				__func__, err);
	}

	return err;
}

static void ufs_qcom_select_unipro_mode(struct ufs_qcom_host *host)
{
	ufshcd_rmwl(host->hba, QUNIPRO_SEL, QUNIPRO_SEL, REG_UFS_CFG1);

	if (host->hw_ver.major >= 0x05) {
		ufshcd_rmwl(host->hba, QUNIPRO_G4_SEL, 0, REG_UFS_CFG0);
		/* By default, AXI Write OOO is disabled. Keep it disabled on rumi */
		if (!host->disable_lpm)
			ufshcd_rmwl(host->hba, HCI_UAWM_OOO_DIS, 0, REG_UFS_CFG0);
	}
}

static int ufs_qcom_phy_power_on(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	int ret = 0;

	mutex_lock(&host->phy_mutex);
	if (!host->is_phy_pwr_on) {
		ret = phy_power_on(phy);
		if (ret) {
			mutex_unlock(&host->phy_mutex);
			return ret;
		}
		host->is_phy_pwr_on = true;
	}

	mutex_unlock(&host->phy_mutex);

	return ret;
}

static void ufs_qcom_disable_esi_irq(struct ufs_qcom_host *host)
{
	struct ufs_hba *hba = host->hba;
	struct msi_desc *desc;

	if (!host->esi_irq_configured || !host->esi_irq_enabled)
		return;

	__msi_lock_descs(hba->dev);
	msi_for_each_desc(desc, hba->dev, MSI_DESC_ALL)
		disable_irq(desc->irq);
	__msi_unlock_descs(hba->dev);

	host->esi_irq_enabled = false;
}

static void ufs_qcom_enable_esi_irq(struct ufs_qcom_host *host)
{
	struct ufs_hba *hba = host->hba;
	struct msi_desc *desc;

	if (!host->esi_irq_configured || host->esi_irq_enabled)
		return;

	__msi_lock_descs(hba->dev);
	msi_for_each_desc(desc, hba->dev, MSI_DESC_ALL)
		enable_irq(desc->irq);
	__msi_unlock_descs(hba->dev);

	host->esi_irq_enabled = true;
}

/*
 * ufs_qcom_host_reset - reset host controller and PHY
 */
static int ufs_qcom_host_reset(struct ufs_hba *hba)
{
	int ret = 0;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	bool reenable_intr;

	host->reset_in_progress = true;

	if (!host->core_reset) {
		goto out;
	}

	ufs_qcom_disable_esi_irq(host);
	/* Mark ESI disabled from UFS Host Controller HW level */
	host->esi_enabled = false;

	if (host->hw_ver.major >= 0x6) {
		reenable_intr = hba->is_irq_enabled;
		ufshcd_disable_irq(hba);

		/*
		 * Refer to the PHY programming guide.
		 * 1. Assert the BCR reset.
		 * 2. Power on the PHY regulators and GDSC.
		 * 3. Release the BCR reset.
		 */
		ret = reset_control_assert(host->core_reset);
		if (ret) {
			dev_err(hba->dev, "%s: core_reset assert failed, err = %d\n",
					 __func__, ret);
			goto out;
		}

		/*
		 * If the PHY has already been powered, the ufs_qcom_phy_power_on()
		 * would be a nop because the flag is_phy_pwr_on would be true.
		 */
		ret = ufs_qcom_phy_power_on(hba);
		if (ret) {
			dev_err(hba->dev, "%s: phy power on failed, ret = %d\n",
				__func__, ret);
			goto out;
		}
	} else {
		/*
		 * Power on the PHY before resetting the UFS host controller
		 * and the UFS PHY. Without power, the PHY reset may not work properly.
		 * If the PHY has already been powered, the ufs_qcom_phy_power_on()
		 * would be a nop because the flag is_phy_pwr_on would be true.
		 */
		ret = ufs_qcom_phy_power_on(hba);
		if (ret) {
			dev_err(hba->dev, "%s: phy power on failed, ret = %d\n",
				__func__, ret);
			goto out;
		}
		reenable_intr = hba->is_irq_enabled;
		ufshcd_disable_irq(hba);
		ret = reset_control_assert(host->core_reset);
		if (ret) {
			dev_err(hba->dev, "%s: core_reset assert failed, err = %d\n",
					 __func__, ret);
			goto out;
		}
	}

	/*
	 * The hardware requirement for delay between assert/deassert
	 * is at least 3-4 sleep clock (32.7KHz) cycles, which comes to
	 * ~125us (4/32768). To be on the safe side add 200us delay.
	 */
	usleep_range(200, 210);

	ret = reset_control_deassert(host->core_reset);
	if (ret)
		dev_err(hba->dev, "%s: core_reset deassert failed, err = %d\n",
				 __func__, ret);

	usleep_range(1000, 1100);

	if (reenable_intr)
		ufshcd_enable_irq(hba);
	ufs_qcom_enable_esi_irq(host);

out:
	host->vdd_hba_pc = false;
	host->reset_in_progress = false;
	return ret;
}

static int ufs_qcom_phy_power_off(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	int ret = 0;

	mutex_lock(&host->phy_mutex);
	if (host->is_phy_pwr_on) {
		ret = phy_power_off(phy);
		if (ret) {
			mutex_unlock(&host->phy_mutex);
			return ret;
		}
		host->is_phy_pwr_on = false;
	}
	mutex_unlock(&host->phy_mutex);

	return ret;
}

static int ufs_qcom_power_up_sequence(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	struct phy *phy = host->generic_phy;
	int ret = 0;

	enum phy_mode mode = host_pwr_cap->hs_rate == PA_HS_MODE_B ?
					PHY_MODE_UFS_HS_B : PHY_MODE_UFS_HS_A;
	int submode = host_pwr_cap->phy_submode;

	if (host->hw_ver.major < 0x4)
		submode = UFS_QCOM_PHY_SUBMODE_NON_G4;
	phy_set_mode_ext(phy, mode, submode);

	/* Pass the ufs device manufacturer id to the PHY for tuning */
	if (host->hw_ver.major > 0x6)
		ufs_qcom_phy_set_device_id(phy, host->device_id);

	ret = ufs_qcom_phy_power_on(hba);
	if (ret) {
		dev_err(hba->dev, "%s: phy power on failed, ret = %d\n",
				 __func__, ret);
		goto out;
	}

	ret = phy_calibrate(phy);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to calibrate PHY %d\n",
				  __func__, ret);
		goto out;
	}

	ufs_qcom_select_unipro_mode(host);

out:
	return ret;
}

/*
 * The UTP controller has a number of internal clock gating cells (CGCs).
 * Internal hardware sub-modules within the UTP controller control the CGCs.
 * Hardware CGCs disable the clock to inactivate UTP sub-modules not involved
 * in a specific operation, UTP controller CGCs are by default disabled and
 * this function enables them to save some power leakage.
 *
 * UFS host controller v3.0.0 onwards has internal clock gating mechanism
 * in Qunipro, enable them to save additional power.
 */
static int ufs_qcom_enable_hw_clk_gating(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err = 0;

	/* Enable UTP internal clock gating */
	ufshcd_rmwl(hba, REG_UFS_CFG2_CGC_EN_ALL, REG_UFS_CFG2_CGC_EN_ALL,
		    REG_UFS_CFG2);

	if (host->hw_ver.major >= 0x05)
		/* Ensure unused Unipro block's clock is gated */
		ufshcd_rmwl(host->hba, UNUSED_UNIPRO_CLK_GATED,
			UNUSED_UNIPRO_CLK_GATED, UFS_AH8_CFG);

	/* Ensure that HW clock gating is enabled before next operations */
	ufshcd_readl(hba, REG_UFS_CFG2);

	/* Enable all the mask bits */
	err = ufshcd_dme_rmw(hba, DL_VS_CLK_CFG_MASK,
				DL_VS_CLK_CFG_MASK, DL_VS_CLK_CFG);
	if (err)
		goto out;

	err = ufshcd_dme_rmw(hba, PA_VS_CLK_CFG_REG_MASK,
				PA_VS_CLK_CFG_REG_MASK, PA_VS_CLK_CFG_REG);
	if (err)
		goto out;

	if (!((host->hw_ver.major == 4) && (host->hw_ver.minor == 0) &&
	     (host->hw_ver.step == 0))) {
		err = ufshcd_dme_rmw(hba, DME_VS_CORE_CLK_CTRL_DME_HW_CGC_EN,
					DME_VS_CORE_CLK_CTRL_DME_HW_CGC_EN,
					DME_VS_CORE_CLK_CTRL);
	} else {
		dev_err(hba->dev, "%s: skipping DME_HW_CGC_EN set\n",
			__func__);
	}
out:
	return err;
}

static void ufs_qcom_force_mem_config(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_clk_info *clki;

	/*
	 * Configure the behavior of ufs clocks core and peripheral
	 * memory state when they are turned off.
	 * This configuration is required to allow retaining
	 * ICE crypto configuration (including keys) when
	 * core_clk_ice is turned off, and powering down
	 * non-ICE RAMs of host controller.
	 *
	 * This is applicable only to gcc clocks.
	 */
	list_for_each_entry(clki, &hba->clk_list_head, list) {

		/* skip it for non-gcc (rpmh) clocks */
		if (!strcmp(clki->name, "ref_clk"))
			continue;

		if (!strcmp(clki->name, "core_clk_ice") ||
		    !strcmp(clki->name, "core_clk_ice_hw_ctl") ||
		    (host->hw_ver.major > 0x05 &&
		     !strcmp(clki->name, "core_clk")))
			qcom_clk_set_flags(clki->clk, CLKFLAG_RETAIN_MEM);
		else
			qcom_clk_set_flags(clki->clk, CLKFLAG_NORETAIN_MEM);
		qcom_clk_set_flags(clki->clk, CLKFLAG_NORETAIN_PERIPH);
		qcom_clk_set_flags(clki->clk, CLKFLAG_PERIPH_OFF_CLEAR);
	}
}

static int ufs_qcom_hce_enable_notify(struct ufs_hba *hba,
				      enum ufs_notify_change_status status)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err;

	switch (status) {
	case PRE_CHANGE:
		ufs_qcom_force_mem_config(hba);
		err = ufs_qcom_power_up_sequence(hba);
		if (err)
			return err;
		/*
		 * The PHY PLL output is the source of tx/rx lane symbol
		 * clocks, hence, enable the lane clocks only after PHY
		 * is initialized.
		 */
		err = ufs_qcom_enable_lane_clks(host);
		if (err)
			dev_err(hba->dev, "%s: enable lane clks failed,	ret=%d\n",
				__func__, err);
		/*
		 * ICE enable needs to be called before ufshcd_crypto_enable
		 * during resume as it is needed before reprogramming all
		 * keys. So moving it to PRE_CHANGE.
		 */
		ufs_qcom_ice_enable(host);
		break;
	case POST_CHANGE:
		err = ufs_qcom_config_shared_ice(host);
		if (err) {
			dev_err(hba->dev, "%s: config shared ice failed, ret=%d\n",
				__func__, err);
			break;
		}

		/* check if UFS PHY moved from DISABLED to HIBERN8 */
		err = ufs_qcom_check_hibern8(hba);
		ufs_qcom_enable_hw_clk_gating(hba);
		#ifdef CONFIG_DEBUG_FS
		if (!host->debugfs_node_created && hba->debugfs_root) {
			debugfs_create_file("dump_regs", 0400, hba->debugfs_root,
					    hba, &ufs_qcom_dump_regs_fops);
			host->debugfs_node_created = true;
		}
		#endif
		break;
	default:
		dev_err(hba->dev, "%s: invalid status %d\n", __func__, status);
		err = -EINVAL;
		break;
	}

	ufs_qcom_log_str(host, "-,%d,%d\n", status, err);

	if (host->dbg_en)
		trace_ufs_qcom_hce_enable_notify(dev_name(hba->dev), status, err);

	return err;
}

/*
 * Return: zero for success and non-zero in case of a failure.
 */
static int ufs_qcom_cfg_timers(struct ufs_hba *hba, bool is_pre_scale_up)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_clk_info *clki;
	unsigned long core_clk_rate = 0;
	u32 core_clk_cycles_per_us = 0;

	/*
	 * The Qunipro controller does not use following registers:
	 * SYS1CLK_1US_REG, TX_SYMBOL_CLK_1US_REG, CLK_NS_REG &
	 * UFS_REG_PA_LINK_STARTUP_TIMER
	 * However UTP controller uses SYS1CLK_1US_REG register for Interrupt
	 * Aggregation logic / Auto hibern8 logic.
	 * It is mandatory to write SYS1CLK_1US_REG register on UFS host
	 * controller V4.0.0 onwards.
	*/
	if (host->hw_ver.major < 4 &&
	    !ufshcd_is_intr_aggr_allowed(hba) &&
		!ufshcd_is_auto_hibern8_supported(hba))
		return 0;

	list_for_each_entry(clki, &hba->clk_list_head, list) {
		if (!strcmp(clki->name, "core_clk")) {
			if (is_pre_scale_up)
				core_clk_rate = clki->max_freq;
			else
				core_clk_rate = clk_get_rate(clki->clk);
			break;
		}
	}

	/* If frequency is smaller than 1MHz, set to 1MHz */
	if (core_clk_rate < DEFAULT_CLK_RATE_HZ)
		core_clk_rate = DEFAULT_CLK_RATE_HZ;

	core_clk_cycles_per_us = core_clk_rate / USEC_PER_SEC;
	if (ufshcd_readl(hba, REG_UFS_SYS1CLK_1US) != core_clk_cycles_per_us) {
		ufshcd_writel(hba, core_clk_cycles_per_us, REG_UFS_SYS1CLK_1US);
		/*
		 * make sure above write gets applied before we return from
		 * this function.
		 */
		ufshcd_readl(hba, REG_UFS_SYS1CLK_1US);
	}

	return 0;
}

static int ufs_qcom_set_dme_vs_core_clk_ctrl_max_freq_mode(struct ufs_hba *hba)
{
	struct ufs_clk_info *clki;
	struct list_head *head = &hba->clk_list_head;
	unsigned long max_freq = 0;

	list_for_each_entry(clki, head, list) {
		if (!IS_ERR_OR_NULL(clki->clk) &&
		    (!strcmp(clki->name, "core_clk"))) {
			max_freq = clki->max_freq;
			break;
		}
	}

	return ufs_qcom_core_clk_ctrl(hba, true, max_freq);
}

/**
 * ufs_qcom_qunipro_pa_tx_phy_interface_config - config PA_VS_CONFIG_REG9[31:30]
 *
 * This sets bits [31:30] of the vendor-specific PA attribute PA_VS_CONFIG_REG9 to
 * 0x2.
 */
static int ufs_qcom_qunipro_pa_tx_phy_interface_config(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err = 0;
	u32 val;

	if ((host->hw_ver.major != 0x7) ||
	    (host->host_pwr_cap.phy_submode < UFS_QCOM_PHY_SUBMODE_G6))
		return 0;

	err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG9), &val);
	if (err) {
		dev_err(hba->dev, "%s: failed to get PA_VS_CONFIG_REG9, err=%d\n",
			__func__, err);
		return err;
	}

	/* Set bits [31:30] = 0x2 */
	val = (val & ~UFS_QCOM_QUNIPRO_PA_TX_PHY_IF_MASK) | (0x2 << 30);

	err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG9), val);
	if (err)
		dev_err(hba->dev, "%s: failed to set PA_VS_CONFIG_REG9, err=%d\n",
			__func__, err);

	return err;
}

/**
 * ufs_qcom_bypass_cfgready_signal - Tunes PA_VS_CONFIG_REG1 and
 * PA_VS_CONFIG_REG2 vendor specific attributes of local unipro
 * to bypass CFGREADY signal on Config interface between UFS
 * controller and PHY.
 *
 * The issue is related to config signals sampling from PHY
 * to controller. The PHY signals which are driven by 150MHz
 * clock and sampled by 300MHz instead of 150MHZ.
 *
 * The issue will be seen when only one of tx_cfg_rdyn_0
 * and tx_cfg_rdyn_1 is 0 around sampling clock edge and
 * if timing is not met as timing margin for some devices is
 * very less in one of the corner.
 *
 * To workaround this issue, controller should bypass the Cfgready
 * signal(TX_CFGREADY and RX_CFGREDY) because controller still wait
 * for another signal tx_savestatusn which will serve same purpose.
 *
 * The corresponding HW CR: 'QCTDD06985523' UFS HSG4 test fails
 * in SDF MAX GLS is linked to this issue.
 */
static int ufs_qcom_bypass_cfgready_signal(struct ufs_hba *hba)
{
	int err = 0;
	u32 pa_vs_config_reg1;
	u32 pa_vs_config_reg2;
	u32 mask;

	err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG1),
			&pa_vs_config_reg1);
	if (err)
		goto out;

	err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG1),
			(pa_vs_config_reg1 | BIT_TX_EOB_COND));
	if (err)
		goto out;

	err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG2),
			&pa_vs_config_reg2);
	if (err)
		goto out;

	mask = (BIT_RX_EOB_COND | BIT_LINKCFG_WAIT_LL1_RX_CFG_RDY |
					H8_ENTER_COND_MASK);
	pa_vs_config_reg2 = (pa_vs_config_reg2 & ~mask) |
				(0x2 << H8_ENTER_COND_OFFSET);

	err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG2),
			(pa_vs_config_reg2));
out:
	return err;
}

static void ufs_qcom_dump_attribs(struct ufs_hba *hba)
{
	int ret;
	int attrs[] = {0x15a0, 0x1552, 0x1553, 0x1554,
		       0x1555, 0x1556, 0x1557, 0x155a,
		       0x155b, 0x155c, 0x155d, 0x155e,
		       0x155f, 0x1560, 0x1561, 0x1568,
		       0x1569, 0x156a, 0x1571, 0x1580,
		       0x1581, 0x1583, 0x1584, 0x1585,
		       0x1586, 0x1587, 0x1590, 0x1591,
		       0x15a1, 0x15a2, 0x15a3, 0x15a4,
		       0x15a5, 0x15a6, 0x15a7, 0x15a8,
		       0x15a9, 0x15aa, 0x15ab, 0x15c0,
		       0x15c1, 0x15c2, 0x15d0, 0x15d1,
		       0x15d2, 0x15d3, 0x15d4, 0x15d5,
	};
	int cnt = ARRAY_SIZE(attrs);
	int i = 0, val;

	for (; i < cnt; i++) {
		ret = ufshcd_dme_get(hba, UIC_ARG_MIB(attrs[i]), &val);
		if (ret) {
			dev_err(hba->dev, "Failed reading: 0x%04x, ret:%d\n",
				attrs[i], ret);
			continue;
		}
		dev_err(hba->dev, "0x%04x: %d\n", attrs[i], val);
	}
}

static void ufs_qcom_validate_link_params(struct ufs_hba *hba)
{
	int val = 0;
	bool err = false;

	WARN_ON(ufs_qcom_get_connected_tx_lanes(hba, &val));
	if (val != hba->lanes_per_direction) {
		dev_err(hba->dev, "%s: Tx lane mismatch [config,reported] [%d,%d]\n",
			__func__, hba->lanes_per_direction, val);
		WARN_ON(1);
		err = true;
	}

	val = 0;
	WARN_ON(ufs_qcom_get_connected_rx_lanes(hba, &val));
	if (val != hba->lanes_per_direction) {
		dev_err(hba->dev, "%s: Rx lane mismatch [config,reported] [%d,%d]\n",
			__func__, hba->lanes_per_direction, val);
		WARN_ON(1);
		err = true;
	}

	if (err)
		ufs_qcom_dump_attribs(hba);
}

static int ufs_qcom_link_startup_notify(struct ufs_hba *hba,
					enum ufs_notify_change_status status)
{
	int err = 0;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct device *dev = hba->dev;
	struct device_node *np = dev->of_node;
	u32 temp;

	switch (status) {
	case PRE_CHANGE:
		if (!of_property_read_bool(np, "secondary-storage") &&
				strlen(android_boot_dev) &&
				strcmp(android_boot_dev, dev_name(dev)))
			return -ENODEV;

		if (ufs_qcom_cfg_timers(hba, false)) {
			dev_err(hba->dev, "%s: ufs_qcom_cfg_timers() failed\n",
				__func__);
			err = -EINVAL;
			goto out;
		}

		err = ufs_qcom_set_dme_vs_core_clk_ctrl_max_freq_mode(hba);
		if (err)
			goto out;

		err = ufs_qcom_qunipro_pa_tx_phy_interface_config(hba);
		if (err)
			goto out;

		/*
		 * Controller checks ICE configuration error without
		 * checking if the command is SCSI command
		 */
		temp = readl_relaxed(host->dev_ref_clk_ctrl_mmio);
		temp |= BIT(31);
		writel_relaxed(temp, host->dev_ref_clk_ctrl_mmio);
		/* ensure that UTP_SCASI_CHECK_DIS is enabled before link startup */
		wmb();

		/*
		 * Some UFS devices (and may be host) have issues if LCC is
		 * enabled. So we are setting PA_Local_TX_LCC_Enable to 0
		 * before link startup which will make sure that both host
		 * and device TX LCC are disabled once link startup is
		 * completed.
		 */
		err = ufshcd_disable_host_tx_lcc(hba);
		if (err)
			goto out;

		if (host->bypass_g4_cfgready)
			err = ufs_qcom_bypass_cfgready_signal(hba);
		break;

	case POST_CHANGE:
		ufs_qcom_link_startup_post_change(hba);
		ufs_qcom_validate_link_params(hba);
		break;

	default:
		break;
	}

out:
	ufs_qcom_log_str(host, "*,%d,%d\n", status, err);
	if (host->dbg_en)
		trace_ufs_qcom_link_startup_notify(dev_name(hba->dev), status, err);

	return err;
}

static int ufs_qcom_config_vreg(struct device *dev,
		struct ufs_vreg *vreg, bool on)
{
	if (!vreg) {
		WARN_ON(1);
		return -EINVAL;
	}

	if (regulator_count_voltages(vreg->reg) <= 0)
		return 0;
	return regulator_set_load(vreg->reg, on ? vreg->max_uA : 0);
}

static int ufs_qcom_enable_vreg(struct device *dev, struct ufs_vreg *vreg)
{
	int ret = 0;

	if (vreg->enabled)
		return ret;

	ret = ufs_qcom_config_vreg(dev, vreg, true);
	if (ret)
		goto out;

	ret = regulator_enable(vreg->reg);
	if (ret)
		goto out;

	vreg->enabled = true;
out:
	return ret;
}

static int ufs_qcom_disable_vreg(struct device *dev, struct ufs_vreg *vreg)
{
	int ret = 0;

	if (!vreg->enabled)
		return ret;

	ret = regulator_disable(vreg->reg);
	if (ret)
		goto out;

	ret = ufs_qcom_config_vreg(dev, vreg, false);
	if (ret)
		goto out;

	vreg->enabled = false;
out:
	return ret;
}


static int ufs_qcom_mod_min_cpufreq(unsigned int cpu, s32 new_val)
{
	int ret = 0;
	struct freq_qos_request *qos_req;

	cpus_read_lock();
	if (cpu_online(cpu)) {
		qos_req = &per_cpu(qos_min_req, cpu);
		ret = freq_qos_update_request(qos_req, new_val);
	}
	cpus_read_unlock();
	return ret;
}

static int ufs_qcom_init_cpu_minfreq_req(struct ufs_qcom_host *host)
{
	struct cpufreq_policy *policy;
	struct freq_qos_request *req;
	unsigned int cpu;
	int ret = -EINVAL;
	int i;

	for (i = 0; i < host->num_cpus; i++) {
		cpu = (unsigned int)host->cpu_info[i].first_cpu;

		policy = cpufreq_cpu_get(cpu);
		if (!policy) {
			dev_err(host->hba->dev, "Failed to get cpu(%u)freq policy\n",
			cpu);
			return -EINVAL;
		}

		req = &per_cpu(qos_min_req, cpu);
		ret = freq_qos_add_request(&policy->constraints, req, FREQ_QOS_MIN,
					FREQ_QOS_MIN_DEFAULT_VALUE);
		cpufreq_cpu_put(policy);
		if (ret < 0) {
			dev_err(host->hba->dev, "Failed to add freq qos req(%u), err=%d\n",
				cpu, ret);
			break;
		}
	}

	return ret;
}

/**
 * ufs_qcom_populate_default_cpu_mask - Populate default cpu mask for every
 * clusters.
 */
static int ufs_qcom_populate_default_cpu_mask(struct ufs_qcom_host *host)
{
	struct device_node *np = host->hba->dev->of_node;
	u32 cluster_mask_len;
	const __be32 *prop;
	u32 num_clusters;
	int i, ret = 0;

	if (!np)
		goto out;

	prop = of_get_property(np, "qcom,cluster-mask", &cluster_mask_len);
	if (!prop) {
		pr_err("Property qcom,cluster-mask not found\n");
		ret = -ENOENT;
		goto out;
	}

	num_clusters = cluster_mask_len/sizeof(u32);
	for (i = 0; i < num_clusters; i++)
		host->cpu_info[i].default_cluster_mask.bits[0] = be32_to_cpu(prop[i]);

out:
	return ret;
}

/**
 * ufs_qcom_populate_cluster_info - Populate all the clusters related
 * information (available mask, actual mask , cpu frequency, first logical
 * cpu , last logical cpu).
 * @hba: per adapter instance
 */
static void ufs_qcom_populate_cluster_info(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int cid_cpu[MAX_NUM_CLUSTERS] = {-1, -1, -1, -1};
	struct cpu_freq_info *cpu_freq_info;
	int cid = -1;
	int prev_cid = -1;
	int i, cpu = 0;

	host->is_qultivate_support = true;

	/*
	 * Due to Logical contiguous CPU numbering, one to one mapping
	 * between physical and logical cpu is no more applicable.
	 * Hence populate the cpu mask dynamically to avoid static
	 * device tree configuration.
	 */
	for_each_cpu(cpu, cpu_possible_mask) {
		cid = topology_cluster_id(cpu);
		if (cid != prev_cid && cid < MAX_NUM_CLUSTERS) {
			cid_cpu[cid] = cpu;
			prev_cid = cid;
			host->num_cpus++;
		}
	}

	/* populate qos perf and non perf mask */
	for (i = 0; i < host->num_cpus && i < MAX_NUM_CLUSTERS; i++) {
		/* Target having single cluster, populate just the perf mask */
		if (host->num_cpus == 1)
			host->qos_perf_mask.bits[0] = topology_cluster_cpumask(cid_cpu[i])->bits[0];
		else {
			/* First cluster is nonperf cluster, remaining clusters are perf clusters */
			if (i == 0)
				host->qos_non_perf_mask.bits[0] =
					topology_cluster_cpumask(cid_cpu[i])->bits[0];
			else
				host->qos_perf_mask.bits[0] |=
					topology_cluster_cpumask(cid_cpu[i])->bits[0];

		}
	}

	/* Allocate and Populate cpu_info struct to store cluster specific info */
	cpu_freq_info = kzalloc(sizeof(struct cpu_freq_info) * host->num_cpus, GFP_KERNEL);
	if (cpu_freq_info) {
		for (i = 0; i < host->num_cpus; i++) {
			cpu_freq_info[i].first_cpu = cid_cpu[i];
			cpu_freq_info[i].available_cluster_mask.bits[0] =
				topology_cluster_cpumask(cid_cpu[i])->bits[0];
			cpu_freq_info[i].last_cpu =
				cpumask_last(&cpu_freq_info[i].available_cluster_mask);
		}

		host->cpu_info = cpu_freq_info;
		if (ufs_qcom_populate_default_cpu_mask(host))
			host->is_qultivate_support = false;
	} else {
		host->is_qultivate_support = false;
		dev_err(hba->dev, "allocating memory for cpufreq info failed\n");
	}
}

static void ufs_qcom_set_affinity_hint(struct ufs_hba *hba, bool prime)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	unsigned int set = 0;
	unsigned int clear = 0;
	int ret;
	cpumask_t *affinity_mask;

	if (prime) {
		set = IRQ_NO_BALANCING;
		affinity_mask = &host->perf_mask;
	} else {
		clear = IRQ_NO_BALANCING;
		affinity_mask = &host->def_mask;
	}

	irq_modify_status(hba->irq, clear, set);
	ret = irq_set_affinity_hint(hba->irq, affinity_mask);
	if (ret < 0)
		dev_err(host->hba->dev, "prime=%d, err=%d\n", prime, ret);
}

static void ufs_qcom_set_esi_affinity_hint(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	const cpumask_t *mask;
	struct msi_desc *desc;
	unsigned int set = IRQ_NO_BALANCING;
	unsigned int clear = 0;
	int ret, i = 0;

	if (!host->esi_affinity_mask)
		return;

	__msi_lock_descs(hba->dev);
	msi_for_each_desc(desc, hba->dev, MSI_DESC_ALL) {
		/* Affine IRQ for each desc parsed from DT node */
		mask = get_cpu_mask(host->esi_affinity_mask[i]);
		if (!cpumask_subset(mask, cpu_possible_mask)) {
			dev_err(hba->dev, "Invalid esi-cpu affinity mask passed, using default\n");
			mask = cpu_possible_mask;
		}

		irq_modify_status(desc->irq, clear, set);
		ret = irq_set_affinity_hint(desc->irq, mask);
		if (ret < 0)
			dev_err(hba->dev, "%s: Failed to set affinity hint to cpu %d for ESI %d, err = %d\n",
					__func__, i, desc->irq, ret);
		i++;
	}
	__msi_unlock_descs(hba->dev);
}

static int ufs_qcom_cpu_online(unsigned int cpu)
{
	struct ufs_hba *hba = ufs_qcom_hosts[0]->hba;

	ufs_qcom_set_esi_affinity_hint(hba);

	return 0;
}

static void ufs_qcom_set_sched_boost(struct ufs_hba *hba, bool on)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (on && atomic_read(&host->therm_mitigation))
		return;

#if IS_ENABLED(CONFIG_SCHED_WALT)
	if (on) {
		/*
		 * Enforcing high IRQ CPUs is necessary for high I/O load
		 * conditions. A single doorbell that doesn't use ESI doesn't
		 * need this enforcement. Additionally, this enforcement is
		 * only applied if storage boost is enabled.
		 */
		if (host->esi_mask.bits[0] && host->enforce_high_irq_cpus)
			walt_set_enforce_high_irq_cpus(&host->esi_mask);
		sched_set_boost(STORAGE_BOOST);
		if (host->dbg_en)
			trace_ufs_set_storage_boost(STORAGE_BOOST);
	} else {
		if (host->esi_mask.bits[0] && host->enforce_high_irq_cpus)
			walt_unset_enforce_high_irq_cpus(&host->esi_mask);
		sched_set_boost(STORAGE_BOOST_DISABLE);
		if (host->dbg_en)
			trace_ufs_set_storage_boost(STORAGE_BOOST_DISABLE);
	}
#endif

	if (host->irq_affinity_support) {
		atomic_set(&host->hi_pri_en, on);
		ufs_qcom_set_affinity_hint(hba, on);
	}
}

static void ufs_qcom_cpufreq_dwork(struct work_struct *work)
{
	struct ufs_qcom_host *host = container_of(to_delayed_work(work),
							struct ufs_qcom_host,
							fwork);
	struct ufs_hba *hba = host->hba;
	unsigned int freq_val = -1;
	unsigned long cur_thres;
	int err = -1;
	int scale_up;
	int i;

	if (hba->ufshcd_state != UFSHCD_STATE_OPERATIONAL ||
	    !hba->ufs_device_wlun)
		goto out;

	cur_thres = atomic_read(&host->num_reqs_threshold);
	atomic_set(&host->num_reqs_threshold, 0);

	if (cur_thres > host->max_boost_thres && !host->cur_freq_vote) {
		scale_up = 1;
		ufs_qcom_set_sched_boost(host->hba, true);
	} else if (cur_thres < host->min_boost_thres && host->cur_freq_vote) {
		scale_up = 0;
		ufs_qcom_set_sched_boost(host->hba, false);
	} else
		goto out;

	host->cur_freq_vote = true;
	for (i = 0; i < host->num_cpus; i++) {
		if (scale_up)
			freq_val = host->cpu_info[i].max_cpu_scale_freq;
		else
			freq_val = host->cpu_info[i].min_cpu_scale_freq;

		err = ufs_qcom_mod_min_cpufreq(host->cpu_info[i].first_cpu, freq_val);
		if (err < 0) {
			dev_err(host->hba->dev, "fail set cpufreq-fmin,freq_val=%u,cpu=%u,err=%d\n",
				freq_val, host->cpu_info[i].first_cpu, err);
			host->cur_freq_vote = false;
		} else if (freq_val == host->cpu_info[i].min_cpu_scale_freq)
			host->cur_freq_vote = false;
		dev_dbg(host->hba->dev, "cur_freq_vote=%d,freq_val=%u,cth=%lu,cpu=%u\n",
			host->cur_freq_vote, freq_val, cur_thres, host->cpu_info[i].first_cpu);
	}
out:
	if (host->dbg_en)
		trace_ufs_fwork(cur_thres, host->cur_freq_vote, false);

	queue_delayed_work(host->ufs_qos->workq, &host->fwork,
			   msecs_to_jiffies(host->boost_monitor_timer));
}

static int add_group_qos(struct qos_cpu_group *qcg, enum constraint type)
{
	int cpu, err;
	struct dev_pm_qos_request *qos_req = qcg->qos_req;

	for_each_cpu(cpu, &qcg->mask) {
		dev_dbg(qcg->host->hba->dev, "%s: cpu: %d | mask: 0x%lx | assoc-qos-req: %p\n",
			__func__, cpu, qcg->mask.bits[0], qos_req);
		memset(qos_req, 0,
		       sizeof(struct dev_pm_qos_request));
		err = dev_pm_qos_add_request(get_cpu_device(cpu),
					     qos_req,
					     DEV_PM_QOS_RESUME_LATENCY,
					     type);
		if (err < 0)
			return err;
		qos_req++;
	}
	return 0;
}

static int remove_group_qos(struct qos_cpu_group *qcg)
{
	int err, cpu;
	struct dev_pm_qos_request *qos_req = qcg->qos_req;

	for_each_cpu(cpu, &qcg->mask) {
		if (!dev_pm_qos_request_active(qos_req)) {
			qos_req++;
			continue;
		}
		err = dev_pm_qos_remove_request(qos_req);
		if (err < 0)
			return err;
		qos_req++;
	}
	return 0;
}

static void ufs_qcom_device_reset_ctrl(struct ufs_hba *hba, bool asserted)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	/* reset gpio is optional */
	if (!host->device_reset)
		return;

	gpiod_set_value_cansleep(host->device_reset, asserted);
}

static void ufs_qcom_genpd_setup(struct ufs_hba *hba, bool core_always_on,
			bool phy_mem_always_on)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	struct generic_pm_domain *core_genpd;
	struct generic_pm_domain *phy_genpd;

	if (!ufs_qcom_is_genpd_supported(hba))
		return;

	core_genpd = pd_to_genpd(hba->dev->pm_domain);
	phy_genpd = pd_to_genpd(phy->dev.parent->pm_domain);

	if (core_always_on)
		ufs_qcom_genpd_set_always_on(core_genpd);
	else
		ufs_qcom_genpd_clear_always_on(core_genpd);

	if (phy_mem_always_on)
		ufs_qcom_genpd_set_always_on(phy_genpd);
	else
		ufs_qcom_genpd_clear_always_on(phy_genpd);
}

static int ufs_qcom_suspend(struct ufs_hba *hba, enum ufs_pm_op pm_op,
	enum ufs_notify_change_status status)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err = 0;

	if (status == PRE_CHANGE)
		return 0;

	/*
	 * If UniPro link is not active or OFF, PHY ref_clk, main PHY
	 * analog power rail and low noise analog power rail for PLL
	 * can be switched off. Otherwise, If UniPro link is active,
	 * keep UFS_PHY_GDSC and UFS_PHY_MEM_GDSC always on.
	 */
	if (!ufs_qcom_is_link_active(hba)) {
		ufs_qcom_disable_lane_clks(host);
		if (host->vddp_ref_clk && ufs_qcom_is_link_off(hba))
			err = ufs_qcom_disable_vreg(hba->dev,
					host->vddp_ref_clk);
		if (host->vccq_parent && !ufshcd_is_ufs_dev_active(hba) &&
				!hba->auto_bkops_enabled)
			ufs_qcom_disable_vreg(hba->dev, host->vccq_parent);
		if (!err)
			err = ufs_qcom_unvote_qos_all(hba);

		if (!host->phy_retention)
			ufs_qcom_genpd_setup(hba, false, true);

	} else {
		ufs_qcom_genpd_setup(hba, true, true);
	}

	if (!err && ufs_qcom_is_link_off(hba) && host->device_reset)
		ufs_qcom_device_reset_ctrl(hba, true);

	/* put a proxy vote on UFS VCCQ LDO in shutdown case */
	if (pm_op == UFS_SHUTDOWN_PM)
		ufs_qcom_enable_vccq_proxy_vote(hba);

	cancel_dwork_unvote_cpufreq(hba);
	ufs_qcom_ice_suspend(host);

	if (!err && ufs_qcom_is_link_off(hba)) {
		ufs_qcom_disable_esi_irq(host);
		host->esi_enabled = false;
	}

	ufs_qcom_log_str(host, "&,%d,%d,%d,%d,%d,%d\n",
			pm_op, hba->rpm_lvl, hba->spm_lvl, hba->uic_link_state,
			hba->curr_dev_pwr_mode, err);
	if (host->dbg_en)
		trace_ufs_qcom_suspend(dev_name(hba->dev), pm_op, hba->rpm_lvl,
			hba->spm_lvl, hba->uic_link_state,
			hba->curr_dev_pwr_mode, err);

	return err;
}

static int ufs_qcom_set_clk_freq(struct ufs_hba *hba, bool scale_up)
{
	int ret = 0;
	struct ufs_clk_info *clki;
	struct list_head *head = &hba->clk_list_head;

	if (list_empty(head))
		goto out;

	list_for_each_entry(clki, head, list) {
		if (!IS_ERR_OR_NULL(clki->clk)) {
			if (scale_up && clki->max_freq) {
				if (clki->curr_freq == clki->max_freq)
					continue;

				ret = clk_set_rate(clki->clk, clki->max_freq);
				if (ret) {
					dev_err(hba->dev, "%s: %s clk set rate(%dHz) failed, %d\n",
						__func__, clki->name,
						clki->max_freq, ret);
					break;
				}

				clki->curr_freq = clki->max_freq;

			} else if (!scale_up && clki->min_freq) {
				if (clki->curr_freq == clki->min_freq)
					continue;

				ret = clk_set_rate(clki->clk, clki->min_freq);
				if (ret) {
					dev_err(hba->dev, "%s: %s clk set rate(%dHz) failed, %d\n",
						__func__, clki->name,
						clki->min_freq, ret);
					break;
				}

				clki->curr_freq = clki->min_freq;
			}
		}
		dev_dbg(hba->dev, "%s: clk: %s, rate: %lu\n", __func__,
				clki->name, clk_get_rate(clki->clk));
	}

out:
	return ret;
}

static int ufs_qcom_resume(struct ufs_hba *hba, enum ufs_pm_op pm_op)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err;

	if (host->vddp_ref_clk && (hba->rpm_lvl > UFS_PM_LVL_3 ||
				   hba->spm_lvl > UFS_PM_LVL_3))
		ufs_qcom_enable_vreg(hba->dev,
				      host->vddp_ref_clk);

	if (host->vccq_parent)
		ufs_qcom_enable_vreg(hba->dev, host->vccq_parent);

	ufs_qcom_ice_resume(host);
	err = ufs_qcom_enable_lane_clks(host);
	if (err)
		return err;

	ufs_qcom_genpd_setup(hba, false, false);

	/* Scale down clocks before resume */
	if (hba->spm_lvl == UFS_PM_LVL_5 && pm_op == UFS_SYSTEM_PM) {
		err = ufs_qcom_set_clk_freq(hba, false);
		if (err)
			return err;
	}

	ufs_qcom_enable_esi_irq(host);

	if (!ufshcd_is_clkscaling_supported(hba) ||
	    atomic_read(&host->scale_up))
		ufs_qcom_queue_fwork(host, host->boost_monitor_timer);

	ufs_qcom_log_str(host, "$,%d,%d,%d,%d,%d,%d\n",
			pm_op, hba->rpm_lvl, hba->spm_lvl, hba->uic_link_state,
			hba->curr_dev_pwr_mode, err);
	if (host->dbg_en)
		trace_ufs_qcom_resume(dev_name(hba->dev), pm_op, hba->rpm_lvl, hba->spm_lvl,
				hba->uic_link_state, hba->curr_dev_pwr_mode, err);

	return 0;
}

static int ufs_qcom_icc_set_bw(struct ufs_qcom_host *host, u32 mem_bw, u32 cfg_bw)
{
	struct device *dev = host->hba->dev;
	int ret;

	ret = icc_set_bw(host->icc_ddr, mem_bw, mem_bw);
	if (ret < 0) {
		dev_err(dev, "failed to set bandwidth request: %d\n", ret);
		return ret;
	}

	ret = icc_set_bw(host->icc_cpu, cfg_bw, cfg_bw);
	if (ret < 0) {
		dev_err(dev, "failed to set bandwidth request: %d\n", ret);
		return ret;
	}

	return 0;
}

static struct __ufs_qcom_bw_table ufs_qcom_get_bw_table(struct ufs_qcom_host *host)
{
	struct ufs_pa_layer_attr *p = &host->dev_req_params;
	int gear = max_t(u32, p->gear_rx, p->gear_tx);
	int lane = max_t(u32, p->lane_rx, p->lane_tx);

	if (host->bus_vote.is_max_bw_needed)
		return ufs_qcom_bw_table[MODE_MAX][0][0];

	if (WARN_ONCE(gear > QCOM_UFS_MAX_GEAR,
		      "ICC scaling for UFS Gear (%d) not supported. Using Gear (%d) bandwidth\n",
		      gear, QCOM_UFS_MAX_GEAR))
		gear = QCOM_UFS_MAX_GEAR;

	if (WARN_ONCE(lane > QCOM_UFS_MAX_LANE,
		      "ICC scaling for UFS Lane (%d) not supported. Using Lane (%d) bandwidth\n",
		      lane, QCOM_UFS_MAX_LANE))
		lane = QCOM_UFS_MAX_LANE;

	if (ufshcd_is_hs_mode(p)) {
		if (p->hs_rate == PA_HS_MODE_B)
			return ufs_qcom_bw_table[MODE_HS_RB][gear][lane];
		else
			return ufs_qcom_bw_table[MODE_HS_RA][gear][lane];
	} else {
		return ufs_qcom_bw_table[MODE_PWM][gear][lane];
	}
}

static int ufs_qcom_icc_update_bw(struct ufs_qcom_host *host)
{
	struct __ufs_qcom_bw_table bw_table;

	bw_table = ufs_qcom_get_bw_table(host);

	return ufs_qcom_icc_set_bw(host, bw_table.mem_bw, bw_table.cfg_bw);
}

static ssize_t
show_ufs_to_mem_max_bus_bw(struct device *dev, struct device_attribute *attr,
			char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%u\n",
			host->bus_vote.is_max_bw_needed);
}

static ssize_t
store_ufs_to_mem_max_bus_bw(struct device *dev, struct device_attribute *attr,
		const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	uint32_t value;

	if (!kstrtou32(buf, 0, &value)) {
		host->bus_vote.is_max_bw_needed = !!value;
		ufs_qcom_icc_update_bw(host);
	}

	return count;
}

/**
 * ufs_qcom_enable_crash_on_err - read from DTS whether crash_on_err
 * should be enabled during boot.
 * @hba: per adapter instance
 */
static void ufs_qcom_enable_crash_on_err(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct device *dev = hba->dev;
	struct device_node *np = dev->of_node;

	if (!np)
		return;
	host->crash_on_err =
		of_property_read_bool(np, "qcom,enable-crash-on-err");
}

static void ufs_qcom_dev_ref_clk_ctrl(struct ufs_qcom_host *host, bool enable)
{
	if (host->dev_ref_clk_ctrl_mmio &&
	    (enable ^ host->is_dev_ref_clk_enabled)) {
		u32 temp = readl_relaxed(host->dev_ref_clk_ctrl_mmio);

		if (enable)
			temp |= host->dev_ref_clk_en_mask;
		else
			temp &= ~host->dev_ref_clk_en_mask;

		/*
		 * If we are here to disable this clock it might be immediately
		 * after entering into hibern8 in which case we need to make
		 * sure that device ref_clk is active for specific time after
		 * hibern8 enter.
		 */
		if (!enable) {
			unsigned long gating_wait;

			gating_wait = host->hba->dev_info.clk_gating_wait_us;
			if (!gating_wait) {
				udelay(1);
			} else {
				/*
				 * bRefClkGatingWaitTime defines the minimum
				 * time for which the reference clock is
				 * required by device during transition from
				 * HS-MODE to LS-MODE or HIBERN8 state. Give it
				 * more delay to be on the safe side.
				 */
				gating_wait += 10;
				usleep_range(gating_wait, gating_wait + 10);
			}
		}

		writel_relaxed(temp, host->dev_ref_clk_ctrl_mmio);

		/*
		 * Make sure the write to ref_clk reaches the destination and
		 * not stored in a Write Buffer (WB).
		 */
		readl(host->dev_ref_clk_ctrl_mmio);

		/*
		 * If we call hibern8 exit after this, we need to make sure that
		 * device ref_clk is stable for a given time before the hibern8
		 * exit command.
		 */
		if (enable)
			usleep_range(50, 60);

		host->is_dev_ref_clk_enabled = enable;
	}
}

static void ufs_qcom_set_tx_hs_equalizer(struct ufs_hba *hba,
					 u32 gear, u32 tx_lanes)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 equalizer_val = 0;
	int ret, i;

	/*
	 * There are two methods to enable the TX de-emphasis.
	 * The first method involves setting the UFS PHY register
	 * UFS_PHY_TX_POST_EMP_xx_xx during the PHY calibration and
	 * one time setting after phy init.
	 * The second method involves sending a DME command to select
	 * the TX_HS_EQUALIZER setting prior to each PMC command.
	 * Only one method should be implemented. Not both.
	 */
	ret = ufs_qcom_phy_tx_hs_equalizer_config(phy);
	if (!ret)
		return;

	/*
	 * Try the second method. With this method, the UFS_PHY_TX_POST_EMP_xx_xx
	 * regiter should not have been set (use its default setting) during the
	 * phy calibration.
	 */
	ret = ufs_qcom_phy_get_tx_hs_equalizer(phy, gear, &equalizer_val);
	if (ret)
		return;

	for (i = 0; i < tx_lanes; i++) {
		ret = ufshcd_dme_set(hba, UIC_ARG_MIB_SEL(TX_HS_EQUALIZER, i),
			equalizer_val);
		if (ret)
			dev_err(hba->dev, "%s: failed equalizer lane %d\n",
				__func__, i);
	}
}

static int ufs_qcom_negotiate_pwr_mode(struct ufs_hba *hba,
				const struct ufs_pa_layer_attr *dev_max_params,
				struct ufs_pa_layer_attr *dev_req_params)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return ufs_qcom_get_pwr_dev_param(&host->host_pwr_cap,
				dev_max_params, dev_req_params);
}

static int ufs_qcom_pwr_change_notify(struct ufs_hba *hba,
				enum ufs_notify_change_status status,
				struct ufs_pa_layer_attr *dev_req_params)
{
	u32 val;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	int ret = 0;

	if (!dev_req_params) {
		pr_err("%s: incoming dev_req_params is NULL\n", __func__);
		ret = -EINVAL;
		goto out;
	}

	switch (status) {
	case PRE_CHANGE:
		/* enable the device ref clock before changing to HS mode */
		if (!ufshcd_is_hs_mode(&hba->pwr_info) &&
			ufshcd_is_hs_mode(dev_req_params))
			ufs_qcom_dev_ref_clk_ctrl(host, true);

		if (host->hw_ver.major >= 0x4) {
			if (dev_req_params->gear_tx >= UFS_HS_G4) {
				/* INITIAL ADAPT */
				ufshcd_dme_set(hba,
					       UIC_ARG_MIB(PA_TXHSADAPTTYPE),
					       PA_INITIAL_ADAPT);
			} else {
				/* NO ADAPT */
				ufshcd_dme_set(hba,
					       UIC_ARG_MIB(PA_TXHSADAPTTYPE),
					       PA_NO_ADAPT);
			}
		}
		if (hba->dev_quirks & UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING)
			ufs_qcom_set_tx_hs_equalizer(hba,
				dev_req_params->gear_tx, dev_req_params->lane_tx);

		if (ufshcd_is_auto_hibern8_supported(hba) && ufs_qcom_no_ah8_while_pmc(hba)) {
			val = ufshcd_readl(hba, REG_AUTO_HIBERNATE_IDLE_TIMER);
			if (val)
				host->recover_ah8_post_pmc = true;
			/* Stop AH8 idle timer */
			ufshcd_writel(hba, 0, REG_AUTO_HIBERNATE_IDLE_TIMER);
			/* Do a DME peer get to activate the link to be on the safe side */
			ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_CONNECTEDTXDATALANES), &val);
		}

		break;
	case POST_CHANGE:
		if (ufs_qcom_cfg_timers(hba, false)) {
			dev_err(hba->dev, "%s: ufs_qcom_cfg_timers() failed\n",
				__func__);
			/*
			 * we return error code at the end of the routine,
			 * but continue to configure UFS_PHY_TX_LANE_ENABLE
			 * and bus voting as usual
			 */
			ret = -EINVAL;
		}

		val = ~(MAX_U32 << dev_req_params->lane_tx);
		ufs_qcom_phy_set_tx_lane_enable(phy, val);

		/* cache the power mode parameters to use internally */
		memcpy(&host->dev_req_params,
				dev_req_params, sizeof(*dev_req_params));

		ufs_qcom_icc_update_bw(host);

		/* disable the device ref clock if entered PWM mode */
		if (ufshcd_is_hs_mode(&hba->pwr_info) &&
			!ufshcd_is_hs_mode(dev_req_params))
			ufs_qcom_dev_ref_clk_ctrl(host, false);
		/* update BER threshold depends on gear mode */
		if (!override_ber_threshold && !ret)
			ber_threshold = ber_table[dev_req_params->gear_rx].ber_threshold;

		/* Recover AH8 idle timer */
		if (ufshcd_is_auto_hibern8_supported(hba) && host->recover_ah8_post_pmc) {
			ufshcd_writel(hba, hba->ahit, REG_AUTO_HIBERNATE_IDLE_TIMER);
			host->recover_ah8_post_pmc = false;
		}

		break;
	default:
		ret = -EINVAL;
		break;
	}

out:
	if (dev_req_params) {
		ufs_qcom_log_str(host, "@,%d,%d,%d,%d,%d\n", status,
			dev_req_params->gear_rx, dev_req_params->pwr_rx,
			dev_req_params->hs_rate, ret);
		if (host->dbg_en)
			trace_ufs_qcom_pwr_change_notify(dev_name(hba->dev),
				status, dev_req_params->gear_rx,
				dev_req_params->pwr_rx,
				dev_req_params->hs_rate, ret);
	} else {
		ufs_qcom_log_str(host, "@,%d,%d,%d,%d,%d\n", status,
			0, 0, 0, ret);
		if (host->dbg_en)
			trace_ufs_qcom_pwr_change_notify(dev_name(hba->dev),
				status, 0, 0, 0, ret);
	}
	return ret;
}

static int ufs_qcom_vdd_hba_reg_notifier(struct notifier_block *nb,
					 unsigned long event, void *data)
{
	struct ufs_qcom_host *host = container_of(nb, struct ufs_qcom_host,
						  vdd_hba_reg_nb);
	u16 minor = host->hw_ver.minor;
	u8 major = host->hw_ver.major;

	switch (event) {
	case REGULATOR_EVENT_DISABLE:
		/* The flag will be cleared during h8 exit post change */
		if (ufs_qcom_is_link_hibern8(host->hba) &&
		    (host->chosen_algo != STATIC_ALLOC_ALG1) &&
		     ((major == 0x05 && minor == 0) ||
		      (major == 0x06 && minor == 0)))
			host->vdd_hba_pc = true;
		break;
	default:
		break;
	}

	return NOTIFY_OK;
}

static void ufs_qcom_hibern8_notify(struct ufs_hba *hba,
				    enum uic_cmd_dme uic_cmd,
				    enum ufs_notify_change_status status)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	/* Apply shared ICE WA */
	if (uic_cmd == UIC_CMD_DME_HIBER_EXIT && status == POST_CHANGE &&
	    host->vdd_hba_pc) {
		WARN_ON(host->chosen_algo == STATIC_ALLOC_ALG1);
		host->vdd_hba_pc = false;
		ufshcd_writel(hba, 0x18, UFS_MEM_ICE);
		ufshcd_writel(hba, 0x0, UFS_MEM_ICE);
	}
}

static int ufs_qcom_quirk_host_pa_saveconfigtime(struct ufs_hba *hba)
{
	int err;
	u32 pa_vs_config_reg1;

	err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG1),
			     &pa_vs_config_reg1);
	if (err)
		return err;

	/* Allow extension of MSB bits of PA_SaveConfigTime attribute */
	return ufshcd_dme_set(hba, UIC_ARG_MIB(PA_VS_CONFIG_REG1),
			    (pa_vs_config_reg1 | (1 << 12)));
}

static inline bool
ufshcd_is_valid_pm_lvl(enum ufs_pm_level lvl)
{
	return lvl >= 0 && lvl < UFS_PM_LVL_MAX;
}

static void ufs_qcom_parse_pm_levels(struct ufs_hba *hba)
{
	struct device *dev = hba->dev;
	struct device_node *np = dev->of_node;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	enum ufs_pm_level rpm_lvl = UFS_PM_LVL_MAX, spm_lvl = UFS_PM_LVL_MAX;

	if (!np)
		return;

	if (host->is_dt_pm_level_read)
		return;

	if (!of_property_read_u32(np, "rpm-level", &rpm_lvl) &&
		ufshcd_is_valid_pm_lvl(rpm_lvl))
		hba->rpm_lvl = rpm_lvl;
	if (!of_property_read_u32(np, "spm-level", &spm_lvl) &&
		ufshcd_is_valid_pm_lvl(spm_lvl))
		hba->spm_lvl = spm_lvl;
	host->is_dt_pm_level_read = true;

	if (of_property_read_bool(np, "set-ds-spm-level"))
		host->set_ds_spm_level = true;

}

static void ufs_qcom_override_pa_tx_hsg1_sync_len(struct ufs_hba *hba)
{
#define PA_TX_HSG1_SYNC_LENGTH 0x1552
	int err;
	int sync_len_val = 0x4A;

	err = ufshcd_dme_peer_set(hba, UIC_ARG_MIB(PA_TX_HSG1_SYNC_LENGTH),
				  sync_len_val);
	if (err)
		dev_err(hba->dev, "Failed (%d) set PA_TX_HSG1_SYNC_LENGTH(%d)\n",
			     err, sync_len_val);
}

/**
 * ufs_qcom_double_t_adapt_l0l1l2l3 - Create a new adapt that doubles the
 * adaptation duration TADAPT_L0_L1_L2_L3 derived from the old adapt.
 *
 * @old_adapt: Original ADAPT_L0_L1_L2_L3 capability
 *
 * ADAPT_length_L0_L1_L2_L3 formula from M-PHY spec:
 * if (ADAPT_range_L0_L1_L2_L3 == COARSE) {
 *   ADAPT_length_L0_L1_L2_L3 = [0, 12]
 *   ADAPT_L0_L1_L2_L3 = 215 x 2^ADAPT_length_L0_L1_L2_L3
 * } else if (ADAPT_range_L0_L1_L2_L3 == FINE) {
 *   ADAPT_length_L0_L1_L2_L3 = [0, 127]
 *   TADAPT_L0_L1_L2_L3 = 215 x (ADAPT_length_L0_L1_L2_L3 + 1)
 * }
 *
 * To double the adaptation duration TADAPT_L0_L1_L2_L3:
 * 1. If adapt range is COARSE (1'b1), new adapt = old adapt + 1.
 * 2. If adapt range is FINE (1'b0):
 *   a) If old adapt length is < 64, (new adapt + 1) = 2 * (old adapt + 1).
 *   b) If old adapt length is >= 64, set new adapt to 0x88 using COARSE
 *      range, because new adapt get from equation in a) shall exceed 127.
 *
 * Examples:
 * ADAPT_range_L0_L1_L2_L3 | ADAPT_length_L0_L1_L2_L3 | TADAPT_L0_L1_L2_L3 (PAM-4 UI)
 *		0			3			131072
 *		0			7			262144
 *		0			63			2097152
 *		0			64			2129920
 *		0			127			4194304
 *		1			8			8388608
 *		1			9			16777216
 *		1			10			33554432
 *		1			11			67108864
 *		1			12			134217728
 *
 * Return: new adapt.
 */
static u32 ufs_qcom_double_t_adapt_l0l1l2l3(u32 old_adapt)
{
	u32 adapt_length = old_adapt & ADAPT_LENGTH_MASK;
	u32 new_adapt;

	if (IS_ADAPT_RANGE_COARSE(old_adapt)) {
		new_adapt = (adapt_length + 1) | ADAPT_RANGE_BIT;
	} else {
		if (adapt_length < 64)
			new_adapt = (adapt_length << 1) + 1;
		else
			/*
			 * 0x88 is the very coarse Adapt value which is two
			 * times of the largest fine Adapt value (0x7F)
			 */
			new_adapt = 0x88;
	}

	return new_adapt;
}

static void ufs_qcom_limit_max_gear(struct ufs_hba *hba,
				    enum ufs_hs_gear_tag gear)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr *pwr_info = &hba->max_pwr_info.info;
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;

	host_pwr_cap->hs_tx_gear = gear;
	host_pwr_cap->hs_rx_gear = gear;
	pwr_info->gear_tx = gear;
	pwr_info->gear_rx = gear;

	dev_warn(hba->dev, "Limited max gear of host and device to HS-G%d\n", gear);
}

static void ufs_qcom_fixup_tx_adapt_l0l1l2l3(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr *pwr_info = &hba->max_pwr_info.info;
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	u32 old_adapt, new_adapt, actual_adapt;
	bool limit_speed = false;
	int err;

	if (host->hw_ver.major != 0x7 || host->hw_ver.minor > 0x1 ||
	    host_pwr_cap->hs_tx_gear <= UFS_HS_G5 ||
	    pwr_info->gear_tx <= UFS_HS_G5)
		return;

	err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_PEERRXHSG6ADAPTINITIALL0L1L2L3), &old_adapt);
	if (err)
		goto out;

	if (old_adapt > ADAPT_L0L1L2L3_LENGTH_MAX) {
		dev_err(hba->dev, "PA_PeerRxHsG6AdaptInitialL0L1L2L3 value (0x%x) exceeds MAX\n",
			old_adapt);
		err = -ERANGE;
		goto out;
	}

	new_adapt = ufs_qcom_double_t_adapt_l0l1l2l3(old_adapt);
	dev_dbg(hba->dev, "Original PA_PeerRxHsG6AdaptInitialL0L1L2L3 = 0x%x, new value = 0x%x\n",
		old_adapt, new_adapt);

	/*
	 * 0x8C is the max possible value allowed by UniPro v3.0 spec, some HWs
	 * can accept 0x8D but some cannot.
	 */
	if (new_adapt <= ADAPT_L0L1L2L3_LENGTH_MAX ||
	    (new_adapt == ADAPT_L0L1L2L3_LENGTH_MAX + 1 && host->hw_ver.minor == 0x1)) {
		err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_PEERRXHSG6ADAPTINITIALL0L1L2L3),
				     new_adapt);
		if (err)
			goto out;

		err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_PEERRXHSG6ADAPTINITIALL0L1L2L3),
				     &actual_adapt);
		if (err)
			goto out;

		if (actual_adapt != new_adapt) {
			limit_speed = true;
			dev_warn(hba->dev, "PA_PeerRxHsG6AdaptInitialL0L1L2L3 0x%x, expect 0x%x\n",
				 actual_adapt, new_adapt);
		}
	} else {
		limit_speed = true;
		dev_warn(hba->dev, "New PA_PeerRxHsG6AdaptInitialL0L1L2L3 (0x%x) is too large!\n",
			 new_adapt);
	}

	err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_PEERRXHSG6ADAPTREFRESHL0L1L2L3), &old_adapt);
	if (err)
		goto out;

	if (old_adapt > ADAPT_L0L1L2L3_LENGTH_MAX) {
		dev_err(hba->dev, "PA_PeerRxHsG6AdaptRefreshL0L1L2L3 value (0x%x) exceeds MAX\n",
			old_adapt);
		err = -ERANGE;
		goto out;
	}

	new_adapt = ufs_qcom_double_t_adapt_l0l1l2l3(old_adapt);
	dev_dbg(hba->dev, "Original PA_PeerRxHsG6AdaptRefreshL0L1L2L3 = 0x%x, new value = 0x%x\n",
		old_adapt, new_adapt);

	/*
	 * 0x8C is the max possible value allowed by UniPro v3.0 spec, some HWs
	 * can accept 0x8D but some cannot.
	 */
	if (new_adapt <= ADAPT_L0L1L2L3_LENGTH_MAX ||
	    (new_adapt == ADAPT_L0L1L2L3_LENGTH_MAX + 1 && host->hw_ver.minor == 0x1)) {
		err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_PEERRXHSG6ADAPTREFRESHL0L1L2L3),
				     new_adapt);
		if (err)
			goto out;

		err = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_PEERRXHSG6ADAPTREFRESHL0L1L2L3),
				     &actual_adapt);
		if (err)
			goto out;

		if (actual_adapt != new_adapt) {
			limit_speed = true;
			dev_warn(hba->dev, "PA_PeerRxHsG6AdaptRefreshL0L1L2L3 0x%x, expect 0x%x\n",
				 new_adapt, actual_adapt);
		}
	} else {
		limit_speed = true;
		dev_warn(hba->dev, "New PA_PeerRxHsG6AdaptRefreshL0L1L2L3 (0x%x) is too large!\n",
			 new_adapt);
	}

out:
	if (limit_speed || err)
		ufs_qcom_limit_max_gear(hba, UFS_HS_G5);
}

static void ufs_qcom_apply_static_txeq_settings(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr *pwr_info = &hba->max_pwr_info.info;
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	u32 lpd = hba->lanes_per_direction;
	u32 *host_txeq, *device_txeq;
	u32 local_precodeen = 0;
	u32 peer_precodeen = 0;
	u32 setting = 0;
	int lane, err = 0;

	if (host->hw_ver.major < 0x7 ||
	    host_pwr_cap->hs_tx_gear <= UFS_HS_G5 ||
	    pwr_info->gear_tx <= UFS_HS_G5 ||
	    !host->txeq_settings_g6)
		return;

	if (pwr_info->lane_tx > lpd || pwr_info->lane_rx > lpd) {
		err = -EINVAL;
		dev_err(hba->dev, "Lane numbers mismatch, cannot apply static TX EQ settings\n");
		goto out;
	}

	host_txeq = host->txeq_settings_g6;
	device_txeq = host_txeq + lpd * TXEQ_SETTINGS_TUPLE_SZ;

	for (lane = 0; lane < pwr_info->lane_tx; lane++) {
		setting |= TX_HS_PRESHOOT_BITS(lane, host_txeq[0]);
		setting |= TX_HS_DEEMPHASIS_BITS(lane, host_txeq[1]);

		if (host_txeq[2]) {
			local_precodeen |= PRECODEEN_TX_BIT(lane);
			peer_precodeen |= PRECODEEN_RX_BIT(lane);
		}

		host_txeq += TXEQ_SETTINGS_TUPLE_SZ;
	}

	err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_TXEQG6SETTING), setting);
	if (err)
		goto out;

	setting = 0;
	for (lane = 0; lane < pwr_info->lane_rx; lane++) {
		setting |= TX_HS_PRESHOOT_BITS(lane, device_txeq[0]);
		setting |= TX_HS_DEEMPHASIS_BITS(lane, device_txeq[1]);

		if (device_txeq[2]) {
			peer_precodeen |= PRECODEEN_TX_BIT(lane);
			local_precodeen |= PRECODEEN_RX_BIT(lane);
		}

		device_txeq += TXEQ_SETTINGS_TUPLE_SZ;
	}

	err = ufshcd_dme_peer_set(hba, UIC_ARG_MIB(PA_TXEQG6SETTING), setting);
	if (err)
		goto out;

	if (!local_precodeen && !peer_precodeen) {
		dev_dbg(hba->dev, "Pre-Coding is not required for either sides\n");
		goto out;
	}

	/* Set local PA_PreCodeEn */
	err = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_PRECODEEN), local_precodeen);
	if (err) {
		dev_err(hba->dev, "Failed to set local PA_PreCodeEn: %d\n",
			err);
		goto out;
	}

	/* Set peer PA_PreCodeEn */
	err = ufshcd_dme_peer_set(hba, UIC_ARG_MIB(PA_PRECODEEN), peer_precodeen);
	if (err) {
		dev_err(hba->dev, "Failed to set peer PA_PreCodeEn: %d\n",
			err);
		goto out;
	}

out:
	if (err) {
		ufs_qcom_limit_max_gear(hba, UFS_HS_G5);
	} else {
		host_txeq = host->txeq_settings_g6;
		device_txeq = host_txeq + lpd * TXEQ_SETTINGS_TUPLE_SZ;

		for (lane = 0; lane < pwr_info->lane_tx; lane++) {
			dev_info(hba->dev, "%s: Applied static Host TX EQ settings: Lane %u - PreShoot %u, DeEmphasis %u, PreCodeEn %d\n",
				 __func__, lane, host_txeq[0], host_txeq[1],
				 host_txeq[2]);
			host_txeq += TXEQ_SETTINGS_TUPLE_SZ;
		}

		for (lane = 0; lane < pwr_info->lane_rx; lane++) {
			dev_info(hba->dev, "%s: Applied static Device TX EQ settings: Lane %u - PreShoot %u, DeEmphasis %u, PreCodeEn %d\n",
				 __func__, lane, device_txeq[0], device_txeq[1],
				 device_txeq[2]);
			device_txeq += TXEQ_SETTINGS_TUPLE_SZ;
		}
	}
}

static void ufs_qcom_update_tx_tfs_trailing_units(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 val, ret;

	if (hba->dev_info.wspecversion < 0x500 || host->hw_ver.major < 0x7)
		return;

	ret = ufshcd_dme_peer_set(hba,
				  UIC_ARG_MIB(PA_TxTFSTrailingUnits),
				  TFS_TRAILING_UNITS_32);
	if (ret) {
		dev_err(hba->dev, "Failed to set device PA_TxTFSTrailingUnits\n");
		goto limit_HS_G5;
	}

	/* Read back for verification */
	ret = ufshcd_dme_peer_get(hba,
				  UIC_ARG_MIB(PA_TxTFSTrailingUnits),
				  &val);
	if (ret) {
		dev_err(hba->dev, "Failed to get device PA_TxTFSTrailingUnits\n");
		goto limit_HS_G5;
	}

	if (val != TFS_TRAILING_UNITS_32) {
		dev_err(hba->dev, "Device PA_TxTFSTrailingUnits was not updated\n");
		goto limit_HS_G5;
	}

	return;

limit_HS_G5:
	ufs_qcom_limit_max_gear(hba, UFS_HS_G5);
}

static int ufs_qcom_apply_dev_quirks(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	unsigned long flags = 0;
	int err = 0;

	spin_lock_irqsave(hba->host->host_lock, flags);
	/* Set the default auto-hiberate idle timer value to 5ms */
	hba->ahit = FIELD_PREP(UFSHCI_AHIBERN8_TIMER_MASK, 5) |
		    FIELD_PREP(UFSHCI_AHIBERN8_SCALE_MASK, 3);
	/* Set the clock gating delay to performance mode */
	hba->clk_gating.delay_ms = UFS_QCOM_CLK_GATING_DELAY_MS_PERF;
	spin_unlock_irqrestore(hba->host->host_lock, flags);

	ufs_qcom_update_tx_tfs_trailing_units(hba);

	ufs_qcom_fixup_tx_adapt_l0l1l2l3(hba);

	ufs_qcom_apply_static_txeq_settings(hba);

	if (hba->dev_quirks & UFS_DEVICE_QUIRK_HOST_PA_SAVECONFIGTIME)
		err = ufs_qcom_quirk_host_pa_saveconfigtime(hba);

	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_WDC)
		hba->dev_quirks |= UFS_DEVICE_QUIRK_HOST_PA_TACTIVATE;

	if (hba->dev_quirks & UFS_DEVICE_QUIRK_PA_TX_HSG1_SYNC_LENGTH)
		ufs_qcom_override_pa_tx_hsg1_sync_len(hba);

	if (hba->dev_info.wmanufacturerid == UFS_VENDOR_MICRON)
		hba->dev_quirks |= UFS_DEVICE_QUIRK_DELAY_BEFORE_LPM;

	if (host->hw_ver.major >= 0x7 && hba->dev_info.wmanufacturerid != UFS_VENDOR_SAMSUNG)
		hba->dev_quirks &= ~UFS_DEVICE_QUIRK_HOST_PA_TACTIVATE;

	if (hba->dev_quirks & UFS_DEVICE_QUIRK_HOST_PA_TACTIVATE) {
		dev_info(hba->dev, "wmanufacturerid=0x%x set QUIRK_HOST_PA_TACTIVATE\n",
			hba->dev_info.wmanufacturerid);
	}

	ufs_qcom_queue_fwork(host, host->boost_monitor_timer);

	return err;
}

static u32 ufs_qcom_get_ufs_hci_version(struct ufs_hba *hba)
{
	return ufshci_version(2, 0);
}

/* smmu has a 36-bit dma address range limitation */
static int ufs_qcom_set_dma_mask(struct ufs_hba *hba)
{
	return dma_set_mask_and_coherent(hba->dev, DMA_BIT_MASK(36));
}

static int ufs_qcom_icc_init(struct ufs_qcom_host *host)
{
	struct device *dev = host->hba->dev;
	int ret;

	host->icc_ddr = devm_of_icc_get(dev, "ufs-ddr");
	if (IS_ERR(host->icc_ddr))
		return dev_err_probe(dev, PTR_ERR(host->icc_ddr),
				    "failed to acquire interconnect path\n");

	host->icc_cpu = devm_of_icc_get(dev, "cpu-ufs");
	if (IS_ERR(host->icc_cpu))
		return dev_err_probe(dev, PTR_ERR(host->icc_cpu),
				    "failed to acquire interconnect path\n");

	/*
	 * Set Maximum bandwidth vote before initializing the UFS controller and
	 * device. Ideally, a minimal interconnect vote would suffice for the
	 * initialization, but a max vote would allow faster initialization.
	 */
	ret = ufs_qcom_icc_set_bw(host, ufs_qcom_bw_table[MODE_MAX][0][0].mem_bw,
				  ufs_qcom_bw_table[MODE_MAX][0][0].cfg_bw);
	if (ret < 0)
		return dev_err_probe(dev, ret, "failed to set bandwidth request\n");

	return 0;
}

static int ufs_qcom_init_bus_vote_sysfs(struct ufs_qcom_host *host)
{
	struct device *dev = host->hba->dev;
	int err;

	host->bus_vote.max_bus_bw.show = show_ufs_to_mem_max_bus_bw;
	host->bus_vote.max_bus_bw.store = store_ufs_to_mem_max_bus_bw;
	sysfs_attr_init(&host->bus_vote.max_bus_bw.attr);
	host->bus_vote.max_bus_bw.attr.name = "max_bus_bw";
	host->bus_vote.max_bus_bw.attr.mode = 0644;
	err = device_create_file(dev, &host->bus_vote.max_bus_bw);
	if (err)
		dev_err(dev, "%s: (%d) Failed to create sysfs entries\n",
			__func__, err);
	return err;
}

/**
 * ufs_qcom_advertise_quirks - advertise the known QCOM UFS controller quirks
 * @hba: host controller instance
 *
 * QCOM UFS host controller might have some non standard behaviours (quirks)
 * than what is specified by UFSHCI specification. Advertise all such
 * quirks to standard UFS host controller driver so standard takes them into
 * account.
 */
static void ufs_qcom_advertise_quirks(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (host->hw_ver.major == 0x2)
		hba->quirks |= UFSHCD_QUIRK_BROKEN_UFS_HCI_VERSION;

	if (host->hw_ver.major == 0x7 && host->hw_ver.minor == 0x1)
		hba->quirks |= UFSHCD_QUIRK_EXTENDED_TX_EQTR_ADAPT_LENGTH_L0L1L2L3;

	if (host->disable_lpm || host->broken_ahit_wa)
		hba->quirks |= UFSHCD_QUIRK_BROKEN_AUTO_HIBERN8;

	if (of_device_is_compatible(hba->dev->of_node, "qcom,sm8550-ufshc"))
		hba->quirks |= UFSHCD_QUIRK_BROKEN_LSDBS_CAP;

#if IS_ENABLED(CONFIG_SCSI_UFS_CRYPTO_QTI)
	hba->quirks |= UFSHCD_QUIRK_CUSTOM_CRYPTO_PROFILE;
#endif
}

static void ufs_qcom_set_caps(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (!host->disable_lpm) {
		hba->caps |= UFSHCD_CAP_CLK_GATING |
			UFSHCD_CAP_HIBERN8_WITH_CLK_GATING |
			UFSHCD_CAP_CLK_SCALING |
			UFSHCD_CAP_AUTO_BKOPS_SUSPEND |
			UFSHCD_CAP_AGGR_POWER_COLLAPSE |
			UFSHCD_CAP_WB_WITH_CLK_SCALING;
		if (ufs_qcom_is_genpd_supported(hba)) {
			hba->caps |= UFSHCD_CAP_RPM_AUTOSUSPEND;
			hba->caps &= ~(UFSHCD_CAP_CLK_GATING |
				       UFSHCD_CAP_HIBERN8_WITH_CLK_GATING);
		}
		if (!host->disable_wb_support)
			hba->caps |= UFSHCD_CAP_WB_EN;
	}

	if (host->hw_ver.major == 0x5 || host->hw_ver.major == 0x6)
		host->caps |= UFS_QCOM_CAP_SHARED_ICE;

	if (host->hw_ver.major >= 0x7)
		hba->caps |= UFSHCD_CAP_TX_EQUALIZATION;
}

static int ufs_qcom_unvote_qos_all(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_qcom_qos_req *ufs_qos_req = host->ufs_qos;
	struct qos_cpu_group *qcg;
	int err = 0, i;

	if (!host->ufs_qos)
		return 0;

	qcg = ufs_qos_req->qcg;
	for (i = 0; i < ufs_qos_req->num_groups; i++, qcg++) {
		flush_work(&qcg->vwork);
		if (!qcg->voted)
			continue;
		err = ufs_qcom_update_qos_constraints(qcg, QOS_MAX);
		if (err)
			dev_err(hba->dev, "Failed (%d) removing qos grp(%d)\n",
				err, i);
	}
	return err;
}

static void ufs_qcom_wait_for_cq_hp_update(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	/*
	 * Clock gating can race and turn off clocks before the CQ HP update
	 * can be completed. This leads to CQ HP and TP out of sync and leads to
	 * abort errors.
	 * Loop and Sleep until the CQ Head update is done.
	 * See ufs_qcom_esi_handler().
	 */
	if (hba->mcq_enabled) {
		while (atomic_read(&host->cqhp_update_pending))
			/* Wait for 10 - 20 msec */
			usleep_range(10 * 1000, 20 * 1000);
	}
}

/**
 * ufs_qcom_setup_clocks - enables/disable clocks
 * @hba: host controller instance
 * @on: If true, enable clocks else disable them.
 * @status: PRE_CHANGE or POST_CHANGE notify
 *
 * Return: 0 on success, non-zero on failure.
 */
static int ufs_qcom_setup_clocks(struct ufs_hba *hba, bool on,
				 enum ufs_notify_change_status status)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err = 0;
	struct phy *phy;
	u32 mode;

	/*
	 * In case ufs_qcom_init() is not yet done, simply ignore.
	 * This ufs_qcom_setup_clocks() shall be called from
	 * ufs_qcom_init() after init is done.
	 */
	if (!host)
		return 0;

	phy =  host->generic_phy;
	switch (status) {
	case PRE_CHANGE:
		if (on) {
			ufs_qcom_icc_update_bw(host);
			if (ufs_qcom_is_link_hibern8(hba)) {
				err = ufs_qcom_enable_lane_clks(host);
				if (err) {
					dev_err(hba->dev, "%s: enable lane clks failed, ret=%d\n",
							__func__, err);
					return err;
				}
				ufs_qcom_phy_set_src_clk_h8_exit(phy);
			}

			if (!host->ref_clki->enabled) {
				err = clk_prepare_enable(host->ref_clki->clk);
				if (!err)
					host->ref_clki->enabled = on;
				else
					dev_err(hba->dev, "%s: Fail dev-ref-clk enabled, ret=%d\n",
						__func__, err);
			}

			if (!host->core_unipro_clki->enabled) {
				err = clk_prepare_enable(host->core_unipro_clki->clk);
				if (!err)
					host->core_unipro_clki->enabled = on;
				else
					dev_err(hba->dev, "%s: Fail core-unipro-clk enabled, ret=%d\n",
						__func__, err);
			}
		} else {
			if (!ufs_qcom_is_link_active(hba)) {
				ufs_qcom_wait_for_cq_hp_update(hba);
				clk_disable_unprepare(host->core_unipro_clki->clk);
				host->core_unipro_clki->enabled = on;

				err = ufs_qcom_phy_power_off(hba);
				if (err) {
					dev_err(hba->dev, "%s: phy power off failed, ret=%d\n",
						__func__, err);
					return err;
				}
				ufs_qcom_dev_ref_clk_ctrl(host, false);

				clk_disable_unprepare(host->ref_clki->clk);
				host->ref_clki->enabled = on;
			}
		}
		break;
	case POST_CHANGE:
		if (!on) {
			if (ufs_qcom_is_link_hibern8(hba)) {
				ufs_qcom_phy_set_src_clk_h8_enter(phy);
				/*
				 * As XO is set to the source of lane clocks, hence
				 * disable lane clocks to unvote on XO and allow XO shutdown
				 */
				ufs_qcom_disable_lane_clks(host);
			}

			ufs_qcom_icc_set_bw(host, ufs_qcom_bw_table[MODE_MIN][0][0].mem_bw,
				ufs_qcom_bw_table[MODE_MIN][0][0].cfg_bw);

			err = ufs_qcom_unvote_qos_all(hba);
			cancel_dwork_unvote_cpufreq(hba);
			idle_start = ktime_get();
		} else {
			err = ufs_qcom_phy_power_on(hba);
			if (err) {
				dev_err(hba->dev, "%s: phy power on failed, ret = %d\n",
						 __func__, err);
				return err;
			}

			if (ufshcd_is_hs_mode(&hba->pwr_info))
				ufs_qcom_dev_ref_clk_ctrl(host, true);

			for (mode = 0; mode < UFS_QCOM_BER_MODE_MAX; mode++)
				idle_time[mode] += ktime_to_ms(ktime_sub(ktime_get(),
									idle_start));

			if (!ufshcd_is_clkscaling_supported(hba) ||
			    atomic_read(&host->scale_up))
				ufs_qcom_queue_fwork(host, host->boost_monitor_timer);
		}
		if (!err)
			atomic_set(&host->clks_on, on);
		break;
	}
	ufs_qcom_log_str(host, "#,%d,%d,%d\n", status, on, err);
	if (host->dbg_en)
		trace_ufs_qcom_setup_clocks(dev_name(hba->dev), status, on, err);

	return err;
}

static int
ufs_qcom_reset_assert(struct reset_controller_dev *rcdev, unsigned long id)
{
	struct ufs_qcom_host *host = rcdev_to_ufs_host(rcdev);

	ufs_qcom_assert_reset(host->hba);
	/* provide 1ms delay to let the reset pulse propagate. */
	usleep_range(1000, 1100);
	return 0;
}

static int
ufs_qcom_reset_deassert(struct reset_controller_dev *rcdev, unsigned long id)
{
	struct ufs_qcom_host *host = rcdev_to_ufs_host(rcdev);

	ufs_qcom_deassert_reset(host->hba);

	/*
	 * after reset deassertion, phy will need all ref clocks,
	 * voltage, current to settle down before starting serdes.
	 */
	usleep_range(1000, 1100);
	return 0;
}

static const struct reset_control_ops ufs_qcom_reset_ops = {
	.assert = ufs_qcom_reset_assert,
	.deassert = ufs_qcom_reset_deassert,
};

#ifndef MODULE
static int __init get_android_boot_dev(char *str)
{
	strscpy(android_boot_dev, str, ANDROID_BOOT_DEV_MAX);
	return 1;
}
__setup("androidboot.bootdevice=", get_android_boot_dev);
#endif

static int ufs_qcom_parse_reg_info(struct ufs_qcom_host *host, char *name,
				   struct ufs_vreg **out_vreg)
{
	int ret = 0;
	char prop_name[MAX_PROP_SIZE];
	struct ufs_vreg *vreg = NULL;
	struct device *dev = host->hba->dev;
	struct device_node *np = dev->of_node;

	if (!np) {
		dev_err(dev, "%s: non DT initialization\n", __func__);
		goto out;
	}

	snprintf(prop_name, MAX_PROP_SIZE, "%s-supply", name);
	if (!of_parse_phandle(np, prop_name, 0)) {
		dev_info(dev, "%s: Unable to find %s regulator, assuming enabled\n",
			 __func__, prop_name);
		ret = -ENODEV;
		goto out;
	}

	vreg = devm_kzalloc(dev, sizeof(*vreg), GFP_KERNEL);
	if (!vreg)
		return -ENOMEM;

	vreg->name = name;

	snprintf(prop_name, MAX_PROP_SIZE, "%s-max-microamp", name);
	ret = of_property_read_u32(np, prop_name, &vreg->max_uA);
	if (ret) {
		dev_err(dev, "%s: unable to find %s err %d\n",
			__func__, prop_name, ret);
		goto out;
	}

	vreg->reg = devm_regulator_get(dev, vreg->name);
	if (IS_ERR(vreg->reg)) {
		ret = PTR_ERR(vreg->reg);
		dev_err(dev, "%s: %s get failed, err=%d\n",
			__func__, vreg->name, ret);
	}

out:
	if (!ret)
		*out_vreg = vreg;
	return ret;
}

static void ufs_qcom_save_host_ptr(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int id;

	if (!hba->dev->of_node)
		return;

	/* Extract platform data */
	id = of_alias_get_id(hba->dev->of_node, "ufshc");
	if (id <= 0)
		dev_err(hba->dev, "Failed to get host index %d\n", id);
	else if (id <= MAX_UFS_QCOM_HOSTS)
		ufs_qcom_hosts[id - 1] = host;
	else
		dev_err(hba->dev, "invalid host index %d\n", id);
}

static int tag_to_cpu(struct ufs_hba *hba, unsigned int tag)
{
	struct ufshcd_lrb *lrbp = &hba->lrb[tag];

	if (lrbp && lrbp->cmd && scsi_cmd_to_rq(lrbp->cmd))
		return blk_mq_rq_cpu(scsi_cmd_to_rq(lrbp->cmd));
	return -EINVAL;
}

static struct qos_cpu_group *cpu_to_group(struct ufs_qcom_qos_req *r,
					  unsigned int cpu)
{
	int i;
	struct qos_cpu_group *g = r->qcg;

	if (cpu > num_possible_cpus())
		return NULL;
	for (i = 0; i < r->num_groups; i++, g++) {
		if (cpumask_test_cpu(cpu, &g->mask))
			return &r->qcg[i];
	}
	return NULL;
}

static int ufs_qcom_update_qos_constraints(struct qos_cpu_group *qcg,
					   enum constraint type)
{
	unsigned int vote;
	int cpu, err;
	struct dev_pm_qos_request *qos_req = qcg->qos_req;

	if (type == QOS_MAX)
		vote = S32_MAX;
	else
		vote = qcg->votes[type];

	dev_dbg(qcg->host->hba->dev, "%s: qcg: %p | const: %d\n",
		__func__, qcg, type);
	if (qcg->curr_vote == vote)
		return 0;
	for_each_cpu(cpu, &qcg->mask) {
		err = dev_pm_qos_update_request(qos_req, vote);
		dev_dbg(qcg->host->hba->dev, "%s: vote: %d | cpu: %d | qos_req: %p\n",
			__func__, vote, cpu, qos_req);
		if (err < 0)
			return err;
		++qos_req;
	}
	if (type == QOS_MAX)
		qcg->voted = false;
	else
		qcg->voted = true;
	qcg->curr_vote = vote;

	if (qcg->host->dbg_en)
		trace_ufs_qcom_update_qos_constraints(vote, qcg - qcg->host->ufs_qos->qcg);

	return 0;
}

static void ufs_qcom_qos_vote_group(struct qos_cpu_group *qcg, struct ufs_hba *hba, int cpu)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (qcg->perf_core && !host->cpufreq_dis)
		atomic_inc(&host->num_reqs_threshold);

	if (qcg->voted) {
		dev_dbg(qcg->host->hba->dev, "%s: qcg: %p | Mask: 0x%lx - Already voted - return\n",
			__func__, qcg, qcg->mask.bits[0]);
		return;
	}
	queue_work(host->ufs_qos->workq, &qcg->vwork);
	dev_dbg(hba->dev, "Queued QoS work- cpu: %d\n", cpu);
}

/*
 * Vote QoS for the calling CPU's group.
 */
static void ufs_qcom_qos_vote_current_cpu(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct qos_cpu_group *qcg;
	int cpu;

	if (!host->ufs_qos)
		return;

	cpu = raw_smp_processor_id();
	qcg = cpu_to_group(host->ufs_qos, cpu);
	if (!qcg)
		return;

	ufs_qcom_qos_vote_group(qcg, hba, cpu);
}

static void ufs_qcom_qos(struct ufs_hba *hba, int tag)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufshcd_lrb *lrbp = &hba->lrb[tag];
	struct qos_cpu_group *qcg;
	int cpu;

	if (!host->ufs_qos)
		return;

	if (!lrbp->cmd) {
		ufs_qcom_qos_vote_current_cpu(hba);
		return;
	}

	cpu = tag_to_cpu(hba, tag);
	if (cpu < 0)
		return;
	qcg = cpu_to_group(host->ufs_qos, cpu);
	if (!qcg)
		return;

	ufs_qcom_qos_vote_group(qcg, hba, cpu);
}

static void ufs_qcom_vote_work(struct work_struct *work)
{
	int err;
	struct qos_cpu_group *qcg = container_of(work, struct qos_cpu_group,
						 vwork);

	err = ufs_qcom_update_qos_constraints(qcg, QOS_PERF);
	if (err)
		dev_err(qcg->host->hba->dev, "%s: update qos - failed: %d\n",
			__func__, err);
}

static int ufs_qcom_setup_qos(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct device *dev = hba->dev;
	struct ufs_qcom_qos_req *qr = host->ufs_qos;
	struct qos_cpu_group *qcg = qr->qcg;
	struct cpufreq_policy *policy;
	int i, err;

	for (i = 0; i < qr->num_groups; i++, qcg++) {
		qcg->qos_req = kcalloc(cpumask_weight(&qcg->mask),
					sizeof(struct dev_pm_qos_request),
					GFP_KERNEL);
		if (!qcg->qos_req) {
			err = -ENOMEM;
			if (!i)
				return err;
			goto free_mem;
		}
		dev_dbg(dev, "%s: qcg: %p | mask: 0x%lx | mask-wt: %d | qos_req: %p\n",
			__func__, qcg, qcg->mask.bits[0], cpumask_weight(&qcg->mask),
			qcg->qos_req);
		err = add_group_qos(qcg, S32_MAX);
		if (err < 0) {
			dev_err(dev, "Fail (%d) add qos-req: grp-%d\n",
				err, i);
			if (!i) {
				kfree(qcg->qos_req);
				return err;
			}
			goto free_mem;
		}
		INIT_WORK(&qcg->vwork, ufs_qcom_vote_work);
	}

	for (i = 0; i < host->num_cpus; i++) {
		policy = cpufreq_cpu_get(host->cpu_info[i].first_cpu);
		if (!policy) {
			dev_err(dev, "Failed cpufreq policy,cpu=%u\n", host->cpu_info[i].first_cpu);
			host->cpufreq_dis = true;
			break;
		}
		host->cpu_info[i].min_cpu_scale_freq = policy->cpuinfo.min_freq;
		host->cpu_info[i].max_cpu_scale_freq = policy->cpuinfo.max_freq;
		cpufreq_cpu_put(policy);
	}

	if (!host->cpufreq_dis) {
		err = ufs_qcom_init_cpu_minfreq_req(host);
		if (err) {
			dev_err(dev, "Failed to register for freq_qos: %d\n",
				err);
			host->cpufreq_dis = true;
		} else {
			INIT_DELAYED_WORK(&host->fwork, ufs_qcom_cpufreq_dwork);
		}
	}
	qr->workq = create_singlethread_workqueue("qc_ufs_qos_swq");
	if (qr->workq)
		return 0;
	err = -1;
free_mem:
	while (i--) {
		kfree(qcg->qos_req);
		qcg--;
	}
	return err;
}

static void ufs_qcom_qos_init(struct ufs_hba *hba)
{
	struct device *dev = hba->dev;
	struct device_node *np = dev->of_node;
	struct device_node *group_node;
	struct ufs_qcom_qos_req *qr;
	struct qos_cpu_group *qcg;
	bool is_perf;
	u32 cluster_id;
	int i, err;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	host->cpufreq_dis = true;

	if (!host->cpu_info) {
		dev_err(hba->dev, "%s: No cpu_info provided, disabling QoS\n",
			__func__);
		return;
	}

	/*
	 * In a system where CPUs are partially populated, the cpu mapping
	 * would be rearranged. Disable the QoS and CPU frequency scaling
	 * in that case. The UFS performance may be impacted.
	 * Check sys/devices/system/cpu/possible for possible cause of
	 * performance degradation.
	 */

	if (ufs_qcom_partial_cpu_found(host) && !host->is_qultivate_support) {
		dev_err(hba->dev, "%s: QoS disabled. Check partial CPUs\n",
			__func__);
		return;
	}

	if (!of_get_available_child_count(np)) {
		dev_err(dev, "QoS groups undefined\n");
		return;
	}

	qr = kzalloc(sizeof(*qr), GFP_KERNEL);
	if (!qr)
		return;

	host->ufs_qos = qr;
	qr->num_groups = of_get_available_child_count(np);
	dev_dbg(hba->dev, "num-groups: %d\n", qr->num_groups);

	qcg = kzalloc(sizeof(*qcg) * qr->num_groups, GFP_KERNEL);
	if (!qcg) {
		kfree(qr);
		host->ufs_qos = NULL;
		return;
	}
	qr->qcg = qcg;

	for_each_available_child_of_node(np, group_node) {
		is_perf = of_property_read_bool(group_node, "perf");

		/*
		 * Enable per-cluster one-to-one mapping only when the DT property
		 * "cluster-id" is present. Otherwise fall back to the original
		 * perf/non-perf property-based mask assignment.
		 */
		if (!of_property_read_u32(group_node, "cluster-id", &cluster_id)) {
			if (cluster_id >= host->num_cpus) {
				dev_err(hba->dev, "Invalid cluster-id %u, max %d\n",
					cluster_id, host->num_cpus - 1);
				goto out_vote_err;
			}
			qcg->mask.bits[0] =
				host->cpu_info[cluster_id].available_cluster_mask.bits[0];
		} else {
			qcg->mask.bits[0] = is_perf ? host->qos_perf_mask.bits[0]
						    : host->qos_non_perf_mask.bits[0];
		}

		if (is_perf) {
			qcg->perf_core = true;
			host->cpufreq_dis = false;
		} else if (host->enforce_high_irq_cpus) {
			qcg->perf_core = true;
		}

		err = of_property_count_u32_elems(group_node, "vote");
		if (err <= 0) {
			dev_err(dev, "1 vote is needed, bailing out: %d\n",
				err);
			goto out_err;
		}
		qcg->votes = kmalloc(sizeof(*qcg->votes) * err, GFP_KERNEL);
		if (!qcg->votes)
			goto out_err;
		for (i = 0; i < err; i++) {
			if (of_property_read_u32_index(group_node, "vote", i,
						       &qcg->votes[i]))
				goto out_vote_err;
		}
		dev_dbg(dev, "%s: qcg: %p\n", __func__, qcg);
		qcg->host = host;
		++qcg;
	}
	if (ufs_qcom_setup_qos(hba))
		goto out_vote_err;
	return;
out_vote_err:
	for (i = 0, qcg = qr->qcg; i < qr->num_groups; i++, qcg++)
		kfree(qcg->votes);
out_err:
	kfree(qr->qcg);
	kfree(qr);
	host->ufs_qos = NULL;
	kfree(host->cpu_info);
	host->cpu_info = NULL;
}

/**
 * cpu_to_cluster_id - cpu to cluster id mapping.
 * @hba: per adapter instance
 * Return cluster id associated with the cpu
 */
static int cpu_to_cluster_id(struct ufs_qcom_host *host, u32 cpu)
{
	int i;

	for (i = 0; i < host->num_cpus; i++) {
		if (cpumask_test_cpu(cpu, &host->cpu_info[i].default_cluster_mask))
			break;
	}
	return i;
}

/**
 * ufs_qcom_get_new_esi_affinity - Get new CQ esi affinity
 * from the available CPU within the cluster.
 * @cid: Cluster id
 * @pos: CQ/CPU number
 */

static void ufs_qcom_get_new_esi_affinity(struct ufs_qcom_host *host, int cid, int pos)
{
	int i;
	int max_cpu = host->cpu_info[cid].last_cpu;
	int min_cpu = host->cpu_info[cid].first_cpu;

	for (i = max_cpu; i >= min_cpu; i--) {
		if (cpumask_test_cpu(i, &host->esi_mask))
			continue;
		host->esi_affinity_mask[pos] = i;
		break;
	}
}

/**
 * ufs_qcom_first_partial_cpu - Get first partial cpu index.
 * This would be last cpu from the first partial cpu cluster.
 *
 * Return last cpu from the first partial cpu cluster.
 */
static int ufs_qcom_first_partial_cpu(struct ufs_qcom_host *host)
{
	int i;
	int index = -1;

	for (i = 0 ; i < host->num_cpus; i++) {
		if (cpumask_weight(&host->cpu_info[i].available_cluster_mask) !=
			(cpumask_weight(&host->cpu_info[i].default_cluster_mask))) {
			index = host->cpu_info[i].last_cpu + 1;
			break;
		}
	}
	return index;
}


/**
 * ufs_qcom_update_esi_affinity_mask - Update esi affinity for all CQ.
 * THis is called only for partial cpu case to update esi_affinity mask
 * due to some partial cpu availability.
 */
static void ufs_qcom_update_esi_affinity_mask(struct ufs_qcom_host *host, int num_cqs)
{
	cpumask_t localclustermask[MAX_NUM_CLUSTERS];
	int cid = -1;
	int  first_hole_index = -1;
	int i, j, pos = 0;
	int last_cpu = -1;
	int qultivate_cid = -1;
	u32 cpu;

	first_hole_index = ufs_qcom_first_partial_cpu(host);

	if (first_hole_index == -1) {
		dev_info(host->hba->dev, "Not a partial cpu device, any cpu could be disabled using sysfs\n");
		return;
	}

	for (i = 0 ; i < host->num_cpus; i++)
		cpumask_copy(&localclustermask[i], &host->cpu_info[i].available_cluster_mask);

	qultivate_cid = cpu_to_cluster_id(host, first_hole_index);

  /**
   *  If any of CPU from any cluster is Fused, hole is created at last index
   *  of that clusters. All higher clusters is left shifted and hole is filled.
   *  This happen recursively for all clusters.
   *
   *  Out loop traverse from start of clusters to end of the clusters and inner loop traverse from
   *  next clusters to end of clusters. If any hole is created in current cluster, all subsequent
   *  cluster is left shited by no of hole present in current cluster.
   *
   *          c0      c1       c2
   *      |0  1  2| 3  4  5 |  6  7 |   (Logical CPU Number)
   *     -----------------------------
   *      |2  3  4| 2  3  4 | 7  7  | (ESI Affinity)
   *     ----------------------------
   *
   *
   *                   |
   *                   |
   *                   |
   *                  \ /
   *
   *    |0  1 | 2  3  4  5| 6  7 |   (Logical CPU Number)
   *    ----------------------------
   *    |2 |3 |4 |2 |3 |7 |7 |X  |  updated Esi Affinity
   *    ---------------------------
   *
   *
   *
   *  If any of cpu from any cluster is Fused, hole is created at last index of that
   *  clusters. All higher clusters is shifted right and hole is filled. This happen
   *  recursively for all clusters.
   *
   *
   *  Outer loop(i) traverses from start of clusters to end of the clusters and inner
   *  loop traverse from next clusters to end of clusters. If any hole is created in
   *  current cluster index (i), all subsequent
   *  clusters is left shited by no of hole present in current cluster.
   */
	for (i = qultivate_cid ; i < (host->num_cpus - 1); i++) {
		pos = cpumask_weight(&host->cpu_info[i].default_cluster_mask) -
			cpumask_weight(&localclustermask[i]);
		for (j = i + 1; j < host->num_cpus ; j++) {
			if (pos)
				localclustermask[j].bits[0] =
					(host->cpu_info[j].available_cluster_mask.bits[0]) << pos;
		}
	}

	for (i = 0, j = 0 ; i < num_cqs; i++) {
		cpu = host->esi_affinity_mask[i];
		cid = cpu_to_cluster_id(host, cpu);

		if (BIT(i) & localclustermask[cid].bits[0]) {
			host->esi_affinity_mask[j] = host->esi_affinity_mask[i];
			j++;
		}
	}

	/* last logical cpu would be j */
	last_cpu = j;

	/**
	 * Loop through each of the esi affinity index, if value
	 * is less than first_hole_index no change is required,
	 * but if value is more than first_hole_index then get
	 * the new esi affinity from the available cpu available
	 */
	for (i = 0; i < last_cpu; i++) {
		cpu = host->esi_affinity_mask[i];
		cid = cpu_to_cluster_id(host, cpu);
		if (host->esi_affinity_mask[i] < first_hole_index)
			continue;
		else
			ufs_qcom_get_new_esi_affinity(host, cid, i);
	}

	/* Prepare the new esi_mask based on the updated esi_affinity */
	cpumask_clear(&host->esi_mask);
	/* Populate esi mask */
	for (i = 0; i < last_cpu; i++)
		cpumask_set_cpu(host->esi_affinity_mask[i], &host->esi_mask);
}


static void ufs_qcom_parse_irq_affinity(struct ufs_hba *hba)
{
	struct device *dev = hba->dev;
	struct device_node *np = dev->of_node;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int mask = 0, i;
	int num_cqs = 0;

	/*
	 * In a system where CPUs are partially populated, the cpu mapping
	 * would be rearranged. Disable irq affinity in that case.
	 * The UFS performance may be impacted.
	 * Check sys/devices/system/cpu/possible for possible cause of
	 * performance degradation.
	 */
	if (ufs_qcom_partial_cpu_found(host) && !host->is_qultivate_support)
		return;

	if (!np)
		return;

	if (!of_property_read_u32(np, "qcom,prime-mask", &mask))
		host->perf_mask.bits[0] = mask & cpu_possible_mask->bits[0];

	mask = 0;
	if (!of_property_read_u32(np, "qcom,silver-mask", &mask))
		host->def_mask.bits[0] = mask & cpu_possible_mask->bits[0];

	/* If device includes perf mask, enable dynamic irq affinity feature */
	if (host->perf_mask.bits[0])
		host->irq_affinity_support = true;

	mask = 0;
	if (of_find_property(dev->of_node, "qcom,esi-affinity-mask", &mask)) {
		num_cqs = mask/sizeof(*host->esi_affinity_mask);
		host->esi_affinity_mask = devm_kcalloc(hba->dev, num_cqs,
						sizeof(*host->esi_affinity_mask),
						GFP_KERNEL);
		if (!host->esi_affinity_mask)
			return;

		mask = of_property_read_variable_u32_array(np, "qcom,esi-affinity-mask",
				host->esi_affinity_mask, 0, num_cqs);

		if (mask < 0) {
			dev_info(dev, "Not found esi-affinity-mask property values\n");
			return;
		}

		/* Populate esi mask */
		for (i = 0; i < num_cqs; i++)
			cpumask_set_cpu(host->esi_affinity_mask[i], &host->esi_mask);

		if (ufs_qcom_partial_cpu_found(host))
			ufs_qcom_update_esi_affinity_mask(host, num_cqs);

		/* Ensure the esi-mask only includes possible CPUs. */
		cpumask_and(&host->esi_mask, &host->esi_mask, cpu_possible_mask);
	}
}

/* ufs_qcom_storage_boost_param_init - Init Storage boost param */
static void ufs_qcom_storage_boost_param_init(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	host->boost_monitor_timer = UFS_QCOM_LOAD_MON_DLY_MS;
	host->min_boost_thres = NUM_REQS_LOW_THRESH;
	host->max_boost_thres = NUM_REQS_HIGH_THRESH;
}

/* Returns the max mitigation level supported */
static int ufs_qcom_get_max_therm_state(struct thermal_cooling_device *tcd,
				  unsigned long *data)
{
	*data = UFS_QCOM_LVL_MAX_THERM;

	return 0;
}

/* Returns the current mitigation level */
static int ufs_qcom_get_cur_therm_state(struct thermal_cooling_device *tcd,
				  unsigned long *data)
{
	struct ufs_hba *hba = dev_get_drvdata(tcd->devdata);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	*data = host->uqt.curr_state;

	return 0;
}

/* Convert microseconds to Auto-Hibernate Idle Timer register value */
static u32 ufs_qcom_us_to_ahit(unsigned int timer)
{
	unsigned int scale;

	for (scale = 0; timer > UFSHCI_AHIBERN8_TIMER_MASK; ++scale)
		timer /= UFSHCI_AHIBERN8_SCALE_FACTOR;

	return FIELD_PREP(UFSHCI_AHIBERN8_TIMER_MASK, timer) |
	       FIELD_PREP(UFSHCI_AHIBERN8_SCALE_MASK, scale);
}

/* Sets the mitigation level to requested level */
static int ufs_qcom_set_cur_therm_state(struct thermal_cooling_device *tcd,
				  unsigned long data)
{
	struct ufs_hba *hba = dev_get_drvdata(tcd->devdata);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct scsi_device *sdev;

	if (data == host->uqt.curr_state)
		return 0;

	switch (data) {
	case UFS_QCOM_LVL_NO_THERM:
		dev_warn(tcd->devdata, "UFS host thermal mitigation stops\n");

		atomic_set(&host->therm_mitigation, 0);

		/* Set the default auto-hiberate idle timer to 5 ms */
		ufshcd_auto_hibern8_update(hba, ufs_qcom_us_to_ahit(5000));

		/* Set the default auto suspend delay to 3000 ms */
		shost_for_each_device(sdev, hba->host)
			pm_runtime_set_autosuspend_delay(&sdev->sdev_gendev,
						UFS_QCOM_AUTO_SUSPEND_DELAY);
		break;
	case UFS_QCOM_LVL_AGGR_THERM:
	case UFS_QCOM_LVL_MAX_THERM:
		dev_warn(tcd->devdata,
			"Going into UFS host thermal mitigation state, performance may be impacted before UFS host thermal mitigation stops\n");

		/* Stop setting hi-pri to requests and set irq affinity to default value */
		atomic_set(&host->therm_mitigation, 1);
		cancel_dwork_unvote_cpufreq(hba);
		ufs_qcom_set_sched_boost(hba, false);

		/* Set the default auto-hiberate idle timer to 1 ms */
		ufshcd_auto_hibern8_update(hba, ufs_qcom_us_to_ahit(1000));

		/* Set the default auto suspend delay to 100 ms */
		shost_for_each_device(sdev, hba->host)
			pm_runtime_set_autosuspend_delay(&sdev->sdev_gendev,
							 100);
		break;
	default:
		dev_err(tcd->devdata, "Invalid UFS thermal state (%lu)\n", data);
		return -EINVAL;
	}

	host->uqt.curr_state = data;

	return 0;
}

/**
 * ufs_qcom_enable_vccq_proxy_vote - read Device tree for
 * qcom,vccq-proxy-vote handle for additional vote on VCCQ
 * LDO during shutdown.
 * @hba: per adapter instance
 */
static void ufs_qcom_enable_vccq_proxy_vote(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err;

	ufs_qcom_parse_reg_info(host, "qcom,vccq-proxy-vote",
			&host->vccq_proxy_client);

	if (host->vccq_proxy_client) {
		err = ufs_qcom_enable_vreg(hba->dev, host->vccq_proxy_client);
		if (err)
			dev_err(hba->dev, "%s: failed enable vccq_proxy err=%d\n",
						__func__, err);
	}
}

struct thermal_cooling_device_ops ufs_thermal_ops = {
	.get_max_state = ufs_qcom_get_max_therm_state,
	.get_cur_state = ufs_qcom_get_cur_therm_state,
	.set_cur_state = ufs_qcom_set_cur_therm_state,
};

/* Static Algorithm */
static int ufs_qcom_config_alg1(struct ufs_hba *hba)
{
	int ret;
	unsigned int val, rx_aes;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	unsigned int num_aes_cores;

	ret = of_property_read_u32(host->np, "rx-alloc-percent", &val);
	if (ret < 0)
		return ret;

	num_aes_cores = ufshcd_readl(hba, REG_UFS_MEM_ICE_NUM_AES_CORES);
	ufshcd_writel(hba, STATIC_ALLOC_ALG1, REG_UFS_MEM_SHARED_ICE_CONFIG);
	/*
	 * DTS specifies the percent allocation to rx stream
	 * Calculation -
	 *  Num Tx stream = N_TOT - (N_TOT * percent of rx stream allocation)
	 */
	rx_aes = DIV_ROUND_CLOSEST(num_aes_cores * val, 100);
	val = rx_aes | ((num_aes_cores - rx_aes) << 8);
	ufshcd_writel(hba, val, REG_UFS_MEM_SHARED_ICE_ALG1_NUM_CORE);

	return 0;
}

/* Floor based algorithm */
static int ufs_qcom_config_alg2(struct ufs_hba *hba)
{
	int i, ret;
	unsigned int reg = REG_UFS_MEM_SHARED_ICE_ALG2_NUM_CORE_0;
	/* 6 values for each group, refer struct shared_ice_alg2_config */
	unsigned int override_val[6];
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	char name[8];

	memset(name, 0, sizeof(name));
	ufshcd_writel(hba, FLOOR_BASED_ALG2, REG_UFS_MEM_SHARED_ICE_CONFIG);
	for (i = 0; i < ARRAY_SIZE(alg2_config); i++) {
		int core = 0, task = 0;

		if (host->np) {
			snprintf(name, sizeof(name), "%s%d", "g", i);
			ret = of_property_read_variable_u32_array(host->np,
								  name,
								  override_val,
								  6, 6);
			/* Some/All parameters may be overwritten */
			if (ret > 0)
				__get_alg2_grp_params(override_val, &core,
						      &task);
			else
				get_alg2_grp_params(i, &core, &task);
		} else {
			get_alg2_grp_params(i, &core, &task);
		}
		/* Num Core and Num task are contiguous & configured for a group together */
		ufshcd_writel(hba, core, reg);
		reg += 4;
		ufshcd_writel(hba, task, reg);
		reg += 4;
	}

	return 0;
}

/* Instantaneous algorithm */
static int ufs_qcom_config_alg3(struct ufs_hba *hba)
{
	unsigned int val[4];
	int ret;
	unsigned int config;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	ret = of_property_read_variable_u32_array(host->np, "num-core", val,
						  4, 4);
	if (ret < 0)
		return ret;

	ufshcd_writel(hba, INSTANTANEOUS_ALG3, REG_UFS_MEM_SHARED_ICE_CONFIG);
	config = val[0] | (val[1] << 8) | (val[2] << 16) | (val[3] << 24);
	ufshcd_writel(hba, config, REG_UFS_MEM_SHARED_ICE_ALG3_NUM_CORE);

	return 0;
}

static int ufs_qcom_parse_shared_ice_config(struct ufs_hba *hba)
{
	struct device_node *np;
	int ret;
	const char *alg_name;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	np = of_parse_phandle(hba->dev->of_node, "shared-ice-cfg", 0);
	if (!np)
		return -ENOENT;

	/* Only 1 algo can be enabled, pick the first */
	host->np = of_get_next_available_child(np, NULL);
	if (!host->np) {
		dev_err(hba->dev, "Resort to default alg2\n");
		/* No overrides, use floor based as default */
		host->chosen_algo = FLOOR_BASED_ALG2;
		return 0;
	}

	ret = of_property_read_string(host->np, "alg-name", &alg_name);
	if (ret < 0)
		return ret;

	if (!strcmp(alg_name, "alg1"))
		host->chosen_algo = STATIC_ALLOC_ALG1;
	else if (!strcmp(alg_name, "alg2"))
		host->chosen_algo = FLOOR_BASED_ALG2;
	else if (!strcmp(alg_name, "alg3"))
		host->chosen_algo = INSTANTANEOUS_ALG3;
	else
		/* Absurd condition */
		return -ENODATA;
	return ret;
}

static int ufs_qcom_config_shared_ice(struct ufs_qcom_host *host)
{
	if (!is_shared_ice_supported(host))
		return 0;

	switch (host->chosen_algo) {
	case STATIC_ALLOC_ALG1:
		return ufs_qcom_config_alg1(host->hba);
	case FLOOR_BASED_ALG2:
		return ufs_qcom_config_alg2(host->hba);
	case INSTANTANEOUS_ALG3:
		return ufs_qcom_config_alg3(host->hba);
	default:
		dev_err(host->hba->dev, "Unknown shared ICE algo (%d)\n",
			host->chosen_algo);
	}
	return -EINVAL;
}

static int ufs_qcom_shared_ice_init(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (!is_shared_ice_supported(host))
		return 0;

	/* Shared ICE is enabled by default */
	return ufs_qcom_parse_shared_ice_config(hba);
}

static void ufs_qcom_setup_max_hs_gear(struct ufs_qcom_host *host)
{
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	u32 param0;

	if (host->hw_ver.major < 0x4) {
		host_pwr_cap->hs_tx_gear = UFS_HS_G3;
	} else {
		param0 = ufshcd_readl(host->hba, REG_UFS_PARAM0);
		host_pwr_cap->hs_tx_gear = UFS_QCOM_MAX_HS_GEAR(param0);
	}

	host_pwr_cap->hs_rx_gear = host_pwr_cap->hs_tx_gear;
}

static void ufs_qcom_register_minidump(uintptr_t vaddr, u64 size,
					const char *buf_name, u64 id)
{
	struct md_region md_entry;
	int ret;

	if (!msm_minidump_enabled())
		return;

	scnprintf(md_entry.name, sizeof(md_entry.name), "%s_%lld",
			buf_name, id);
	md_entry.virt_addr = vaddr;
	md_entry.phys_addr = virt_to_phys((void *)vaddr);
	md_entry.size = size;

	ret = msm_minidump_add_region(&md_entry);
	if (ret < 0) {
		pr_err("Failed to register UFS buffer %s in Minidump ret %d\n",
				buf_name, ret);
		return;
	}
}

static int ufs_qcom_panic_handler(struct notifier_block *nb,
					unsigned long e, void *p)
{
	struct ufs_qcom_host *host = container_of(nb, struct ufs_qcom_host, ufs_qcom_panic_nb);
	struct ufs_hba *hba = host->hba;
	int host_blocked = atomic_read(&hba->host->host_blocked);

	dev_err(hba->dev, "......dumping ufs info .......\n");

	dev_err(hba->dev, "UFS Host state=%d\n", hba->ufshcd_state);
	dev_err(hba->dev, "outstanding reqs=0x%lx tasks=0x%lx\n",
		hba->outstanding_reqs, hba->outstanding_tasks);
	dev_err(hba->dev, "saved_err=0x%x, saved_uic_err=0x%x\n",
		hba->saved_err, hba->saved_uic_err);
	dev_err(hba->dev, "Device power mode=%d, UIC link state=%d\n",
		hba->curr_dev_pwr_mode, hba->uic_link_state);
	dev_err(hba->dev, "PM in progress=%d, sys. suspended=%d\n",
		hba->pm_op_in_progress, hba->is_sys_suspended);

	dev_err(hba->dev, "Clk gate=%d\n", hba->clk_gating.state);
	dev_err(hba->dev, "last_hibern8_exit_tstamp at %lld us, hibern8_exit_cnt=%d\n",
		ktime_to_us(hba->ufs_stats.last_hibern8_exit_tstamp),
		hba->ufs_stats.hibern8_exit_cnt);
	dev_err(hba->dev, "error handling flags=0x%x, req. abort count=%d\n",
		hba->eh_flags, hba->req_abort_count);
	dev_err(hba->dev, "hba->ufs_version=0x%x, Host capabilities=0x%x, caps=0x%x\n",
		hba->ufs_version, hba->capabilities, hba->caps);
	dev_err(hba->dev, "quirks=0x%x, dev. quirks=0x%x\n", hba->quirks,
		hba->dev_quirks);

	dev_err(hba->dev, "[RX, TX]: gear=[%d, %d], lane[%d, %d], rate = %d\n",
		hba->pwr_info.gear_rx, hba->pwr_info.gear_tx,
		hba->pwr_info.lane_rx, hba->pwr_info.lane_tx,
		hba->pwr_info.hs_rate);

	dev_err(hba->dev, "UFS RPM level = %d\n", hba->rpm_lvl);
	dev_err(hba->dev, "UFS SPM level = %d\n", hba->spm_lvl);

	dev_err(hba->dev, "host_blocked=%d\n host_failed =%d\n Host self-block=%d\n",
		host_blocked, hba->host->host_failed, hba->host->host_self_blocked);
	dev_err(hba->dev, "............. ufs dump complete ..........\n");

	return NOTIFY_OK;
}

/*
 * ufs_qcom_parse_pbl_rst_workaround_flag - read bypass-pbl-rst-wa entry from DT
 */
static void ufs_qcom_parse_pbl_rst_workaround_flag(struct ufs_qcom_host *host)
{
	struct device_node *np = host->hba->dev->of_node;
	const char *str  = "qcom,bypass-pbl-rst-wa";

	if (!np)
		return;

	host->bypass_pbl_rst_wa = of_property_read_bool(np, str);
}

/*
 * ufs_qcom_parse_storage_boost_flag - read storage boost flag entry from DT
 */
static void ufs_qcom_parse_storage_boost_flag(struct ufs_qcom_host *host)
{
	struct device_node *np = host->hba->dev->of_node;

	if (!np)
		return;

	host->enforce_high_irq_cpus = of_property_read_bool(np, "qcom,enforce-high-irq-cpus");
}

/*
 * ufs_qcom_parse_max_cpus - read "qcom,max-cpus" entry from DT
 */
static void ufs_qcom_parse_max_cpus(struct ufs_qcom_host *host)
{
	struct device_node *np = host->hba->dev->of_node;

	if (!np)
		return;

	of_property_read_u32(np, "qcom,max-cpus", &host->max_cpus);
	if (!host->max_cpus) {
		dev_err(host->hba->dev, "%s: missing max-cpus DT.\n", __func__);
		host->max_cpus = 8;
	}
}

/*
 * ufs_qcom_parse_borken_ahit_workaround_flag - read broken-ahit-wa entry from DT
 */
static void ufs_qcom_parse_broken_ahit_workaround_flag(struct ufs_qcom_host *host)
{
	struct device_node *np = host->hba->dev->of_node;
	const char *str  = "qcom,broken-ahit-wa";

	if (!np)
		return;

	host->broken_ahit_wa = of_property_read_bool(np, str);
}

static void ufs_qcom_parse_static_txeq_settings(struct ufs_qcom_host *host)
{
	struct ufs_hba *hba = host->hba;
	struct device *dev = hba->dev;
	u32 num_lanes = hba->lanes_per_direction * 2;
	size_t count = num_lanes * TXEQ_SETTINGS_TUPLE_SZ;
	char prop_name[MAX_PROP_SIZE];
	const u32 *prop;
	int slen = 0, i, err;

	if (!hba->lanes_per_direction ||
	    hba->lanes_per_direction > PA_MAXDATALANES) {
		dev_err(dev, "Invalid number of lanes per direction: %u\n",
			hba->lanes_per_direction);
		return;
	}

	snprintf(prop_name, MAX_PROP_SIZE, "qcom,txeq-settings-g6-0x%04X",
		 host->device_id);
	prop = of_get_property(dev->of_node, prop_name, &slen);
	if (prop)
		goto skip_default_lookup;

	/* Fallback to search for default settings */
	snprintf(prop_name, MAX_PROP_SIZE, "qcom,txeq-settings-g6");
	prop = of_get_property(dev->of_node, prop_name, &slen);
	if (!prop)
		return;

skip_default_lookup:
	if (slen != sizeof(u32) * count) {
		dev_err(dev, "Invalid property %s provided.\n", prop_name);
		return;
	}

	host->txeq_settings_g6 = devm_kzalloc(dev, slen, GFP_KERNEL);
	if (!host->txeq_settings_g6)
		return;

	err = of_property_read_u32_array(dev->of_node, prop_name,
					 host->txeq_settings_g6, count);
	if (err) {
		host->txeq_settings_g6 = NULL;
		dev_err(dev, "Failed to read property %s: %d\n", prop_name,
			err);
		return;
	}

	for (i = 0; i < count; i++) {
		if (host->txeq_settings_g6[i] > 7) {
			dev_err(dev, "Invalid TX EQ setting (%d) provided in property %s.\n",
				host->txeq_settings_g6[i], prop_name);
			host->txeq_settings_g6 = NULL;
			break;
		}
	}
}

/*
 * Read sdam register for ufs device identification using
 * nvmem interface and accordingly set phy submode.
 */
static void ufs_qcom_read_nvmem_cell(struct ufs_qcom_host *host)
{
	size_t len;
	u8 *data;
	struct nvmem_cell *nvmem_cell;
	struct device_node *np = host->hba->dev->of_node;

	nvmem_cell = nvmem_cell_get(host->hba->dev, "ufs_dev");
	if (IS_ERR(nvmem_cell)) {
		dev_err(host->hba->dev, "(%s) Failed to get nvmem cell\n", __func__);
		return;
	}

	data = (u8 *)nvmem_cell_read(nvmem_cell, &len);
	if (IS_ERR(data)) {
		dev_err(host->hba->dev, "(%s) Failed to read from nvmem\n", __func__);
		goto cell_put;
	}

	/*
	 * data equal to zero shows that ufs 2.x card is connected while
	 * non-zero value shows that ufs 3.x card is connected. Below are
	 * the default values
	 * sdam Value = 0 : UFS 2.x, phy_submode = 0.
	 * sdam Value = 1 : UFS 3.x, phy_submode = 1.
	 *
	 * But also bit value to identify ufs device is not consistent
	 * across the targets it could be bit[0] = 0/1 for UFS2.x/3x
	 * and vice versa. If the bit[x] value is not same as default
	 * value used in driver and if its reverted then use flag
	 * qcom,ufs-dev-revert to identify ufs device.
	 * Then revert values to get as below
	 * data = 0 : UFS 2.x
	 * data = 1 : UFS 3.x
	 */
	if (of_property_read_bool(np, "qcom,ufs-dev-revert"))
		host->host_pwr_cap.phy_submode = !(*data);
	else
		host->host_pwr_cap.phy_submode = *data;

	if (host->host_pwr_cap.phy_submode) {
		dev_info(host->hba->dev, "(%s) UFS device is 3.x, phy_submode = %d\n",
				__func__, host->host_pwr_cap.phy_submode);

		if (of_property_read_bool(np, "limit-rate-ufs3")) {
			host->host_pwr_cap.hs_rate = PA_HS_MODE_A;
			dev_dbg(host->hba->dev, "UFS 3.x device Mode is set to RATE A\n");
		}
	}

	else
		dev_info(host->hba->dev, "(%s) UFS device is 2.x, phy_submode = %d\n",
				__func__, host->host_pwr_cap.phy_submode);

	kfree(data);

cell_put:
	nvmem_cell_put(nvmem_cell);
}

/*
 * ufs_qcom_get_device_id - get the device manufacturer id from xbl
 */
static void ufs_qcom_get_device_id(struct ufs_qcom_host *host)
{
	u32 reg;

	/*
	 * The bootloader passes the on board ufs device's manufacturer id
	 * information to the HLOS using the UFS host controller register's
	 * UFS_MEM_DEBUG_SPARE_CFG Bit[8:23].
	 */
	if (host->hw_ver.major > 0x6) {
		reg = ufshcd_readl(host->hba, REG_UFS_DEBUG_SPARE_CFG);
		host->device_id = FIELD_GET(GENMASK(23, 8), reg);
	}
}

/**
 * ufs_qcom_init - bind phy with controller
 * @hba: host controller instance
 *
 * Binds PHY with controller and powers up PHY enabling clocks
 * and regulators.
 *
 * Return: -EPROBE_DEFER if binding fails, returns negative error
 * on phy power up failure and returns zero on success.
 */
static int ufs_qcom_init(struct ufs_hba *hba)
{
	int err;
	struct device *dev = hba->dev;
	struct ufs_qcom_host *host;
	struct ufs_qcom_thermal *ut;
	struct ufs_clk_info *clki;

	host = devm_kzalloc(dev, sizeof(*host), GFP_KERNEL);
	if (!host)
		return -ENOMEM;

	/* Make a two way bind between the qcom host and the hba */
	host->hba = hba;
	ufshcd_set_variant(hba, host);

	/*
	 * Save the content of the UFS_MEM_DEBUG_SPARE_CFG register.
	 * The boot loader passes the UFS device information and HS-LSS
	 * configuration to the hlos in this register. Save and restore
	 * in case the host controller is reset later.
	 */
	host->debug_spare_cfg_copy = ufshcd_readl(hba, REG_UFS_DEBUG_SPARE_CFG);

	ut = &host->uqt;
#if defined(CONFIG_UFS_DBG)
	host->dbg_en = true;
#endif

	ufs_qcom_enable_crash_on_err(hba);

	/* Setup the optional reset control of HCI */
	host->core_reset = devm_reset_control_get_optional(hba->dev, "rst");
	if (IS_ERR(host->core_reset)) {
		err = dev_err_probe(dev, PTR_ERR(host->core_reset),
				    "Failed to get reset control\n");
		goto out_variant_clear;
	}

	/* Fire up the reset controller. Failure here is non-fatal. */
	host->rcdev.of_node = dev->of_node;
	host->rcdev.ops = &ufs_qcom_reset_ops;
	host->rcdev.owner = dev->driver->owner;
	host->rcdev.nr_resets = 1;
	err = devm_reset_controller_register(dev, &host->rcdev);
	if (err)
		dev_warn(dev, "Failed to register reset controller\n");

	if (!has_acpi_companion(dev)) {
		host->generic_phy = devm_phy_get(dev, "ufsphy");
		if (IS_ERR(host->generic_phy)) {
			err = dev_err_probe(dev, PTR_ERR(host->generic_phy), "Failed to get PHY\n");
			goto out_variant_clear;
		}
	}

	err = ufs_qcom_icc_init(host);
	if (err)
		goto out_variant_clear;

	host->device_reset = devm_gpiod_get_optional(dev, "reset",
						     GPIOD_OUT_HIGH);
	if (IS_ERR(host->device_reset)) {
		err = dev_err_probe(dev, PTR_ERR(host->device_reset),
				    "Failed to acquire device reset gpio\n");
		goto out_variant_clear;
	}

	ufs_qcom_get_controller_revision(hba, &host->hw_ver.major,
		&host->hw_ver.minor, &host->hw_ver.step);

	host->dev_ref_clk_ctrl_mmio = hba->mmio_base + REG_UFS_CFG1;
	host->dev_ref_clk_en_mask = BIT(26);

	/* Register vdd_hba vreg callback */

	if (hba->vreg_info.vdd_hba) {
		host->vdd_hba_reg_nb.notifier_call = ufs_qcom_vdd_hba_reg_notifier;
		devm_regulator_register_notifier(hba->vreg_info.vdd_hba->reg,
					 &host->vdd_hba_reg_nb);
	}

	/* update phy revision information before calling phy_init() */

	ufs_qcom_phy_save_controller_version(host->generic_phy,
		host->hw_ver.major, host->hw_ver.minor, host->hw_ver.step);

	err = ufs_qcom_parse_reg_info(host, "qcom,vddp-ref-clk",
				      &host->vddp_ref_clk);

	err = phy_init(host->generic_phy);
	if (err) {
		dev_err(hba->dev, "%s: phy init failed, err %d\n",
				__func__, err);
		goto out_variant_clear;
	}
	mutex_init(&host->phy_mutex);

	if (host->vddp_ref_clk) {
		err = ufs_qcom_enable_vreg(dev, host->vddp_ref_clk);
		if (err) {
			dev_err(dev, "%s: failed enabling ref clk supply: %d\n",
				__func__, err);
			goto out_phy_exit;
		}
	}

	err = ufs_qcom_parse_reg_info(host, "qcom,vccq-parent",
				      &host->vccq_parent);
	if (host->vccq_parent) {
		err = ufs_qcom_enable_vreg(dev, host->vccq_parent);
		if (err) {
			dev_err(dev, "%s: failed enable vccq-parent err=%d\n",
				__func__, err);
			goto out_disable_vddp;
		}
	}

	list_for_each_entry(clki, &hba->clk_list_head, list) {
		if (!strcmp(clki->name, "core_clk_unipro")) {
			clki->keep_link_active = true;
			host->core_unipro_clki = clki;
		} else if (!strcmp(clki->name, "ref_clk"))
			host->ref_clki = clki;
	}

	err = ufs_qcom_init_lane_clks(host);
	if (err)
		goto out_disable_vccq_parent;

	if (ufs_qcom_is_genpd_supported(hba)) {
		hba->host->rpm_autosuspend_delay = UFS_QCOM_AUTO_SUSPEND_DELAY;
		hba->rpm_lvl = 1;
	}

	ufs_qcom_get_device_id(host);
	ufs_qcom_parse_pm_levels(hba);
	ufs_qcom_parse_limits(host);
	ufs_qcom_parse_g4_workaround_flag(host);
	ufs_qcom_parse_lpm(host);
	if (host->disable_lpm)
		pm_runtime_forbid(host->hba->dev);

	ufs_qcom_parse_wb(host);
	ufs_qcom_parse_pbl_rst_workaround_flag(host);
	ufs_qcom_parse_max_cpus(host);
	ufs_qcom_parse_storage_boost_flag(host);
	ufs_qcom_parse_broken_ahit_workaround_flag(host);
	ufs_qcom_parse_ber_monitor(host);
	ufs_qcom_parse_static_txeq_settings(host);
	ufs_qcom_set_caps(hba);
	ufs_qcom_advertise_quirks(hba);

	err = ufs_qcom_shared_ice_init(hba);
	if (err)
		dev_err(hba->dev, "Shared ICE Init failed, ret=%d\n", err);

	err = ufs_qcom_ice_init(host);
	if (err)
		goto out_variant_clear;

	/*
	 * Instantiate crypto capabilities for wrapped keys.
	 * It is controlled by CONFIG_SCSI_UFS_CRYPTO_QTI.
	 * If this is not defined, this API would return zero and
	 * non-wrapped crypto capabilities will be instantiated.
	 */
	ufshcd_qti_hba_init_crypto_capabilities(hba);

	/* enable the device ref clock for HS mode*/
	if (ufshcd_is_hs_mode(&hba->pwr_info))
		ufs_qcom_dev_ref_clk_ctrl(host, true);

	ufs_qcom_get_default_testbus_cfg(host);
	err = ufs_qcom_testbus_config(host);
	if (err)
		/* Failure is non-fatal */
		dev_warn(dev, "%s: failed to configure the testbus %d\n",
				__func__, err);

	ufs_qcom_init_sysfs(hba);
	ufs_qcom_init_bus_vote_sysfs(host);

	ut->tcd = devm_thermal_of_cooling_device_register(dev,
							  dev->of_node,
							  "ufs",
							  dev,
							  &ufs_thermal_ops);
	if (IS_ERR(ut->tcd))
		dev_warn(dev, "Thermal mitigation registration failed.\n");
	else
		host->uqt.curr_state = UFS_QCOM_LVL_NO_THERM;

	ufs_qcom_save_host_ptr(hba);

	ufs_qcom_populate_cluster_info(hba);
	ufs_qcom_qos_init(hba);
	ufs_qcom_parse_irq_affinity(hba);
	ufs_qcom_ber_mon_init(hba);
	ufs_qcom_storage_boost_param_init(hba);
	host->ufs_ipc_log_ctx = ipc_log_context_create(UFS_QCOM_MAX_LOG_SZ,
							"ufs-qcom", 0);
	if (!host->ufs_ipc_log_ctx)
		dev_warn(dev, "IPC Log init - failed\n");

	/* register minidump */
	if (msm_minidump_enabled()) {
		ufs_qcom_register_minidump((uintptr_t)host,
					sizeof(struct ufs_qcom_host), "UFS_QHOST", 0);
		ufs_qcom_register_minidump((uintptr_t)hba,
					sizeof(struct ufs_hba), "UFS_HBA", 0);
		ufs_qcom_register_minidump((uintptr_t)hba->host,
					sizeof(struct Scsi_Host), "UFS_SHOST", 0);

		/* Register Panic handler to dump more information in case of kernel panic */
		host->ufs_qcom_panic_nb.notifier_call = ufs_qcom_panic_handler;
		host->ufs_qcom_panic_nb.priority = INT_MAX - 1;
		err = atomic_notifier_chain_register(&panic_notifier_list,
				&host->ufs_qcom_panic_nb);
		if (err)
			dev_err(host->hba->dev, "Fail to register UFS panic notifier\n");
	}

	return 0;

out_disable_vccq_parent:
	if (host->vccq_parent)
		ufs_qcom_disable_vreg(dev, host->vccq_parent);
out_disable_vddp:
	if (host->vddp_ref_clk)
		ufs_qcom_disable_vreg(dev, host->vddp_ref_clk);
out_phy_exit:
	phy_exit(host->generic_phy);
out_variant_clear:
	ufshcd_set_variant(hba, NULL);

	return err;
}

static void ufs_qcom_exit(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	ufs_qcom_disable_lane_clks(host);
	ufs_qcom_phy_power_off(hba);
	phy_exit(host->generic_phy);
}

static int __ufs_qcom_core_clk_ctrl(struct ufs_hba *hba, u32 clk_1us_cycles,
				    u32 clk_40ns_cycles)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int err;
	u32 core_clk_ctrl_reg, clk_cycles;
	u32 mask = DME_VS_CORE_CLK_CTRL_MAX_CORE_CLK_1US_CYCLES_MASK;
	u32 offset = 0;

	/* Bits mask and offset changed on UFS host controller V4.0.0 onwards */
	if (host->hw_ver.major >= 4) {
		mask = DME_VS_CORE_CLK_CTRL_MAX_CORE_CLK_1US_CYCLES_MASK_V4;
		offset = DME_VS_CORE_CLK_CTRL_MAX_CORE_CLK_1US_CYCLES_OFFSET_V4;
	}

	if (clk_1us_cycles > mask)
		return -EINVAL;

	err = ufshcd_dme_get(hba,
			     UIC_ARG_MIB(DME_VS_CORE_CLK_CTRL),
			     &core_clk_ctrl_reg);
	if (err)
		return err;

	core_clk_ctrl_reg &= ~(mask << offset);
	core_clk_ctrl_reg |= clk_1us_cycles << offset;

	err = ufshcd_dme_set(hba,
			     UIC_ARG_MIB(DME_VS_CORE_CLK_CTRL),
			     core_clk_ctrl_reg);

	/* UFS host controller V4.0.0 onwards needs to program
	 * PA_VS_CORE_CLK_40NS_CYCLES attribute per programmed frequency of
	 * unipro core clk of UFS host controller.
	 */
	if (!err && (host->hw_ver.major >= 4)) {
		if (clk_40ns_cycles > PA_VS_CORE_CLK_40NS_CYCLES_MASK)
			return -EINVAL;

		err = ufshcd_dme_get(hba,
				     UIC_ARG_MIB(PA_VS_CORE_CLK_40NS_CYCLES),
				     &clk_cycles);
		if (err)
			return err;

		clk_cycles &= ~PA_VS_CORE_CLK_40NS_CYCLES_MASK;
		clk_cycles |= clk_40ns_cycles;

		err = ufshcd_dme_set(hba,
				     UIC_ARG_MIB(PA_VS_CORE_CLK_40NS_CYCLES),
				     clk_cycles);
	}

	return err;
}

static int ufs_qcom_core_clk_ctrl(struct ufs_hba *hba, bool is_scale_up, unsigned long freq)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 clk_1us_cycles, clk_40ns_cycles;
	struct list_head *head = &hba->clk_list_head;
	struct ufs_clk_info *clki;
	unsigned long clk_freq = 0;
	int ret = 0;

	if (hba->use_pm_opp) {
		clk_freq = ufs_qcom_opp_freq_to_clk_freq(hba, freq, "core_clk_unipro");
		if (clk_freq)
			goto set_core_clk_ctrl;
	}

	list_for_each_entry(clki, head, list) {
		if (!IS_ERR_OR_NULL(clki->clk) &&
		    !strcmp(clki->name, "core_clk_unipro")) {
			if (!clki->max_freq) {
				clk_freq = 150000000;
				break;
			}

			if (is_scale_up)
				clk_freq = clki->max_freq;
			else
				clk_freq = clk_get_rate(clki->clk);
			break;
		}
	}

set_core_clk_ctrl:
	switch (clk_freq) {
	case 403000000:
		if (host->hw_ver.major >= 0x7)
			clk_40ns_cycles = 17;
		else
			clk_40ns_cycles = 16;
		break;
	case 300000000:
		clk_40ns_cycles = 12;
		break;
	case 201500000:
		clk_40ns_cycles = 8;
		break;
	case 150000000:
		clk_40ns_cycles = 6;
		break;
	case 100000000:
		clk_40ns_cycles = 4;
		break;
	case 75000000:
		clk_40ns_cycles = 3;
		break;
	case 37500000:
		clk_40ns_cycles = 2;
		break;
	default:
		ret = -EINVAL;
		break;
	}

	if (ret) {
		dev_err(hba->dev, "freq %lu to clk_freq %lu entry missing\n", freq, clk_freq);
		dump_stack();
		return ret;
	}

	clk_1us_cycles = freq_ceil(clk_freq, (1000 * 1000));
	ret = __ufs_qcom_core_clk_ctrl(hba, clk_1us_cycles, clk_40ns_cycles);
	if (ret)
		dev_err(hba->dev, "failed to set core clk ctrl for clk freq %lu, err %d\n",
			clk_freq, ret);

	return ret;
}

static int ufs_qcom_clk_scale_up_pre_change(struct ufs_hba *hba, unsigned long freq)
{
	int err;

	err = ufs_qcom_cfg_timers(hba, true);
	if (err) {
		dev_err(hba->dev, "%s ufs cfg timer failed\n", __func__);
		return err;
	}

	return ufs_qcom_core_clk_ctrl(hba, true, freq);
}

static int ufs_qcom_clk_scale_up_post_change(struct ufs_hba *hba)
{
	unsigned long flags;

	spin_lock_irqsave(hba->host->host_lock, flags);
	hba->clk_gating.delay_ms = UFS_QCOM_CLK_GATING_DELAY_MS_PERF;
	spin_unlock_irqrestore(hba->host->host_lock, flags);
	return 0;
}

static int ufs_qcom_clk_scale_down_pre_change(struct ufs_hba *hba)
{
	return 0;
}

static int ufs_qcom_clk_scale_down_post_change(struct ufs_hba *hba, unsigned long freq)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr *attr = &host->dev_req_params;
	unsigned long flags;

	spin_lock_irqsave(hba->host->host_lock, flags);
	hba->clk_gating.delay_ms = UFS_QCOM_CLK_GATING_DELAY_MS_PWR_SAVE;
	spin_unlock_irqrestore(hba->host->host_lock, flags);

	if (attr)
		ufs_qcom_cfg_timers(hba, false);

	return ufs_qcom_core_clk_ctrl(hba, false, freq);
}

static int ufs_qcom_clk_scale_notify(struct ufs_hba *hba, bool scale_up,
				     unsigned long target_freq,
				     enum ufs_notify_change_status status)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr *dev_req_params = &host->dev_req_params;
	int err;

	/* check the host controller state before sending hibern8 cmd */
	if (!ufshcd_is_hba_active(hba))
		return 0;

	if (status == PRE_CHANGE) {
		ufs_qcom_wait_for_cq_hp_update(hba);
		err = ufshcd_uic_hibern8_enter(hba);
		if (err)
			return err;
		if (scale_up) {
			err = ufs_qcom_clk_scale_up_pre_change(hba, target_freq);
		} else {
			err = ufs_qcom_clk_scale_down_pre_change(hba);
			cancel_dwork_unvote_cpufreq(hba);
		}

		if (err)
			ufshcd_uic_hibern8_exit(hba);
	} else {
		if (scale_up) {
			err = ufs_qcom_clk_scale_up_post_change(hba);
			ufs_qcom_queue_fwork(host, host->boost_monitor_timer);
		} else {
			err = ufs_qcom_clk_scale_down_post_change(hba, target_freq);
		}


		if (err || !dev_req_params) {
			ufshcd_uic_hibern8_exit(hba);
			goto out;
		}

		ufs_qcom_cfg_timers(hba, false);
		ufs_qcom_icc_update_bw(host);
		ufshcd_uic_hibern8_exit(hba);
	}

	if (!err)
		atomic_set(&host->scale_up, scale_up);
out:
	if (scale_up)
		ufs_qcom_log_str(host, "^,%d,%d\n", status, err);
	else
		ufs_qcom_log_str(host, "v,%d,%d\n", status, err);

	if (host->dbg_en)
		trace_ufs_qcom_clk_scale_notify(dev_name(hba->dev), status, scale_up, err);

	return err;
}

/*
 * ufs_qcom_ber_mon_init - init BER monition history mode name and register domain list.
 */
static void ufs_qcom_ber_mon_init(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int m = UFS_QCOM_BER_MODE_G1_G4;

	INIT_LIST_HEAD(&host->regs_list_head);

	for (m = UFS_QCOM_BER_MODE_G1_G4; m < UFS_QCOM_BER_MODE_MAX; m++) {
		switch (m) {
		case UFS_QCOM_BER_MODE_G1_G4:
			host->ber_hist[m].name = "gear1-4";
			break;
		case UFS_QCOM_BER_MODE_G5:
			host->ber_hist[m].name = "gear5";
			break;
		case UFS_QCOM_BER_MODE_G6:
			host->ber_hist[m].name = "gear6";
			break;
		default:
			break;
		}
	}
}

static void ufs_qcom_print_ber_hist(struct ufs_qcom_host *host)
{
	struct ufs_qcom_ber_hist *h;
	int m = UFS_QCOM_BER_MODE_G1_G4;
	int i;

	for (m = UFS_QCOM_BER_MODE_G1_G4; m < UFS_QCOM_BER_MODE_MAX; m++) {
		h = &host->ber_hist[m];
		for (i = 0; i < UFS_QCOM_EVT_LEN; i++) {
			int p = (i + h->pos) % UFS_QCOM_EVT_LEN;

			if (h->tstamp[p] == 0)
				continue;
			dev_err(host->hba->dev, "pa_err_%d=0x%x, err_code=0x%x, gear=%d, time=%lld us\n",
						p, h->uec_pa[p], h->err_code[p], h->gear[p],
						ktime_to_us(h->tstamp[p]));
		}
		dev_err(host->hba->dev, "total %u PA error on %s mode\n", h->cnt, h->name);
	}
}

static bool ufs_qcom_cal_ber(struct ufs_qcom_host *host, struct ufs_qcom_ber_hist *h)
{
	int idx_start, idx_end, i;
	s64 total_run_time = 0;
	s64 total_full_time = 0;
	u32 gear = h->gear[(h->pos + UFS_QCOM_EVT_LEN - 1) % UFS_QCOM_EVT_LEN];

	if (!override_ber_threshold)
		ber_threshold = ber_table[gear].ber_threshold;

	if (!override_ber_duration)
		ber_mon_dur_ms = UFS_QCOM_BER_DUR_DEF_MS;

	dev_dbg(host->hba->dev, "ber=%d, dur_ms=%d, h->cnt=%d, pos=%d\n",
					ber_threshold, ber_mon_dur_ms, h->cnt, h->pos);

	/* return from here if total error count is not more than BER threshold */
	if (h->cnt <= ber_threshold)
		return false;

	/*
	 * BER threshold allows num (ber_threshold) of errors, and we have h->cnt errors,
	 * go find the error event slot which records the #(h->cnt - ber_threshold) error.
	 */
	idx_end = (h->cnt - 1) % UFS_QCOM_EVT_LEN;
	idx_start = ((h->cnt - 1) - ber_threshold) % UFS_QCOM_EVT_LEN;

	/*
	 * Calculate the total valid running time
	 * plus one here due to the first step in
	 * following while loop is i--.
	 */
	i = idx_end + 1;
	do {
		i--;
		if (i < 0)
			i += UFS_QCOM_EVT_LEN;
		total_run_time += h->run_time[i];
		total_full_time += h->full_time[i];
	} while (i != idx_start);

	dev_dbg(host->hba->dev, "idx_start=%d, idx_end=%d, total_time=%lld ms, total_run_time=%lld ms\n",
					idx_start, idx_end, total_full_time, total_run_time);

	if (total_run_time < ber_mon_dur_ms)
		return true;

	return false;
}

static bool ufs_qcom_update_ber_event(struct ufs_qcom_host *host,
				      u32 data, enum ufs_hs_gear_tag gear)
{
	struct ufs_qcom_ber_hist *h;
	ktime_t t_prv;
	u32 mode = ber_table[gear].mode;
	bool rc = false;

	if (host->disable_ber_mon)
		return false;

	/* Check if the gear mode is valid */
	if (mode >= UFS_QCOM_BER_MODE_MAX) {
		dev_err(host->hba->dev, "%s: Invalid gear mode: %d\n", __func__, mode);
		return false;
	}

	h = &host->ber_hist[mode];
	h->uec_pa[h->pos] = data;

	/* For PHY errors, record PA error code */
	if ((data & 0xFF) & ~UIC_PHY_ADAPTER_LAYER_GENERIC_ERROR)
		h->err_code[h->pos] = ufshcd_readl(host->hba, UFS_MEM_REG_PA_ERR_CODE);

	h->gear[h->pos] = gear;
	h->tstamp[h->pos] = ktime_get();

	if (h->pos != 0)
		t_prv = h->tstamp[h->pos - 1];
	else if (h->cnt == 0)
		t_prv = ms_to_ktime(0);
	else
		t_prv = h->tstamp[UFS_QCOM_EVT_LEN - 1];

	/* Calcuate the valid running time since last PA error event */
	h->full_time[h->pos] = ktime_to_ms(ktime_sub(h->tstamp[h->pos], t_prv));
	h->run_time[h->pos] = h->full_time[h->pos] - idle_time[mode];

	/* reset idle time for next error event. */
	idle_time[mode] = 0;

	h->cnt++;
	h->pos = (h->pos + 1) % UFS_QCOM_EVT_LEN;

	/* don't need to calculate again if BER has already exceeded threshold */
	if (!host->ber_th_exceeded)
		rc = ufs_qcom_cal_ber(host, h);

	return rc;
}

static void ufs_qcom_save_all_regs(struct ufs_qcom_host *host)
{
	struct phy *phy = host->generic_phy;

	ufs_qcom_save_regs(host, 0, UFSHCI_REG_SPACE_SIZE,
							"host_regs ");
	ufs_qcom_save_regs(host, REG_UFS_SYS1CLK_1US, 16 * 4,
							"HCI Vendor Specific Registers ");
	ufs_qcom_save_regs(host, UFS_MEM_ICE, 29 * 4,
							"HCI Shared ICE Registers ");
	ufs_qcom_save_regs(host, UFS_TEST_BUS, 4,
							"UFS_TEST_BUS ");
	ufs_qcom_save_testbus(host);
	ufs_qcom_phy_dbg_register_save(phy);
}

static void ufs_qcom_event_notify(struct ufs_hba *hba, enum ufs_event_type evt, void *data)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	bool ber_th_exceeded;

	switch (evt) {
	case UFS_EVT_PA_ERR:
		ber_th_exceeded = ufs_qcom_update_ber_event(host, *(u32 *)data,
							    hba->pwr_info.gear_rx);
		if (ber_th_exceeded) {
			host->ber_th_exceeded = true;
			ufs_qcom_save_all_regs(host);
			ufs_qcom_print_ber_hist(host);

			if (crash_on_ber) {
				ufs_qcom_phy_dbg_register_dump(phy);
				BUG_ON(1);
			}
		}

		if (host->ber_th_exceeded)
			dev_warn_ratelimited(hba->dev, "Warning: UFS BER exceeds threshold !!!\n");

		break;
	default:
		break;
	}
}

void ufs_qcom_print_hw_debug_reg_all(struct ufs_hba *hba,
		void *priv, void (*print_fn)(struct ufs_hba *hba,
		int offset, int num_regs, const char *str, void *priv))
{
	u32 reg;
	struct ufs_qcom_host *host;

	if (unlikely(!hba)) {
		pr_err("%s: hba is NULL\n", __func__);
		return;
	}
	if (unlikely(!print_fn)) {
		dev_err(hba->dev, "%s: print_fn is NULL\n", __func__);
		return;
	}

	host = ufshcd_get_variant(hba);
	if (!(host->dbg_print_en & UFS_QCOM_DBG_PRINT_REGS_EN))
		return;

	reg = ufshcd_readl(hba, REG_UFS_CFG1);
	reg |= UTP_DBG_RAMS_EN;
	ufshcd_writel(hba, reg, REG_UFS_CFG1);

	if (host->hw_ver.major >= 0x6) {
		/* Print Descriptor RAM, PRDT RAM, Response RAM and EDTL RAM */
		u32 dbg_ram_ctl = 0;

		/* Read Descriptor RAM, range 0-127 */
		int i = 0;

		while (i < 128) {
			dbg_ram_ctl = FIELD_PREP(GENMASK(7, 0), 3) |
					FIELD_PREP(GENMASK(23, 8), i++) |
					FIELD_PREP(GENMASK(24, 24), 0);
			ufshcd_writel(hba, dbg_ram_ctl, UFS_UFS_DBG_RAM_CTL);
			print_fn(hba, UFS_UFS_DBG_RAM_RD_FATA_DWn, 8, "UFS_UFS_DBG_RD_DESC_RAM ",
				 priv);
		}

		/* Read PRDT RAM, range 0-63 */
		dbg_ram_ctl = 0;
		i = 0;
		while (i < 64) {
			dbg_ram_ctl = FIELD_PREP(GENMASK(7, 0), 4) |
					FIELD_PREP(GENMASK(23, 8), i++) |
					FIELD_PREP(GENMASK(24, 24), 0);
			ufshcd_writel(hba, dbg_ram_ctl, UFS_UFS_DBG_RAM_CTL);
			print_fn(hba, UFS_UFS_DBG_RAM_RD_FATA_DWn, 8, "UFS_UFS_DBG_RD_PRDT_RAM ",
				 priv);
		}

		/* Read Response RAM, 0-63 */
		dbg_ram_ctl = 0;
		i = 0;
		while (i < 64) {
			dbg_ram_ctl = FIELD_PREP(GENMASK(7, 0), 5) |
					FIELD_PREP(GENMASK(23, 8), i++) |
					FIELD_PREP(GENMASK(24, 24), 0);
			ufshcd_writel(hba, dbg_ram_ctl, UFS_UFS_DBG_RAM_CTL);
			print_fn(hba, UFS_UFS_DBG_RAM_RD_FATA_DWn, 8, " UFS_UFS_DBG_RD_RESP_RAM ",
				 priv);
		}

		/*  Read EDTL RAM, range 0-63 */
		dbg_ram_ctl = 0;
		i = 0;
		while (i < 64) {
			dbg_ram_ctl = FIELD_PREP(GENMASK(7, 0), 6) |
					FIELD_PREP(GENMASK(23, 8), i++) |
					FIELD_PREP(GENMASK(24, 24), 0);
			ufshcd_writel(hba, dbg_ram_ctl, UFS_UFS_DBG_RAM_CTL);
			print_fn(hba, UFS_UFS_DBG_RAM_RD_FATA_DWn, 8, "UFS_UFS_DBG_RD_EDTL_RAM ",
				 priv);
		}

		/* clear bit 17 - UTP_DBG_RAMS_EN */
		ufshcd_rmwl(hba, UTP_DBG_RAMS_EN, 0, REG_UFS_CFG1);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_UFS_DBG_RD_REG_OCSC);
		print_fn(hba, reg, 64, "UFS_UFS_DBG_RD_REG_OCSC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_UAWM);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_UAWM ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_UARM);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_UARM ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_TXUC);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_TXUC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_RXUC);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_RXUC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_DFC);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_DFC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_TRLUT);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_TRLUT ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_TMRLUT);
		print_fn(hba, reg, 64, "UFS_DBG_RD_REG_TMRLUT ", priv);

	} else {
		reg = ufs_qcom_get_debug_reg_offset(host, UFS_UFS_DBG_RD_EDTL_RAM);
		print_fn(hba, reg, 32, "UFS_UFS_DBG_RD_EDTL_RAM ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_UFS_DBG_RD_DESC_RAM);
		print_fn(hba, reg, 128, "UFS_UFS_DBG_RD_DESC_RAM ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_UFS_DBG_RD_PRDT_RAM);
		print_fn(hba, reg, 64, "UFS_UFS_DBG_RD_PRDT_RAM ", priv);

		/* clear bit 17 - UTP_DBG_RAMS_EN */
		ufshcd_rmwl(hba, UTP_DBG_RAMS_EN, 0, REG_UFS_CFG1);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_UFS_DBG_RD_REG_OCSC);
		print_fn(hba, reg, 44, "UFS_UFS_DBG_RD_REG_OCSC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_UAWM);
		print_fn(hba, reg, 4, "UFS_DBG_RD_REG_UAWM ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_UARM);
		print_fn(hba, reg, 4, "UFS_DBG_RD_REG_UARM ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_TXUC);
		print_fn(hba, reg, 48, "UFS_DBG_RD_REG_TXUC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_RXUC);
		print_fn(hba, reg, 27, "UFS_DBG_RD_REG_RXUC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_DFC);
		print_fn(hba, reg, 19, "UFS_DBG_RD_REG_DFC ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_TRLUT);
		print_fn(hba, reg, 34, "UFS_DBG_RD_REG_TRLUT ", priv);

		reg = ufs_qcom_get_debug_reg_offset(host, UFS_DBG_RD_REG_TMRLUT);
		print_fn(hba, reg, 9, "UFS_DBG_RD_REG_TMRLUT ", priv);
	}
}

static void ufs_qcom_enable_test_bus(struct ufs_qcom_host *host)
{
	ufshcd_rmwl(host->hba, UFS_REG_TEST_BUS_EN,
			UFS_REG_TEST_BUS_EN, REG_UFS_CFG1);
	ufshcd_rmwl(host->hba, TEST_BUS_EN, TEST_BUS_EN, REG_UFS_CFG1);
}

static void ufs_qcom_get_default_testbus_cfg(struct ufs_qcom_host *host)
{
	/* provide a legal default configuration */
	host->testbus.select_major = TSTBUS_UNIPRO;
	host->testbus.select_minor = 37;
}

static bool ufs_qcom_testbus_cfg_is_ok(struct ufs_qcom_host *host)
{
	if (host->testbus.select_major >= TSTBUS_MAX) {
		dev_err(host->hba->dev,
			"%s: UFS_CFG1[TEST_BUS_SEL} may not equal 0x%05X\n",
			__func__, host->testbus.select_major);
		return false;
	}

	return true;
}

/*
 * The caller of this function must make sure that the controller
 * is out of runtime suspend and appropriate clocks are enabled
 * before accessing.
 */
int ufs_qcom_testbus_config(struct ufs_qcom_host *host)
{
	int reg;
	int offset;
	u32 mask = TEST_BUS_SUB_SEL_MASK;
	unsigned long flags = 0;
	struct ufs_hba *hba;

	if (!host)
		return -EINVAL;
	hba = host->hba;
	if (in_task())
		spin_lock_irqsave(hba->host->host_lock, flags);

	if (!ufs_qcom_testbus_cfg_is_ok(host))
		return -EPERM;

	switch (host->testbus.select_major) {
	case TSTBUS_UAWM:
		reg = UFS_TEST_BUS_CTRL_0;
		offset = 24;
		break;
	case TSTBUS_UARM:
		reg = UFS_TEST_BUS_CTRL_0;
		offset = 16;
		break;
	case TSTBUS_TXUC:
		reg = UFS_TEST_BUS_CTRL_0;
		offset = 8;
		break;
	case TSTBUS_RXUC:
		reg = UFS_TEST_BUS_CTRL_0;
		offset = 0;
		break;
	case TSTBUS_DFC:
		reg = UFS_TEST_BUS_CTRL_1;
		offset = 24;
		break;
	case TSTBUS_TRLUT:
		reg = UFS_TEST_BUS_CTRL_1;
		offset = 16;
		break;
	case TSTBUS_TMRLUT:
		reg = UFS_TEST_BUS_CTRL_1;
		offset = 8;
		break;
	case TSTBUS_OCSC:
		reg = UFS_TEST_BUS_CTRL_1;
		offset = 0;
		break;
	case TSTBUS_WRAPPER:
		reg = UFS_TEST_BUS_CTRL_2;
		offset = 16;
		break;
	case TSTBUS_COMBINED:
		reg = UFS_TEST_BUS_CTRL_2;
		offset = 8;
		break;
	case TSTBUS_UTP_HCI:
		reg = UFS_TEST_BUS_CTRL_2;
		offset = 0;
		break;
	case TSTBUS_UNIPRO:
		reg = UFS_UNIPRO_CFG;
		offset = 20;
		mask = 0xFFF;
		break;
	/*
	 * No need for a default case, since
	 * ufs_qcom_testbus_cfg_is_ok() checks that the configuration
	 * is legal
	 */
	}
	mask <<= offset;

	if (in_task())
		spin_unlock_irqrestore(hba->host->host_lock, flags);

	ufshcd_rmwl(host->hba, TEST_BUS_SEL,
		    (u32)host->testbus.select_major << 19,
		    REG_UFS_CFG1);
	ufshcd_rmwl(host->hba, mask,
		    (u32)host->testbus.select_minor << offset,
		    reg);
	ufs_qcom_enable_test_bus(host);

	return 0;
}

static void ufs_qcom_testbus_read(struct ufs_hba *hba)
{
	ufshcd_dump_regs(hba, UFS_TEST_BUS, 4, "UFS_TEST_BUS ");
}

static void ufs_qcom_print_all_testbus(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 *testbus = NULL;
	int i, j, nminor = 0, testbus_len = 0;
	char *prefix;

	testbus = kmalloc(256 * sizeof(u32), GFP_KERNEL);
	if (!testbus)
		return;

	for (j = 0; j < TSTBUS_MAX; j++) {
		nminor = 32;

		switch (j) {
		case TSTBUS_UAWM:
			prefix = "TSTBUS_UAWM ";
			break;
		case TSTBUS_UARM:
			prefix = "TSTBUS_UARM ";
			break;
		case TSTBUS_TXUC:
			prefix = "TSTBUS_TXUC ";
			break;
		case TSTBUS_RXUC:
			prefix = "TSTBUS_RXUC ";
			break;
		case TSTBUS_DFC:
			prefix = "TSTBUS_DFC ";
			break;
		case TSTBUS_TRLUT:
			prefix = "TSTBUS_TRLUT ";
			break;
		case TSTBUS_TMRLUT:
			prefix = "TSTBUS_TMRLUT ";
			break;
		case TSTBUS_OCSC:
			prefix = "TSTBUS_OCSC ";
			break;
		case TSTBUS_UTP_HCI:
			prefix = "TSTBUS_UTP_HCI ";
			break;
		case TSTBUS_COMBINED:
			prefix = "TSTBUS_COMBINED ";
			break;
		case TSTBUS_WRAPPER:
			prefix = "TSTBUS_WRAPPER ";
			break;
		case TSTBUS_UNIPRO:
			nminor = 256;
			prefix = "TSTBUS_UNIPRO ";
			break;
		default:
			break;
		}

		host->testbus.select_major = j;
		testbus_len = nminor * sizeof(u32);
		for (i = 0; i < nminor; i++) {
			host->testbus.select_minor = i;
			ufs_qcom_testbus_config(host);
			testbus[i] = ufshcd_readl(hba, UFS_TEST_BUS);
		}
		print_hex_dump(KERN_ERR, prefix, DUMP_PREFIX_OFFSET,
			       16, 4, testbus, testbus_len, false);
	}
	kfree(testbus);
}

static void ufs_qcom_dump_mcq_hci_regs(struct ufs_hba *hba)
{
	struct ufshcd_mcq_opr_info_t *opr = &hba->mcq_opr[0];
	void __iomem *mcq_vs_base = hba->mcq_base + UFS_MEM_VS_BASE;

	/* RES_MCQ_1 */
	ufsqcom_dump_regs(hba, 0x0, 256 * 4,
			"MCQ HCI 1da0000-1da03f0 ", hba->mcq_base);
	usleep_range(1000, 1100);
	/* RES_MCQ_2 */
	ufsqcom_dump_regs(hba, 0x400, 256 * 4,
			"MCQ HCI 1da0400-1da07f0 ", hba->mcq_base);
	usleep_range(1000, 1100);

	/*RES_MCQ_VS */
	ufsqcom_dump_regs(hba, 0x0, 5 * 4,
			"MCQ VS 1da4000-1da4010 ", mcq_vs_base);
	usleep_range(1000, 1100);

	/* RES_MCQ_SQD_1 */
	ufsqcom_dump_regs(hba, 0x0, 256 * 4,
			"MCQ SQD 1da5000-1da53f0 ", opr->base);
	usleep_range(1000, 1100);
	/* RES_MCQ_SQD_2 */
	ufsqcom_dump_regs(hba, 0x400, 256 * 4,
			"MCQ SQD 1da5400-1da57f0 ", opr->base);
	usleep_range(1000, 1100);
	/* RES_MCQ_SQD_3 */
	ufsqcom_dump_regs(hba, 0x800, 256 * 4,
			"MCQ SQD 1da5800-1da5bf0 ", opr->base);
	usleep_range(1000, 1100);
	/* RES_MCQ_SQD_4 */
	ufsqcom_dump_regs(hba, 0xc00, 256 * 4,
			"MCQ SQD 1da5c00-1da5ff0 ", opr->base);
	usleep_range(1000, 1100);

	/* RES_MCQ_SQD_5 */
	ufsqcom_dump_regs(hba, 0x1000, 256 * 4,
			"MCQ SQD 1da6000-1da63f0 ", opr->base);
	usleep_range(1000, 1100);
	/* RES_MCQ_SQD_6 */
	ufsqcom_dump_regs(hba, 0x1400, 256 * 4,
			"MCQ SQD 1da6400-1da67f0 ", opr->base);
	usleep_range(1000, 1100);
	/* RES_MCQ_SQD_7 */
	ufsqcom_dump_regs(hba, 0x1800, 256 * 4,
			"MCQ SQD 1da6800-1da6bf0 ", opr->base);
	usleep_range(1000, 1100);
	/* RES_MCQ_SQD_8 */
	ufsqcom_dump_regs(hba, 0x1c00, 256 * 4,
			"MCQ SQD 1da6c00-1da6ff0 ", opr->base);
}

static void ufs_qcom_dump_mcq_dbg_regs(struct ufs_hba *hba)
{
	ufshcd_dump_regs(hba, UFS_RD_REG_MCQ, 64 * 4,
			 "HCI MCQ Debug Registers ");
}

#ifdef CONFIG_DEBUG_FS
static int ufs_qcom_dump_regs_show(struct seq_file *s, void *data)
{
	struct ufs_hba *hba = s->private;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_qcom_regs *regs;
	int err;

	err = pm_runtime_get_sync(hba->dev);
	if (err < 0) {
		pm_runtime_put_noidle(hba->dev);
		return err;
	}
	ufshcd_hold(hba);

	ufs_qcom_save_all_regs(host);

	/* printf HCI and testbus registers */
	list_for_each_entry(regs, &host->regs_list_head, list)
		seq_hex_dump(s, regs->prefix, DUMP_PREFIX_OFFSET,
			     16, 4, regs->ptr, regs->len, false);

	/* print PHY registers */
	ufs_qcom_phy_dbg_register_seq_dump(host->generic_phy, s);

	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return 0;
}

DEFINE_SHOW_ATTRIBUTE(ufs_qcom_dump_regs);
#endif /* CONFIG_DEBUG_FS */

static void ufs_qcom_dump_pa_tfs_error_count(struct ufs_hba *hba)
{
	struct ufs_pa_layer_attr *pwr_info = &hba->max_pwr_info.info;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int i, err;
	u32 val;

	if (host->hw_ver.major < 0x7 || pwr_info->gear_tx <= UFS_HS_G5 ||
	    mutex_is_locked(&hba->uic_cmd_mutex))
		return;

	for (i = 0; i < ARRAY_SIZE(pa_tfs_error_count_attr_id); i++) {
		err = ufshcd_dme_get(hba, UIC_ARG_MIB(pa_tfs_error_count_attr_id[i]), &val);
		if (!err)
			dev_err(hba->dev, "%s: %u\n",
				pa_tfs_error_count_attr_id_to_name(pa_tfs_error_count_attr_id[i]),
				val);
	}
}

static void ufs_qcom_print_pwr_info(struct ufs_hba *hba)
{
	static const char * const names[] = {
		"INVALID MODE",
		"FAST MODE",
		"SLOW_MODE",
		"INVALID MODE",
		"FASTAUTO_MODE",
		"SLOWAUTO_MODE",
		"INVALID MODE",
	};

	dev_err(hba->dev, "%s:[RX, TX]: gear=[%d, %d], lane[%d, %d], pwr[%s, %s], Rate-%c\n",
		 __func__,
		 hba->pwr_info.gear_rx, hba->pwr_info.gear_tx,
		 hba->pwr_info.lane_rx, hba->pwr_info.lane_tx,
		 names[hba->pwr_info.pwr_rx],
		 names[hba->pwr_info.pwr_tx],
		 hba->pwr_info.hs_rate == PA_HS_MODE_B ? 'B' : 'A');
}

static void ufs_qcom_print_clk_freqs(struct ufs_hba *hba)
{
	struct ufs_clk_info *clki;

	list_for_each_entry(clki, &hba->clk_list_head, list) {
		if (!IS_ERR_OR_NULL(clki->clk))
			dev_err(hba->dev, "clk: %s, curr rate: %lu [min: %u, max: %u] HZ\n",
				clki->name, clk_get_rate(clki->clk),
				clki->min_freq, clki->max_freq);
	}
}

static void ufs_qcom_dump_dbg_regs(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;

	host->err_occurred = true;

	ufs_qcom_print_pwr_info(hba);

	/* clk_get_rate() takes clk_prepare_lock (sleeps); skip in atomic context */
	if (in_task())
		ufs_qcom_print_clk_freqs(hba);

	dev_err(hba->dev, "HW_H8_ENTER_CNT=%d\n", ufshcd_readl(hba, REG_UFS_HW_H8_ENTER_CNT));
	dev_err(hba->dev, "HW_H8_EXIT_CNT=%d\n", ufshcd_readl(hba, REG_UFS_HW_H8_EXIT_CNT));

	dev_err(hba->dev, "SW_H8_ENTER_CNT=%d\n", ufshcd_readl(hba, REG_UFS_SW_H8_ENTER_CNT));
	dev_err(hba->dev, "SW_H8_EXIT_CNT=%d\n", ufshcd_readl(hba, REG_UFS_SW_H8_EXIT_CNT));

	dev_err(hba->dev, "SW_AFTER_HW_H8_ENTER_CNT=%d\n",
		ufshcd_readl(hba, REG_UFS_SW_AFTER_HW_H8_ENTER_CNT));

	ufshcd_dump_regs(hba, REG_UFS_SYS1CLK_1US, 16 * 4,
			 "HCI Vendor Specific Registers ");

	ufshcd_dump_regs(hba, UFS_MEM_ICE, 29 * 4,
			 "HCI Shared ICE Registers ");

	if (hba->mcq_enabled)
		ufs_qcom_dump_mcq_dbg_regs(hba);

	/* sleep a bit intermittently as we are dumping too much data */
	ufs_qcom_print_hw_debug_reg_all(hba, NULL, ufs_qcom_dump_regs_wrapper);

	if (in_task()) {
		usleep_range(1000, 1100);

		if (hba->mcq_enabled) {
			ufs_qcom_dump_mcq_hci_regs(hba);
			usleep_range(1000, 1100);
		}
		ufs_qcom_dump_pa_tfs_error_count(hba);
		ufs_qcom_testbus_read(hba);
		usleep_range(1000, 1100);
		ufs_qcom_print_all_testbus(hba);
		usleep_range(1000, 1100);
		ufs_qcom_phy_dbg_register_dump(phy);
	}

	BUG_ON(host->crash_on_err);
}

/*
 * ufs_qcom_parse_limits - read limits from DTS
 */
static void ufs_qcom_parse_limits(struct ufs_qcom_host *host)
{
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	struct device_node *np = host->hba->dev->of_node;
	u32 dev_major = 0, dev_minor = 0;
	u32 val;
	u32 ufs_dev_types = 0;

	ufs_qcom_setup_max_hs_gear(host);

	host_pwr_cap->pwm_tx_gear	= UFS_QCOM_LIMIT_PWMGEAR_TX;
	host_pwr_cap->pwm_rx_gear	= UFS_QCOM_LIMIT_PWMGEAR_RX;
	host_pwr_cap->tx_lanes	= UFS_QCOM_LIMIT_NUM_LANES_TX;
	host_pwr_cap->rx_lanes	= UFS_QCOM_LIMIT_NUM_LANES_RX;

	/* Temporary workaround for 8950 rumi. Support 1 lane in hs-lss mode */
	if (of_property_read_bool(np, "qcom,ufs-is-rumi") &&
		host->hw_ver.major == 0x7) {
		host_pwr_cap->tx_lanes	= 1;
		host_pwr_cap->rx_lanes	= 1;
	}

	host_pwr_cap->rx_pwr_pwm	= UFS_QCOM_LIMIT_RX_PWR_PWM;
	host_pwr_cap->tx_pwr_pwm	= UFS_QCOM_LIMIT_TX_PWR_PWM;
	host_pwr_cap->rx_pwr_hs	= UFS_QCOM_LIMIT_RX_PWR_HS;
	host_pwr_cap->tx_pwr_hs	= UFS_QCOM_LIMIT_TX_PWR_HS;
	host_pwr_cap->hs_rate	= UFS_QCOM_LIMIT_HS_RATE;
	host_pwr_cap->phy_submode	= UFS_QCOM_LIMIT_PHY_SUBMODE;
	host_pwr_cap->desired_working_mode = UFS_QCOM_LIMIT_DESIRED_MODE;

	/*
	 * The bootloader passes the on board device
	 * information to the HLOS using the UFS host controller register's
	 * UFS_MEM_DEBUG_SPARE_CFG Bit[0:3] = device's minor revision
	 * UFS_MEM_DEBUG_SPARE_CFG Bit[4:7] = device's major revision
	 * For example, UFS 3.1 devices would have a 0x31, and UFS 4.0 devices
	 * would have a 0x40 as the content of the mentioned register.
	 * If the bootloader does not support this feature, the default
	 * hardcoded setting would be used. The DT settings can be used to
	 * override any other gear's and Rate's settings.
	 */
	if (host->hw_ver.major >= 0x5) {
		val = ufshcd_readl(host->hba, REG_UFS_DEBUG_SPARE_CFG);
		dev_major = FIELD_GET(GENMASK(7, 4), val);
		dev_minor = FIELD_GET(GENMASK(3, 0), val);
	}

	if (host->hw_ver.major == 0x5 && dev_major >= 0x4 && dev_minor >= 0) {
		host_pwr_cap->hs_rate = PA_HS_MODE_A;
		host_pwr_cap->phy_submode = UFS_QCOM_PHY_SUBMODE_G5;
	} else if (host->hw_ver.major >= 0x6 && dev_major == 0x4 && dev_minor >= 0) {
		host_pwr_cap->hs_rate = PA_HS_MODE_B;
		host_pwr_cap->phy_submode = UFS_QCOM_PHY_SUBMODE_G5;
	} else if (host->hw_ver.major >= 0x7 && dev_major >= 0x5 && dev_minor >= 0) {
		host_pwr_cap->hs_rate = PA_HS_MODE_B;
		host_pwr_cap->phy_submode = UFS_QCOM_PHY_SUBMODE_G6;
	}

	if (!np) {
		dev_info(host->hba->dev, "%s: device_node NULL\n", __func__);
		return;
	}

	/* DT settings will over ride any other settings */
	of_property_read_u32(np, "limit-tx-hs-gear", &host_pwr_cap->hs_tx_gear);
	of_property_read_u32(np, "limit-rx-hs-gear", &host_pwr_cap->hs_rx_gear);
	of_property_read_u32(np, "limit-tx-pwm-gear", &host_pwr_cap->pwm_tx_gear);
	of_property_read_u32(np, "limit-rx-pwm-gear", &host_pwr_cap->pwm_rx_gear);
	of_property_read_u32(np, "limit-rate", &host_pwr_cap->hs_rate);
	of_property_read_u32(np, "limit-phy-submode", &host_pwr_cap->phy_submode);

	/*
	 * ufs-dev-types and ufs_dev nvmem enties are for ufs device
	 * identification using nvmem interface. Use number of
	 * ufs devices supported in SoC for ufs-dev-types, and nvmem
	 * handle added by pmic for sdam register access.
	 *
	 * Default value taken by driver is bit[x] = 1 for UFS 3.x and
	 * bit[x] = 0 for UFS 2.x driver code takes this as default case.
	 */
	of_property_read_u32(np, "ufs-dev-types", &ufs_dev_types);

	if (of_property_read_bool(np, "limit-rate-ufs3") || ufs_dev_types)
		ufs_qcom_read_nvmem_cell(host);
}

/*
 * ufs_qcom_parse_g4_workaround_flag - read bypass-g4-cfgready entry from DT
 */
static void ufs_qcom_parse_g4_workaround_flag(struct ufs_qcom_host *host)
{
	struct device_node *np = host->hba->dev->of_node;
	const char *str  = "bypass-g4-cfgready";

	if (!np)
		return;

	host->bypass_g4_cfgready = of_property_read_bool(np, str);
}

/*
 * ufs_qcom_parse_lpm - read from DTS whether LPM modes should be disabled.
 */
static void ufs_qcom_parse_lpm(struct ufs_qcom_host *host)
{
	struct device_node *node = host->hba->dev->of_node;

	host->disable_lpm = of_property_read_bool(node, "qcom,disable-lpm");
	if (host->disable_lpm)
		dev_info(host->hba->dev, "(%s) All LPM is disabled\n",
			 __func__);
}

/*
 * ufs_qcom_parse_wb - read from DTS whether WB support should be enabled.
 */
static void ufs_qcom_parse_wb(struct ufs_qcom_host *host)
{
	struct device_node *node = host->hba->dev->of_node;

	host->disable_wb_support = of_property_read_bool(node,
			"qcom,disable-wb-support");
	if (host->disable_wb_support)
		pr_info("%s: WB support disabled\n", __func__);
}

/*
 * ufs_qcom_parse_ber_monitor - read from DTS whether BER monitor should be disabled.
 */
static void ufs_qcom_parse_ber_monitor(struct ufs_qcom_host *host)
{
	struct device_node *node = host->hba->dev->of_node;

	host->disable_ber_mon = of_property_read_bool(node, "qcom,disable-ber-mon");
	if (host->disable_ber_mon)
		dev_info(host->hba->dev, "%s: BER monitor is disabled\n",
			 __func__);
}

/**
 * ufs_qcom_device_reset() - toggle the (optional) device reset line
 * @hba: per-adapter instance
 *
 * Toggles the (optional) reset line to reset the attached device.
 */
static int ufs_qcom_device_reset(struct ufs_hba *hba)
{
#define HS_LSS_MODE	0x80000000
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct device_node *np = hba->dev->of_node;
	int ret = 0;

	/* reset gpio is optional */
	if (!host->device_reset)
		return -EOPNOTSUPP;

	/*
	 * The UFS device shall detect reset pulses of 1us, sleep for 10us to
	 * be on the safe side.
	 */
	ufs_qcom_device_reset_ctrl(hba, true);
	usleep_range(10, 15);

	/* Reset UFS Host Controller and PHY */
	ret = ufs_qcom_host_reset(hba);
	if (ret)
		dev_warn(hba->dev, "%s: host reset returned %d\n",
				 __func__, ret);

	/* Restore the content of UFS_MEM_DEBUG_SPARE_CFG from boot loader */
	if (host->hw_ver.major >= 0x7) {
		/*
		 * For RUMI kbdev stand alone mode (without having PBL/XBL),
		 * only support HS LSS.
		 * In normal FBC, the state of the HS_LSS_MODE is passed from
		 * the PBL/XBL. It was saved into debug_spare_cfg_copy at the
		 * beginning of ufs_qcom_init().
		 */
		if (of_property_read_bool(np, "qcom,ufs-is-rumi"))
			host->debug_spare_cfg_copy |= HS_LSS_MODE;

		ufshcd_writel(hba, host->debug_spare_cfg_copy,
			REG_UFS_DEBUG_SPARE_CFG);
		/* This read works as mb()  */
		readl_relaxed(hba->mmio_base + REG_UFS_DEBUG_SPARE_CFG);
	}

	ufs_qcom_device_reset_ctrl(hba, false);
	usleep_range(10, 15);

	return 0;
}

#if IS_ENABLED(CONFIG_DEVFREQ_GOV_SIMPLE_ONDEMAND)
static void ufs_qcom_config_scaling_param(struct ufs_hba *hba,
					struct devfreq_dev_profile *p,
					struct devfreq_simple_ondemand_data *d)
{
	struct device *dev = hba->dev;
	struct device_node *np = dev->of_node;

	p->polling_ms = 60;
	p->timer = DEVFREQ_TIMER_DELAYED;
	d->upthreshold = 70;
	d->downdifferential = 65;

	of_property_read_u32(np, "qcom,devfreq_polling_ms", &p->polling_ms);
	of_property_read_u32(np, "qcom,devfreq_upthreshold", &d->upthreshold);
	of_property_read_u32(np, "qcom,devfreq_downdifferential", &d->downdifferential);

	hba->clk_scaling.suspend_on_no_request = true;
}

#else
static void ufs_qcom_config_scaling_param(struct ufs_hba *hba,
		struct devfreq_dev_profile *p,
		struct devfreq_simple_ondemand_data *data)

#endif

static struct ufs_dev_quirk ufs_qcom_dev_fixups[] = {
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = UFS_ANY_MODEL,
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_HSG1_SYNC_LENGTH },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUEG4RHHD-B0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUFG8RHHD-B0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUGGARHHD-B0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUEG4RHHF-F0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUFG8RHHF-F0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUFG4NHHB-F0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_SAMSUNG,
	  .model = "KLUGG8NHHB-F0G1",
	  .quirk = UFS_DEVICE_QUIRK_PA_TX_DEEMPHASIS_TUNING },
	{ .wmanufacturerid = UFS_VENDOR_MICRON,
	  .model = UFS_ANY_MODEL,
	  .quirk = UFS_DEVICE_QUIRK_DELAY_BEFORE_LPM },
	{ .wmanufacturerid = UFS_VENDOR_SKHYNIX,
	  .model = UFS_ANY_MODEL,
	  .quirk = UFS_DEVICE_QUIRK_DELAY_BEFORE_LPM },
	{ .wmanufacturerid = UFS_VENDOR_WDC,
	  .model = UFS_ANY_MODEL,
	  .quirk = UFS_DEVICE_QUIRK_HOST_PA_TACTIVATE },
	{}
};

static void ufs_qcom_fixup_dev_quirks(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	ufshcd_fixup_dev_quirks(hba, ufs_qcom_dev_fixups);

	if (host->hw_ver.major >= 0x7)
		hba->dev_quirks &= ~UFS_DEVICE_QUIRK_RECOVERY_FROM_DL_NAC_ERRORS;
}

static int ufs_qcom_mcq_config_resource(struct ufs_hba *hba)
{
	struct platform_device *pdev = to_platform_device(hba->dev);
	struct resource *res;
	/* Map the MCQ configuration region */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "mcq");
	if (!res) {
		dev_err(hba->dev, "MCQ resource not found in device tree\n");
		return -ENODEV;
	}
	hba->mcq_base = devm_ioremap_resource(hba->dev, res);
	if (IS_ERR(hba->mcq_base)) {
		dev_err(hba->dev, "Failed to map MCQ region: %ld\n",
			PTR_ERR(hba->mcq_base));
		return PTR_ERR(hba->mcq_base);
	}
	return 0;
}

static int ufs_qcom_op_runtime_config(struct ufs_hba *hba)
{
	struct ufshcd_mcq_opr_info_t *opr;
	int i;
	u32 doorbell_offsets[OPR_MAX];
	/*
	 * Configure doorbell address offsets in MCQ configuration registers.
	 * These values are offsets relative to mmio_base (UFS_HCI_BASE).
	 *
	 * Memory Layout:
	 * - mmio_base = UFS_HCI_BASE
	 * - mcq_base  = MCQ_CONFIG_BASE = mmio_base + (UFS_QCOM_MCQCAP_QCFGPTR * 0x200)
	 * - Doorbell registers are at: mmio_base + (UFS_QCOM_MCQCAP_QCFGPTR * 0x200) +
	 * -				UFS_QCOM_MCQ_SQD_OFFSET
	 * - Which is also: mcq_base +  UFS_QCOM_MCQ_SQD_OFFSET
	 */
	doorbell_offsets[OPR_SQD] = UFS_QCOM_SQD_ADDR_OFFSET;
	doorbell_offsets[OPR_SQIS] = UFS_QCOM_SQIS_ADDR_OFFSET;
	doorbell_offsets[OPR_CQD] = UFS_QCOM_CQD_ADDR_OFFSET;
	doorbell_offsets[OPR_CQIS] = UFS_QCOM_CQIS_ADDR_OFFSET;
	/*
	 * Configure MCQ operation registers.
	 *
	 * The doorbell registers are physically located within the MCQ region:
	 * - doorbell_physical_addr = mmio_base + doorbell_offset
	 * - doorbell_physical_addr = mcq_base + (doorbell_offset - MCQ_CONFIG_OFFSET)
	 */
	for (i = 0; i < OPR_MAX; i++) {
		opr = &hba->mcq_opr[i];
		opr->offset = doorbell_offsets[i];  /* Offset relative to mmio_base */
		opr->stride = UFS_QCOM_MCQ_STRIDE;  /* 256 bytes between queues */
		/*
		 * Calculate the actual doorbell base address within MCQ region:
		 * base = mcq_base + (doorbell_offset - MCQ_CONFIG_OFFSET)
		 */
		opr->base = hba->mcq_base + (opr->offset - UFS_QCOM_MCQ_CONFIG_OFFSET);
	}
	return 0;
}

static int ufs_qcom_get_hba_mac(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 capabilities;
	int mac;

	if (host->hw_ver.major < 0x7)
		return MAX_SUPP_MAC;

	capabilities = ufshcd_readl(hba, REG_CONTROLLER_CAPABILITIES);
	mac = capabilities & MASK_TRANSFER_REQUESTS_SLOTS_MCQ;

	/* MAC is a zero-based value */
	return ++mac;
}

static int ufs_qcom_get_outstanding_cqs(struct ufs_hba *hba,
					unsigned long *ocqs)
{
	/* Read from MCQ vendor-specific register in MCQ region */
	*ocqs = readl(hba->mcq_base + UFS_MEM_CQIS_VS);

	return 0;
}

static void ufs_qcom_write_msi_msg(struct msi_desc *desc, struct msi_msg *msg)
{
	struct device *dev = msi_desc_to_dev(desc);
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	/* Cache the ESI low/high addresses */
	host->esi_lba = msg->address_lo;
	host->esi_uba = msg->address_hi;

	ufshcd_mcq_config_esi(hba, msg);
}

static irqreturn_t ufs_qcom_mcq_esi_handler(int irq, void *data)
{
	struct msi_desc *desc = data;
	struct device *dev = msi_desc_to_dev(desc);
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 id = desc->msi_index;
	struct ufs_hw_queue *hwq = &hba->uhq[id];

	ufs_qcom_log_str(host, "!,%d,%u\n", irq, id);
	ufshcd_mcq_write_cqis(hba, 0x1, id);
	atomic_add(1, &host->cqhp_update_pending);
	ufshcd_mcq_poll_cqe_lock(hba, hwq);
	atomic_sub(1, &host->cqhp_update_pending);

	return IRQ_HANDLED;
}

static int ufs_qcom_config_esi(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct msi_desc *desc;
	struct msi_desc *failed_desc = NULL;
	int nr_irqs, ret;

	if (host->esi_enabled)
		return 0;

	if (host->esi_irq_configured)
		goto enable_esi;

	/*
	 * 1. We only handle CQs as of now.
	 * 2. Poll queues do not need ESI.
	 */
	nr_irqs = hba->nr_hw_queues - hba->nr_queues[HCTX_TYPE_POLL];
	ret = platform_device_msi_init_and_alloc_irqs(hba->dev, nr_irqs,
						      ufs_qcom_write_msi_msg);
	if (ret) {
		dev_err(hba->dev, "Failed to request Platform MSI %d\n", ret);
		return ret;
	}

	__msi_lock_descs(hba->dev);
	msi_for_each_desc(desc, hba->dev, MSI_DESC_ALL) {
		ret = devm_request_irq(hba->dev, desc->irq,
				       ufs_qcom_mcq_esi_handler,
				       IRQF_SHARED, "qcom-mcq-esi", desc);
		if (ret) {
			dev_err(hba->dev, "%s: Fail to request IRQ for %d, err = %d\n",
				__func__, desc->irq, ret);
			failed_desc = desc;
			break;
		}
	}
	__msi_unlock_descs(hba->dev);

	if (ret) {
		/* Rewind */
		__msi_lock_descs(hba->dev);
		msi_for_each_desc(desc, hba->dev, MSI_DESC_ALL) {
			if (desc == failed_desc)
				break;
			devm_free_irq(hba->dev, desc->irq, hba);
		}
		__msi_unlock_descs(hba->dev);
		platform_device_msi_free_irqs_all(hba->dev);

		return ret;
	}

	ufs_qcom_set_esi_affinity_hint(hba);
	cpuhp_setup_state_nocalls(CPUHP_AP_ONLINE_DYN, "ufs_qcom:online",
				  ufs_qcom_cpu_online, NULL);

enable_esi:
	if (host->esi_irq_configured) {
		ufshcd_writel(hba, host->esi_lba, REG_UFS_ESILBA);
		ufshcd_writel(hba, host->esi_uba, REG_UFS_ESIUBA);
	}

	if (host->hw_ver.major >= 6)
		ufshcd_rmwl(hba, ESI_VEC_MASK, FIELD_PREP(ESI_VEC_MASK, MAX_ESI_VEC - 1),
			    REG_UFS_CFG3);

	ufshcd_mcq_enable_esi(hba);

	host->esi_enabled = true;
	host->esi_irq_enabled = true;
	host->esi_irq_configured = true;

	return 0;
}

static unsigned long ufs_qcom_opp_freq_to_clk_freq(struct ufs_hba *hba,
						   unsigned long freq, char *name)
{
	struct ufs_clk_info *clki;
	struct dev_pm_opp *opp;
	unsigned long clk_freq;
	int idx = 0;
	bool found = false;

	opp = dev_pm_opp_find_freq_exact_indexed(hba->dev, freq, 0, true);
	if (IS_ERR_OR_NULL(opp)) {
		dev_err(hba->dev, "%s: Failed to find OPP for exact frequency %lu\n",
			__func__, freq);
		return 0;
	}

	list_for_each_entry(clki, &hba->clk_list_head, list) {
		if (!strcmp(clki->name, name)) {
			found = true;
			break;
		}

		idx++;
	}

	if (!found) {
		dev_err(hba->dev, "Failed to find clock '%s' in clk list\n", name);
		dev_pm_opp_put(opp);
		return 0;
	}

	clk_freq = dev_pm_opp_get_freq_indexed(opp, idx);

	dev_pm_opp_put(opp);

	return clk_freq;
}

static u32 ufs_qcom_freq_to_gear_speed(struct ufs_hba *hba, unsigned long freq)
{
	struct dev_pm_opp *opp;
	unsigned long unipro_freq;
	u32 gear = UFS_HS_DONT_CHANGE;

	if (!hba->use_pm_opp)
		return gear;

	opp = dev_pm_opp_find_freq_exact_indexed(hba->dev, freq, 0, true);
	if (IS_ERR_OR_NULL(opp)) {
		dev_err(hba->dev, "%s: Failed to find OPP for exact frequency %lu\n",
			__func__, freq);
		return gear;
	}

	/* Get HS gear speed from 'opp-level' */
	gear = dev_pm_opp_get_level(opp);
	dev_pm_opp_put(opp);

	/*
	 * Greater than max gear means that there is no specified gear configured in DT
	 * or the specified gear is invalid.
	 */
	if (gear <= hba->max_pwr_info.info.gear_rx)
		return gear;

	gear = UFS_HS_DONT_CHANGE;
	unipro_freq = ufs_qcom_opp_freq_to_clk_freq(hba, freq, "core_clk_unipro");
	switch (unipro_freq) {
	case 403000000:
		gear = UFS_HS_G5;
		break;
	case 300000000:
		gear = UFS_HS_G4;
		break;
	case 201500000:
		gear = UFS_HS_G3;
		break;
	case 150000000:
	case 100000000:
		gear = UFS_HS_G2;
		break;
	case 75000000:
	case 37500000:
		gear = UFS_HS_G1;
		break;
	default:
		dev_err(hba->dev, "%s: Unsupported clock freq [sys_clk: %lu, unipro_clk: %lu]\n",
			__func__, freq, unipro_freq);
		return UFS_HS_DONT_CHANGE;
	}

	return min_t(u32, gear, hba->max_pwr_info.info.gear_rx);
}

static void ufs_qcom_config_scsi_dev(struct scsi_device *sdev)
{
	sdev->broken_fua = 1;
}

static int ufs_qcom_host_eom_config(struct ufs_hba *hba, int lane,
				    struct ufs_eom_coord *eom_coord,
				    u32 target_test_count)
{
	enum ufs_eom_eye_mask eye_mask = eom_coord->eye_mask;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	int v_step = eom_coord->v_step;
	int t_step = eom_coord->t_step;
	u32 volt_step, timing_step;
	int ret;

	if (abs(v_step) > UFS_QCOM_EOM_VOLTAGE_STEPS_MAX) {
		dev_err(hba->dev, "Invalid EOM Voltage Step: %d\n", v_step);
		return -ERANGE;
	}

	if (abs(t_step) > UFS_QCOM_EOM_TIMING_STEPS_MAX) {
		dev_err(hba->dev, "Invalid EOM Timing Step: %d\n", t_step);
		return -ERANGE;
	}

	if (v_step < 0)
		volt_step = RX_EYEMON_NEGATIVE_STEP_BIT | (u32)(-v_step);
	else
		volt_step = (u32)v_step;

	if (t_step < 0)
		timing_step = RX_EYEMON_NEGATIVE_STEP_BIT | (u32)(-t_step);
	else
		timing_step = (u32)t_step;

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB_SEL(RX_EYEMON_ENABLE,
				UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
			     BIT(eye_mask) | RX_EYEMON_EXTENDED_VRANGE_BIT);
	if (ret) {
		dev_err(hba->dev, "Failed to enable Host EOM on Lane %d: %d\n",
			lane, ret);
		return ret;
	}

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB_SEL(RX_EYEMON_TIMING_STEPS,
				UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
			     timing_step);
	if (ret) {
		dev_err(hba->dev, "Failed to set Host EOM timing step on Lane %d: %d\n",
			lane, ret);
		return ret;
	}

	ret = ufs_qcom_phy_eom_vstep_set(phy, lane, v_step >= 0 ? 0 : 1,
					 v_step >= 0 ? v_step : -v_step);
	if (ret == -EOPNOTSUPP) {
		ret = ufshcd_dme_set(hba, UIC_ARG_MIB_SEL(RX_EYEMON_VOLTAGE_STEPS,
					UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
				     volt_step);
		if (ret) {
			dev_err(hba->dev, "Failed to set Host EOM voltage step on Lane %d: %d\n",
				lane, ret);
			return ret;
		}
	} else if (ret) {
		dev_err(hba->dev, "Failed to set Host EOM voltage step on Lane %d via PHY based register: %d\n",
			lane, ret);
		return ret;
	}

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB_SEL(RX_EYEMON_TARGET_TEST_COUNT,
				UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
			     target_test_count);
	if (ret)
		dev_err(hba->dev, "Failed to set Host EOM target test count on Lane %d: %d\n",
			lane, ret);

	return ret;
}

static int ufs_qcom_host_eom_may_stop(struct ufs_hba *hba, int lane,
				      u32 target_test_count, u32 *err_count)
{
	u32 start, tested_count, error_count;
	int ret;

	ret = ufshcd_dme_get(hba, UIC_ARG_MIB_SEL(RX_EYEMON_START,
				UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
			     &start);
	if (ret) {
		dev_err(hba->dev, "Failed to get Host EOM start status on Lane %d: %d\n",
			lane, ret);
		return ret;
	}

	if (start & 0x1)
		return -EAGAIN;

	ret = ufshcd_dme_get(hba, UIC_ARG_MIB_SEL(RX_EYEMON_TESTED_COUNT,
				UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
			     &tested_count);
	if (ret) {
		dev_err(hba->dev, "Failed to get Host EOM tested count on Lane %d: %d\n",
			lane, ret);
		return ret;
	}

	ret = ufshcd_dme_get(hba, UIC_ARG_MIB_SEL(RX_EYEMON_ERROR_COUNT,
				UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
			     &error_count);
	if (ret) {
		dev_err(hba->dev, "Failed to get Host EOM error count on Lane %d: %d\n",
			lane, ret);
		return ret;
	}

	/* EOM can stop */
	if ((tested_count >= target_test_count - 3) || error_count > 0) {
		*err_count = error_count;

		/* Disable EOM */
		ret = ufshcd_dme_set(hba, UIC_ARG_MIB_SEL(RX_EYEMON_ENABLE,
					UIC_ARG_MPHY_RX_GEN_SEL_INDEX(lane)),
				     0x0);
		if (ret) {
			dev_err(hba->dev, "Failed to disable Host EOM on Lane %d: %d\n",
				lane, ret);
			return ret;
		}
	} else {
		return -EAGAIN;
	}

	return 0;
}

static int ufs_qcom_adjust_v_step(struct ufs_hba *hba, int lane,
				  const struct ufs_eom_coord *eom_coord,
				  struct ufs_eom_coord *eom_coord_per_lane)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int vth;

	if (!eom_coord_per_lane)
		return -EINVAL;

	if (lane >= UFS_MAX_LANES)
		return -ERANGE;

	memcpy(eom_coord_per_lane, eom_coord, sizeof(*eom_coord_per_lane));

	/* No need to adjust voltage step */
	if (!eom_coord->v_step_relative_to_vth ||
	    eom_coord->eye_mask == UFS_EOM_EYE_MASK_M)
		return 0;

	switch (eom_coord->eye_mask) {
	case UFS_EOM_EYE_MASK_U:
		if (host->rx_vth[lane].h_vth <= UFS_QCOM_H_VTH_BOUND) {
			dev_err(hba->dev, "Invalid H_VTH: %d\n",
				host->rx_vth[lane].h_vth);
			return -ERANGE;
		}
		vth = host->rx_vth[lane].h_vth;
		break;
	case UFS_EOM_EYE_MASK_L:
		if (host->rx_vth[lane].l_vth >= UFS_QCOM_L_VTH_BOUND) {
			dev_err(hba->dev, "Invalid L_VTH: %d\n",
				host->rx_vth[lane].l_vth);
			return -ERANGE;
		}
		vth = host->rx_vth[lane].l_vth;
		break;
	default:
		return -EINVAL;
	}

	eom_coord_per_lane->v_step += vth;

	return 0;
}

static int ufs_qcom_host_eom_scan(struct ufs_hba *hba, int num_lanes,
				  const struct ufs_eom_coord *eom_coord,
				  u32 target_test_count, u32 *err_count)
{
	struct ufs_eom_coord eom_coord_per_lane[UFS_MAX_LANES] = {};
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	bool eom_stopped[UFS_MAX_LANES] = { 0 };
	struct phy *phy = host->generic_phy;
	int lane, ret;
	u32 setting;

	if (!err_count || !eom_coord)
		return -EINVAL;

	if (num_lanes <= 0 || num_lanes > UFS_MAX_LANES)
		return -ERANGE;

	if (target_test_count < UFS_QCOM_EOM_TARGET_TEST_COUNT_MIN) {
		dev_err(hba->dev, "Target test count (%u) too small for Host EOM\n",
			target_test_count);
		return -ERANGE;
	}

	for (lane = 0; lane < num_lanes; lane++) {
		ret = ufs_qcom_adjust_v_step(hba, lane, eom_coord,
					     &eom_coord_per_lane[lane]);
		if (ret) {
			dev_err(hba->dev, "Failed to adjust v_step: %d\n", ret);
			return ret;
		}

		ret = ufs_qcom_host_eom_config(hba, lane, &eom_coord_per_lane[lane],
					       target_test_count);
		if (ret) {
			dev_err(hba->dev, "Failed to config Host RX EOM: %d\n", ret);
			goto out;
		}
	}

	/*
	 * Trigger a PACP_PWR_req to kick start EOM, but not to really change
	 * the Power Mode.
	 */
	ret = ufshcd_uic_change_pwr_mode(hba, FAST_MODE << 4 | FAST_MODE);
	if (ret) {
		dev_err(hba->dev, "Failed to change power mode to kick start Host EOM: %d\n",
			ret);
		goto out;
	}

more_burst:
	/* Create burst on Host RX Lane. */
	ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_LOCALVERINFO), &setting);
	if (ret)
		goto out;

	for (lane = 0; lane < num_lanes; lane++) {
		if (eom_stopped[lane])
			continue;

		ret = ufs_qcom_host_eom_may_stop(hba, lane, target_test_count,
						 &err_count[lane]);
		if (!ret) {
			eom_stopped[lane] = true;
		} else if (ret == -EAGAIN) {
			/* Need more burst to excercise EOM */
			goto more_burst;
		} else {
			dev_err(hba->dev, "Failed to stop Host EOM: %d\n", ret);
			break;
		}

		dev_dbg(hba->dev, "Host RX Lane %d EOM, v_step %d, t_step %d, error count %u\n",
			lane, eom_coord->v_step, eom_coord->t_step,
			err_count[lane]);
	}

out:
	for (lane = 0; lane < num_lanes; lane++)
		ufs_qcom_phy_eom_vstep_clear(phy, lane);

	return ret;
}

static inline bool ufs_qcom_is_fatal_eom_ret(int ret)
{
	return ret && ret != -EINVAL && ret != -ERANGE;
}

static int
ufs_qcom_host_rx_fom_eval_points(struct ufs_hba *hba, int num_lanes, u32 *fom,
				 const struct ufs_qcom_rx_fom_profile *profile)
{
	u32 fom_scaled[UFS_MAX_LANES] = { 0 };
	const struct ufs_eom_coord *eom_coord;
	u32 eom_err_count[UFS_MAX_LANES];
	int i, lane, ret;

	if (!fom || !profile || !profile->num_coords || !profile->coords ||
	    !profile->weight_div)
		return -EINVAL;

	if (num_lanes <= 0 || num_lanes > UFS_MAX_LANES)
		return -ERANGE;

	eom_coord = profile->coords;
	for (i = 0; i < profile->num_coords; i++, eom_coord++) {
		/*
		 * Reset per-coordinate error state so tolerated scan failures
		 * don't inherit pass results from prior points.
		 */
		for (lane = 0; lane < num_lanes; lane++)
			eom_err_count[lane] = UFS_QCOM_EOM_ERR_COUNT_FAIL_DEFAULT;

		ret = ufs_qcom_host_eom_scan(hba, num_lanes, eom_coord,
					     profile->target_test_count,
					     eom_err_count);
		/* Link is broken most probably */
		if (ufs_qcom_is_fatal_eom_ret(ret))
			return ret;

		for (lane = 0; lane < num_lanes; lane++) {
			/* Bad coordinates have no weights */
			if (eom_err_count[lane])
				continue;
			fom_scaled[lane] += profile->coord_weight;
		}
	}

	for (lane = 0; lane < num_lanes; lane++)
		fom[lane] = (fom_scaled[lane] / profile->weight_div) & RX_FOM_VALUE_MASK;

	return 0;
}

static int ufs_qcom_host_eom_scan_lane(struct ufs_hba *hba, int lane,
				       struct ufs_eom_coord *eom_coord,
				       u32 target_test_count, u32 *err_count)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 setting;
	int ret;

	if (!eom_coord || !err_count)
		return -EINVAL;

	if (target_test_count < UFS_QCOM_EOM_TARGET_TEST_COUNT_MIN) {
		dev_err(hba->dev, "Target test count (%u) too small for Host EOM\n",
			target_test_count);
		return -ERANGE;
	}

	ret = ufs_qcom_host_eom_config(hba, lane, eom_coord, target_test_count);
	if (ret) {
		dev_err(hba->dev, "Failed to config Host RX EOM: %d\n", ret);
		goto out;
	}

	/*
	 * Trigger a PACP_PWR_req to kick start EOM, but not to really change
	 * the Power Mode.
	 */
	ret = ufshcd_uic_change_pwr_mode(hba, FAST_MODE << 4 | FAST_MODE);
	if (ret) {
		dev_err(hba->dev, "Failed to change power mode to kick start Host EOM: %d\n",
			ret);
		goto out;
	}

more_burst:
	/* Create burst on Host RX Lane. */
	ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_LOCALVERINFO), &setting);
	if (ret)
		goto out;

	ret = ufs_qcom_host_eom_may_stop(hba, lane, target_test_count, err_count);
	if (ret == -EAGAIN) {
		/* Need more burst to exercise EOM */
		goto more_burst;
	} else if (ret) {
		dev_err(hba->dev, "Failed to stop Host EOM: %d\n", ret);
		goto out;
	}

	dev_dbg(hba->dev, "Host RX Lane %d EOM, v_step %d, t_step %d, error count %u\n",
		lane, eom_coord->v_step, eom_coord->t_step, *err_count);

out:
	ufs_qcom_phy_eom_vstep_clear(phy, lane);

	return ret;
}

static int
ufs_qcom_host_eom_find_horizontal_boundary(struct ufs_hba *hba, int lane,
					   u32 gear,
					   enum ufs_eom_eye_mask eye_mask,
					   u32 target_test_count,
					   int beginning_timing_step,
					   enum ufs_qcom_eom_boundary_dir dir,
					   int *boundary)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int timing_steps_max = (int)host->eom_timing_steps_cap;
	int left_most_timing_step, right_most_timing_step;
	struct ufs_eom_coord eom_coord = {};
	const char *eye_name;
	u32 err_count;
	int ret;

	if (!boundary)
		return -EINVAL;

	if (dir != UFS_QCOM_EOM_BOUNDARY_LEFT &&
	    dir != UFS_QCOM_EOM_BOUNDARY_RIGHT)
		return -EINVAL;

	if (gear < UFS_HS_G6 && eye_mask != UFS_EOM_EYE_MASK_M) {
		dev_err(hba->dev, "%s: Invalid EOM eye mask (%d) for HS-G%u\n",
			__func__, eye_mask, gear);
		return -EINVAL;
	}

	eom_coord.eye_mask = eye_mask;

	if (dir == UFS_QCOM_EOM_BOUNDARY_LEFT) {
		left_most_timing_step = -timing_steps_max;
		right_most_timing_step = 0;
	} else {
		left_most_timing_step = 0;
		right_most_timing_step = timing_steps_max;
	}

	if (beginning_timing_step < left_most_timing_step)
		eom_coord.t_step = left_most_timing_step;
	else if (beginning_timing_step > right_most_timing_step)
		eom_coord.t_step = right_most_timing_step;
	else
		eom_coord.t_step = beginning_timing_step;

	switch (eye_mask) {
	case UFS_EOM_EYE_MASK_M:
		eye_name = "middle";
		break;
	case UFS_EOM_EYE_MASK_U:
		eom_coord.v_step = host->rx_vth[lane].h_vth;
		eye_name = "upper";
		break;
	case UFS_EOM_EYE_MASK_L:
		eom_coord.v_step = host->rx_vth[lane].l_vth;
		eye_name = "lower";
		break;
	default:
		return -EINVAL;
	}

	ret = ufs_qcom_host_eom_scan_lane(hba, lane, &eom_coord,
					  target_test_count, &err_count);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to scan Host RX Lane %d EOM: %d\n",
			__func__, lane, ret);
		return ret;
	}

	if (err_count) {
		do {
			/* Try timing steps to the right most */
			if (dir == UFS_QCOM_EOM_BOUNDARY_LEFT &&
			    ++eom_coord.t_step > right_most_timing_step) {
				dev_dbg(hba->dev, "Host RX Lane %d %s eye EOM reached right most timing step (%d)\n",
					lane, eye_name, right_most_timing_step);
				return -ERANGE;
			/* Try timing steps to the left most */
			} else if (dir == UFS_QCOM_EOM_BOUNDARY_RIGHT &&
				   --eom_coord.t_step < left_most_timing_step) {
				dev_dbg(hba->dev, "Host RX Lane %d %s eye EOM reached left most timing step (%d)\n",
					lane, eye_name, left_most_timing_step);
				return -ERANGE;
			}

			ret = ufs_qcom_host_eom_scan_lane(hba, lane, &eom_coord,
							  target_test_count,
							  &err_count);
			if (ret) {
				dev_err(hba->dev, "%s: Failed to scan Host RX Lane %d EOM: %d\n",
					__func__, lane, ret);
				return ret;
			}

			if (!err_count) {
				*boundary = eom_coord.t_step;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye %s timing step boundary: %d\n",
					lane, eye_name,
					dir == UFS_QCOM_EOM_BOUNDARY_LEFT ? "left" : "right",
					*boundary);
				return 0;
			}
		} while (1);
	} else {
		do {
			/* Try timing steps to the left most */
			if (dir == UFS_QCOM_EOM_BOUNDARY_LEFT &&
			    --eom_coord.t_step < left_most_timing_step) {
				*boundary = left_most_timing_step;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye left timing step boundary: %d\n",
					lane, eye_name, *boundary);
				return 0;
			/* Try timing steps to the right most */
			} else if (dir == UFS_QCOM_EOM_BOUNDARY_RIGHT &&
				   ++eom_coord.t_step > right_most_timing_step) {
				*boundary = right_most_timing_step;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye right timing step boundary: %d\n",
					lane, eye_name, *boundary);
				return 0;
			}

			ret = ufs_qcom_host_eom_scan_lane(hba, lane, &eom_coord,
							  target_test_count,
							  &err_count);
			if (ret) {
				dev_err(hba->dev, "%s: Failed to scan Host RX Lane %d EOM: %d\n",
					__func__, lane, ret);
				return ret;
			}

			if (err_count) {
				*boundary = (dir == UFS_QCOM_EOM_BOUNDARY_LEFT) ?
					    eom_coord.t_step + 1 :
					    eom_coord.t_step - 1;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye %s timing step boundary: %d\n",
					lane, eye_name,
					dir == UFS_QCOM_EOM_BOUNDARY_LEFT ? "left" : "right",
					*boundary);
				return 0;
			}
		} while (1);
	}
}

static int
ufs_qcom_host_eom_find_vertical_boundary(struct ufs_hba *hba, int lane,
					 u32 gear,
					 enum ufs_eom_eye_mask eye_mask,
					 u32 target_test_count,
					 int beginning_volt_step,
					 enum ufs_qcom_eom_boundary_dir dir,
					 int *boundary)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int volt_steps_max = (int)host->eom_voltage_steps_cap;
	int volt_step_ceiling, volt_step_floor;
	struct ufs_eom_coord eom_coord = {};
	const char *eye_name;
	u32 err_count;
	int ret;

	if (!boundary)
		return -EINVAL;

	if (dir != UFS_QCOM_EOM_BOUNDARY_TOP &&
	    dir != UFS_QCOM_EOM_BOUNDARY_BOTTOM)
		return -EINVAL;

	if (gear < UFS_HS_G6 && eye_mask != UFS_EOM_EYE_MASK_M) {
		dev_err(hba->dev, "%s: Invalid EOM eye mask (%d) for HS-G%u\n",
			__func__, eye_mask, gear);
		return -EINVAL;
	}

	eom_coord.eye_mask = eye_mask;
	/* Timing center is fixed to 0 by HW design. */
	eom_coord.t_step = 0;

	switch (eye_mask) {
	case UFS_EOM_EYE_MASK_M:
		if (gear < UFS_HS_G6) {
			if (dir == UFS_QCOM_EOM_BOUNDARY_TOP) {
				volt_step_ceiling = volt_steps_max;
				volt_step_floor = 0;
			} else {
				volt_step_ceiling = 0;
				volt_step_floor = -volt_steps_max;
			}
		} else {
			if (dir == UFS_QCOM_EOM_BOUNDARY_TOP) {
				volt_step_ceiling = volt_steps_max / 3;
				volt_step_floor = 0;
			} else {
				volt_step_ceiling = 0;
				volt_step_floor = -volt_steps_max / 3;
			}
		}
		eye_name = "middle";
		break;
	case UFS_EOM_EYE_MASK_U:
		if (dir == UFS_QCOM_EOM_BOUNDARY_TOP) {
			volt_step_ceiling = volt_steps_max;
			volt_step_floor = host->rx_vth[lane].h_vth;

		} else {
			volt_step_ceiling = host->rx_vth[lane].h_vth;
			volt_step_floor = volt_steps_max / 3;
		}
		eye_name = "upper";
		break;
	case UFS_EOM_EYE_MASK_L:
		if (dir == UFS_QCOM_EOM_BOUNDARY_TOP) {
			volt_step_ceiling = -volt_steps_max / 3;
			volt_step_floor = host->rx_vth[lane].l_vth;

		} else {
			volt_step_ceiling = host->rx_vth[lane].l_vth;
			volt_step_floor = -volt_steps_max;
		}
		eye_name = "lower";
		break;
	default:
		return -EINVAL;
	}

	if (beginning_volt_step > volt_step_ceiling)
		eom_coord.v_step = volt_step_ceiling;
	else if (beginning_volt_step < volt_step_floor)
		eom_coord.v_step = volt_step_floor;
	else
		eom_coord.v_step = beginning_volt_step;

	ret = ufs_qcom_host_eom_scan_lane(hba, lane, &eom_coord,
					  target_test_count, &err_count);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to scan Host RX Lane %d EOM: %d\n",
			__func__, lane, ret);
		return ret;
	}

	if (err_count) {
		do {
			/* Try voltage steps down to floor */
			if (dir == UFS_QCOM_EOM_BOUNDARY_TOP &&
			    --eom_coord.v_step < volt_step_floor) {
				dev_dbg(hba->dev, "Host RX Lane %d %s eye EOM reached floor voltage step (%d)\n",
					lane, eye_name, volt_step_floor);
				return -ERANGE;
			/* Try voltage steps down to ceiling */
			} else if (dir == UFS_QCOM_EOM_BOUNDARY_BOTTOM &&
				   ++eom_coord.v_step > volt_step_ceiling) {
				dev_dbg(hba->dev, "Host RX Lane %d %s eye EOM reached ceiling voltage step (%d)\n",
					lane, eye_name, volt_step_ceiling);
				return -ERANGE;
			}

			ret = ufs_qcom_host_eom_scan_lane(hba, lane, &eom_coord,
							  target_test_count,
							  &err_count);
			if (ret) {
				dev_err(hba->dev, "%s: Failed to scan Host RX Lane %d EOM: %d\n",
					__func__, lane, ret);
				return ret;
			}

			if (!err_count) {
				*boundary = eom_coord.v_step;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye %s voltage step boundary: %d\n",
					lane, eye_name,
					dir == UFS_QCOM_EOM_BOUNDARY_TOP ? "top" : "bottom",
					*boundary);
				return 0;
			}
		} while (1);
	} else {
		do {
			/* Try voltage steps up to ceiling */
			if (dir == UFS_QCOM_EOM_BOUNDARY_TOP &&
			    ++eom_coord.v_step > volt_step_ceiling) {
				*boundary = volt_step_ceiling;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye top voltage step boundary: %d\n",
					lane, eye_name, *boundary);
				return 0;
			/* Try voltage steps down to floor */
			} else if (dir == UFS_QCOM_EOM_BOUNDARY_BOTTOM &&
				   --eom_coord.v_step < volt_step_floor) {
				*boundary = volt_step_floor;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye bottom voltage step boundary: %d\n",
					lane, eye_name, *boundary);
				return 0;
			}

			ret = ufs_qcom_host_eom_scan_lane(hba, lane, &eom_coord,
							  target_test_count,
							  &err_count);
			if (ret) {
				dev_err(hba->dev, "%s: Failed to scan Host RX Lane %d EOM: %d\n",
					__func__, lane, ret);
				return ret;
			}

			if (err_count) {
				*boundary = (dir == UFS_QCOM_EOM_BOUNDARY_TOP) ?
					    eom_coord.v_step - 1 :
					    eom_coord.v_step + 1;
				dev_dbg(hba->dev, "Found Host RX Lane %d %s eye %s voltage step boundary: %d\n",
					lane, eye_name,
					dir == UFS_QCOM_EOM_BOUNDARY_TOP ? "top" : "bottom",
					*boundary);
				return 0;
			}
		} while (1);
	}
}

static void ufs_qcom_cal_eom_eye_metrics(int boundary_a, int boundary_b,
					 int center, int mask_size_half,
					 struct ufs_qcom_eom_eye_metrics *metrics)
{
	int boundary_min = min(boundary_a, boundary_b);
	int boundary_max = max(boundary_a, boundary_b);
	int boundary_a_to_center = boundary_a - center;
	int boundary_b_to_center = boundary_b - center;
	int boundary_relative_min = min(boundary_a_to_center, boundary_b_to_center);
	int boundary_relative_max = max(boundary_a_to_center, boundary_b_to_center);
	bool crosses_center = boundary_relative_min <= 0 && boundary_relative_max >= 0;

	metrics->span = max(boundary_max - boundary_min + 1, 0);
	/* Two boundaries are on the same side of center, invalid eye opening */
	if (!crosses_center) {
		metrics->valid_half = 0;
		metrics->outside_mask = 0;
		metrics->inside_mask = 0;
	} else {
		metrics->valid_half = min(abs(boundary_a_to_center),
					  abs(boundary_b_to_center));
		metrics->valid_half = max(metrics->valid_half, 0);
		metrics->outside_mask = max(metrics->valid_half - mask_size_half, 0) * 2;
		metrics->inside_mask = min(metrics->valid_half, mask_size_half) * 2 + 1;
	}
}

static u32
ufs_qcom_cal_fom_from_eye_metrics(const struct ufs_qcom_rx_fom_profile *profile,
				  const struct ufs_qcom_eom_eye_metrics *width_metrics,
				  const struct ufs_qcom_eom_eye_metrics *height_metrics)
{
	u32 width_fom;
	u32 height_fom;

	if (!profile || !width_metrics || !height_metrics)
		return 0;

	width_fom = width_metrics->inside_mask * profile->eye_width_inside_mask_weight +
		    width_metrics->outside_mask * profile->eye_width_outside_mask_weight;
	height_fom = height_metrics->inside_mask * profile->eye_height_inside_mask_weight +
		     height_metrics->outside_mask * profile->eye_height_outside_mask_weight;

	return ((width_fom + height_fom) / profile->weight_div) & RX_FOM_VALUE_MASK;
}

static int
ufs_qcom_host_rx_fom_eval_ew_eh(struct ufs_hba *hba, int lane, u32 gear,
				enum ufs_eom_eye_mask eye_mask, u32 *fom,
				const struct ufs_qcom_rx_fom_profile *profile)
{
	struct ufs_qcom_eom_eye_metrics w_metrics, h_metrics;
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	const struct ufs_eom_eye_mask_range *eye_mask_range;
	int mask_width, mask_height;
	int top = 0, bottom = 0;
	int left = 0, right = 0;
	const char *eye_name;
	int vth, ret;

	if (!fom || lane < 0 || lane >= UFS_MAX_LANES || !profile ||
	    !profile->weight_div || !profile->eye_mask_range)
		return -EINVAL;

	if (!host->eom_timing_steps_cap) {
		ret = ufshcd_dme_get(hba, UIC_ARG_MIB_SEL(RX_EYEMON_TIMING_MAX_STEPS_CAP,
					UIC_ARG_MPHY_RX_GEN_SEL_INDEX(0)),
				     &host->eom_timing_steps_cap);
		if (ret)
			return ret;

		dev_dbg(hba->dev, "Host EOM max_timing_steps = %d\n",
			host->eom_timing_steps_cap);
	}

	if (!host->eom_voltage_steps_cap) {
		if (host->hw_ver.major == 0x7) {
			host->eom_voltage_steps_cap = UFS_QCOM_EOM_VOLTAGE_STEPS_MAX;
		} else {
			ret = ufshcd_dme_get(hba, UIC_ARG_MIB_SEL(RX_EYEMON_VOLTAGE_MAX_STEPS_CAP,
						UIC_ARG_MPHY_RX_GEN_SEL_INDEX(0)),
					     &host->eom_voltage_steps_cap);
			if (ret)
				return ret;
		}

		dev_dbg(hba->dev, "Host EOM max_voltage_steps = %d\n",
			host->eom_voltage_steps_cap);
	}

	eye_mask_range = profile->eye_mask_range;
	mask_width = max(eye_mask_range->t_step_right, 0);
	mask_height = max(eye_mask_range->v_step_top, 0);

	switch (eye_mask) {
	case UFS_EOM_EYE_MASK_M:
		vth = 0;
		eye_name = "middle";
		break;
	case UFS_EOM_EYE_MASK_U:
		if (host->rx_vth[lane].h_vth <= UFS_QCOM_H_VTH_BOUND) {
			dev_err(hba->dev, "Invalid H_VTH: %d\n",
				host->rx_vth[lane].h_vth);
			return -ERANGE;
		}

		vth = host->rx_vth[lane].h_vth;
		eye_name = "upper";
		break;
	case UFS_EOM_EYE_MASK_L:
		if (host->rx_vth[lane].l_vth >= UFS_QCOM_L_VTH_BOUND) {
			dev_err(hba->dev, "Invalid L_VTH: %d\n",
				host->rx_vth[lane].l_vth);
			return -ERANGE;
		}

		vth = host->rx_vth[lane].l_vth;
		eye_name = "lower";
		break;
	default:
		return -EINVAL;
	}

	ret = ufs_qcom_host_eom_find_horizontal_boundary(hba, lane, gear, eye_mask,
							 profile->target_test_count,
							 eye_mask_range->t_step_left,
							 UFS_QCOM_EOM_BOUNDARY_LEFT, &left);
	if (ret) {
		dev_dbg(hba->dev, "Failed to find Host RX Lane %d %s eye left boundary: %d\n",
			lane, eye_name, ret);
		return ret;
	}
	dev_dbg(hba->dev, "Host RX Lane %d %s eye left boundary timing step: %d\n",
		lane, eye_name, left);

	ret = ufs_qcom_host_eom_find_horizontal_boundary(hba, lane, gear, eye_mask,
							 profile->target_test_count,
							 eye_mask_range->t_step_right,
							 UFS_QCOM_EOM_BOUNDARY_RIGHT, &right);
	if (ret) {
		dev_dbg(hba->dev, "Failed to find Host RX Lane %d %s eye right boundary: %d\n",
			lane, eye_name, ret);
		return ret;
	}
	dev_dbg(hba->dev, "Host RX Lane %d %s eye right boundary timing step: %d\n",
		lane, eye_name, right);

	ret = ufs_qcom_host_eom_find_vertical_boundary(hba, lane, gear, eye_mask,
						       profile->target_test_count,
						       eye_mask_range->v_step_top + vth,
						       UFS_QCOM_EOM_BOUNDARY_TOP, &top);
	if (ret) {
		dev_dbg(hba->dev, "Failed to find Host RX Lane %d %s eye top boundary: %d\n",
			lane, eye_name, ret);
		return ret;
	}
	dev_dbg(hba->dev, "Host RX Lane %d %s eye top boundary voltage step: %d\n",
		lane, eye_name, top);

	ret = ufs_qcom_host_eom_find_vertical_boundary(hba, lane, gear, eye_mask,
						       profile->target_test_count,
						       eye_mask_range->v_step_bottom + vth,
						       UFS_QCOM_EOM_BOUNDARY_BOTTOM, &bottom);
	if (ret) {
		dev_dbg(hba->dev, "Failed to find Host RX Lane %d %s eye bottom boundary: %d\n",
			lane, eye_name, ret);
		return ret;
	}
	dev_dbg(hba->dev, "Host RX Lane %d %s eye bottom boundary voltage step: %d\n",
		lane, eye_name, bottom);

	ufs_qcom_cal_eom_eye_metrics(left, right, 0, mask_width, &w_metrics);
	ufs_qcom_cal_eom_eye_metrics(bottom, top, vth, mask_height, &h_metrics);
	*fom = ufs_qcom_cal_fom_from_eye_metrics(profile, &w_metrics, &h_metrics);

	dev_dbg(hba->dev, "Host RX Lane %d %s eye width mask (half) = %d, left = %d, right = %d, span = %d\n",
		lane, eye_name, mask_width, left, right, w_metrics.span);
	dev_dbg(hba->dev, "Host RX Lane %d %s eye width valid (half) = %d, inside_mask = %d, outside_mask = %d\n",
		lane, eye_name, w_metrics.valid_half, w_metrics.inside_mask,
		w_metrics.outside_mask);
	dev_dbg(hba->dev, "Host RX Lane %d %s eye height mask (half) = %d, vth = %d, top = %d, bottom = %d, span = %d\n",
		lane, eye_name, mask_height, vth, top, bottom, h_metrics.span);
	dev_dbg(hba->dev, "Host RX Lane %d %s eye height valid (half) = %d, inside_mask = %d, outside_mask = %d\n",
		lane, eye_name, h_metrics.valid_half, h_metrics.inside_mask,
		h_metrics.outside_mask);
	dev_dbg(hba->dev, "Host RX Lane %d %s metrics calculated FOM = %d\n", lane, eye_name, *fom);

	return 0;
}

static int ufs_qcom_host_rx_fom_hw_ver_7(struct ufs_hba *hba, int num_lanes,
					 u32 gear, u32 *fom)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 curr_ahit, setting, vth;
	u32 fom_tmp[UFS_MAX_LANES];
	int lane, lane_ret, ret;

	if (!fom)
		return -EINVAL;

	if (num_lanes <= 0 || num_lanes > UFS_MAX_LANES)
		return -ERANGE;

	/* Create burst on Host RX Lane before reading VTH status */
	ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_LOCALVERINFO), &setting);
	if (ret)
		return ret;

	for (lane = 0; lane < num_lanes; lane++) {
		host->rx_vth[lane].h_vth = ufs_qcom_phy_get_vth_status(phy, lane, UFS_EOM_EYE_U);

		vth = ufs_qcom_phy_get_vth_status(phy, lane, UFS_EOM_EYE_L);
		host->rx_vth[lane].l_vth = -(int)vth;

		dev_dbg(hba->dev, "Host RX Lane %d upper eye H_VTH = %d, lower eye L_VTH = %d\n",
			lane, host->rx_vth[lane].h_vth,
			host->rx_vth[lane].l_vth);
	}

	/* Stop the auto hibernate idle timer */
	curr_ahit = ufshcd_readl(hba, REG_AUTO_HIBERNATE_IDLE_TIMER);
	if (curr_ahit)
		ufshcd_writel(hba, 0, REG_AUTO_HIBERNATE_IDLE_TIMER);

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_TXHSADAPTTYPE), PA_NO_ADAPT);
	if (ret) {
		dev_err(hba->dev, "Failed to select NO_ADAPT before starting Host EOM: %d\n", ret);
		goto out;
	}

	ret = ufs_qcom_host_rx_fom_eval_points(hba, num_lanes, fom,
					       &rx_fom_profile_g6_hw_ver_7);
	if (ufs_qcom_is_fatal_eom_ret(ret))
		goto out;

	/* Non-fatal point-scan errors are tolerated. */
	ret = 0;

	for (lane = 0; lane < num_lanes; lane++) {
		fom_tmp[lane] = 0;

		lane_ret = ufs_qcom_host_rx_fom_eval_ew_eh(hba, lane, gear,
							   UFS_EOM_EYE_MASK_U,
							   &fom_tmp[lane],
							   &rx_fom_profile_g6_hw_ver_7);
		if (ufs_qcom_is_fatal_eom_ret(lane_ret)) {
			ret = lane_ret;
			break;
		}

		if (lane_ret)
			continue;

		fom[lane] += fom_tmp[lane];
		fom[lane] = fom[lane] & RX_FOM_VALUE_MASK;
	}

out:
	/* Restore the auto hibernate idle timer */
	if (curr_ahit)
		ufshcd_writel(hba, curr_ahit, REG_AUTO_HIBERNATE_IDLE_TIMER);

	return ret;
}

/**
 * ufs_qcom_refresh_device_fom() - Refresh device FOM state during TX EQTR
 * @hba: per-adapter instance
 * @pwr_mode: negotiated target power mode
 *
 * Some UFS devices gate RX_FOM updates with an internal control flag.
 * RX_FOM is updated after the first TX EQTR iteration, then remains
 * unchanged in later iterations while that flag stays set.
 *
 * Ideally, the device sets this flag when TX EQTR starts and clears it
 * when TX EQTR completes. On some devices, the flag is not cleared
 * automatically, so software keeps reading the same stale RX_FOM value.
 *
 * For affected devices, perform an explicit hibern8 enter/exit sequence
 * to clear the flag and refresh RX_FOM for the next TX EQTR iteration.
 *
 * Return: 0 on success, negative errno on failure.
 */
static int ufs_qcom_refresh_device_fom(struct ufs_hba *hba,
				       struct ufs_pa_layer_attr *pwr_mode)
{
	struct ufs_dev_info *dev_info = &hba->dev_info;
	struct ufs_pa_layer_attr pwr_mode_hs_g1 = {
		.gear_rx = UFS_HS_G1,
		.gear_tx = UFS_HS_G1,
		.lane_rx = pwr_mode->lane_rx,
		.lane_tx = pwr_mode->lane_tx,
		.pwr_rx = FAST_MODE,
		.pwr_tx = FAST_MODE,
		.hs_rate = pwr_mode->hs_rate,
	};
	struct ufs_pa_layer_attr old_pwr_info;
	bool recover_pwr_mode = false;
	int ret;

	if (dev_info->wmanufacturerid != UFS_VENDOR_TOSHIBA &&
	    strncasecmp(dev_info->model, "THGJFST2E48BATM", 15) &&
	    strncasecmp(dev_info->model, "THGJFST3E88BATN", 15))
		return 0;

	if (hba->pwr_info.gear_tx != UFS_HS_G1) {
		memcpy(&old_pwr_info, &hba->pwr_info, sizeof(struct ufs_pa_layer_attr));

		ret = ufshcd_change_power_mode(hba, &pwr_mode_hs_g1, UFSHCD_PMC_POLICY_FORCE);
		if (ret) {
			dev_err(hba->dev, "%s: Failed to change power mode to HS-G1, Rate-%s before H8 enter: %d\n",
				__func__, ufs_hs_rate_to_str(pwr_mode->hs_rate), ret);
			return ret;
		}

		recover_pwr_mode = true;
	}

	ret = ufshcd_uic_hibern8_enter(hba);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to enter hibernate: %d\n",
			__func__, ret);
		return ret;
	}

	ret = ufshcd_uic_hibern8_exit(hba);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to exit hibernate: %d\n",
			__func__, ret);
		return ret;
	}

	if (recover_pwr_mode) {
		ret = ufshcd_change_power_mode(hba, &old_pwr_info, UFSHCD_PMC_POLICY_FORCE);
		if (ret)
			dev_err(hba->dev, "%s: Failed to retore power mode to HS-G%u, Rate-%s post H8 exit: %d\n",
				__func__, old_pwr_info.gear_tx,
				ufs_hs_rate_to_str(old_pwr_info.hs_rate), ret);
	}

	return ret;
}

static void ufs_qcom_print_tx_eq_params(struct ufs_hba *hba,
					struct ufshcd_tx_eq_params *params)
{
	int lane;

	if (!params)
		return;

	for (lane = 0; lane < UFS_MAX_LANES; lane++)
		dev_err(hba->dev, "Host TX Lane %d EQ Params: PreShoot %u, DeEmphasis %u, FOM %u, PreCodeEn %d\n",
			lane, params->host[lane].preshoot,
			params->host[lane].deemphasis,
			params->host[lane].fom_val,
			params->host[lane].precode_en);

	for (lane = 0; lane < UFS_MAX_LANES; lane++)
		dev_err(hba->dev, "Device TX Lane %d EQ Params: PreShoot %u, DeEmphasis %u, FOM %u, PreCodeEn %d\n",
			lane, params->device[lane].preshoot,
			params->device[lane].deemphasis,
			params->device[lane].fom_val,
			params->device[lane].precode_en);
}

static int
ufs_qcom_get_host_rx_fom_hw_ver_7(struct ufs_hba *hba,
				  struct ufs_pa_layer_attr *pwr_mode,
				  struct tx_eqtr_iter *h_iter,
				  struct tx_eqtr_iter *d_iter)
{
	struct ufshcd_tx_eq_params *params __free(kfree) =
		kzalloc(sizeof(*params), GFP_KERNEL);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr old_pwr_info;
	u32 fom[UFS_MAX_LANES] = { 0 };
	u32 gear = pwr_mode->gear_tx;
	u32 rate = pwr_mode->hs_rate;
	int lane, ret;
	u32 val;

	if (host->hw_ver.major != 0x7 || host->hw_ver.minor > 0x1 ||
	    gear <= UFS_HS_G5 || !d_iter || !d_iter->is_updated)
		return 0;

	if (gear < UFS_HS_G1 || gear > UFS_HS_GEAR_MAX)
		return -ERANGE;

	if (!params)
		return -ENOMEM;

	memcpy(&old_pwr_info, &hba->pwr_info, sizeof(struct ufs_pa_layer_attr));

	memcpy(params, &hba->tx_eq_params[gear - 1], sizeof(struct ufshcd_tx_eq_params));
	for (lane = 0; lane < pwr_mode->lane_rx; lane++) {
		params->device[lane].preshoot = d_iter->preshoot;
		params->device[lane].deemphasis = d_iter->deemphasis;
	}

	/* Use TX EQTR settings as Device's TX Equalization settings. */
	ret = ufshcd_apply_tx_eq_settings(hba, params, gear);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to apply TX EQ settings for HS-G%u: %d\n",
			__func__, gear, ret);
		return ret;
	}

	/* Force PMC to target HS Gear to use new TX Equalization settings. */
	ret = ufshcd_change_power_mode(hba, pwr_mode, UFSHCD_PMC_POLICY_FORCE);
	if (ret) {
		ufs_qcom_print_tx_eq_params(hba, params);
		dev_err(hba->dev, "%s: Failed to change power mode to HS-G%u, Rate-%s: %d\n",
			__func__, gear, ufs_hs_rate_to_str(rate), ret);
		return ret;
	}

	ret = ufs_qcom_host_rx_fom_hw_ver_7(hba, pwr_mode->lane_rx, gear, fom);
	if (ret) {
		ufs_qcom_print_tx_eq_params(hba, params);
		dev_err(hba->dev, "Failed to get SW FOM of TX (PreShoot: %u, DeEmphasis: %u): %d\n",
			d_iter->preshoot, d_iter->deemphasis, ret);
		return ret;
	}

	/* Populate calculated FOMs to d_iter */
	for (lane = 0; lane < pwr_mode->lane_rx; lane++)
		d_iter->fom[lane] = fom[lane];

	/* Restore Device's TX Equalization settings. */
	ret = ufshcd_apply_tx_eq_settings(hba, &hba->tx_eq_params[gear - 1], gear);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to apply TX EQ settings for HS-G%u: %d\n",
			__func__, gear, ret);
		return ret;
	}

	/* Restore Power Mode. */
	ret = ufshcd_change_power_mode(hba, &old_pwr_info, UFSHCD_PMC_POLICY_FORCE);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to retore power mode to HS-G%u: %d\n",
			__func__, old_pwr_info.gear_tx, ret);
		return ret;
	}

	/* Do a DME_PEER_GET to check whether the link is good or not. */
	return ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_CONNECTEDTXDATALANES), &val);
}

static int ufs_qcom_tx_eqtr_link_recovery(struct ufs_hba *hba,
					  struct ufs_pa_layer_attr *pwr_mode,
					  u32 eqtr_gear)
{
	struct ufshcd_tx_eqtr_record *eqtr_rec;
	struct ufshcd_tx_eq_params *params;
	u32 val, curr_ahit;
	int ret;

	if (eqtr_gear < UFS_HS_G1 || eqtr_gear > UFS_HS_GEAR_MAX)
		return -ERANGE;

	/* Cache the auto hibernate idle timer */
	curr_ahit = ufshcd_readl(hba, REG_AUTO_HIBERNATE_IDLE_TIMER);

	ret = ufs_qcom_link_recovery(hba);
	if (ret) {
		dev_err(hba->dev, "Failed to recover link: %d\n", ret);
		return ret;
	}

	/* Restore the auto hibernate idle timer */
	ufshcd_writel(hba, curr_ahit, REG_AUTO_HIBERNATE_IDLE_TIMER);

	params = &hba->tx_eq_params[eqtr_gear - 1];
	eqtr_rec = params->eqtr_record;
	if (eqtr_rec) {
		/* Restore the PA_TXADAPTLENGTH_EQTR */
		ret = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_TXADAPTLENGTH_EQTR),
				     eqtr_rec->saved_adapt_eqtr);
		if (ret) {
			dev_err(hba->dev, "Failed to recover PA_TXADAPTLENGTH_EQTR: %d\n",
				ret);
			return ret;
		}
	}

	/* Change to target Power Mode. */
	ret = ufshcd_change_power_mode(hba, pwr_mode, UFSHCD_PMC_POLICY_FORCE);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to retore power mode to HS-G%u: %d\n",
			__func__, pwr_mode->gear_tx, ret);
		return ret;
	}

	/* Do a DME_PEER_GET to check whether the link is good or not. */
	return ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_CONNECTEDTXDATALANES), &val);
}

static int ufs_qcom_get_rx_fom(struct ufs_hba *hba,
			       struct ufs_pa_layer_attr *pwr_mode,
			       struct tx_eqtr_iter *h_iter,
			       struct tx_eqtr_iter *d_iter)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr old_pwr_info;
	int ret, link_recover_retries = 0;
	u32 gear = pwr_mode->gear_tx;

	memcpy(&old_pwr_info, &hba->pwr_info, sizeof(struct ufs_pa_layer_attr));

	ret = ufs_qcom_refresh_device_fom(hba, pwr_mode);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to refresh device FOM: %d\n",
			__func__, ret);
		goto tx_eqtr_link_recovery;
	}

	ret = ufs_qcom_get_host_rx_fom_hw_ver_7(hba, pwr_mode, h_iter, d_iter);
	if (ret)
		dev_err(hba->dev, "%s: Failed to get Host (HW ver major %d, minor %d) RX FOM: %d\n",
			__func__, host->hw_ver.major, host->hw_ver.minor, ret);

tx_eqtr_link_recovery:
	while (ret && link_recover_retries++ < 3) {
		ret = ufs_qcom_tx_eqtr_link_recovery(hba, &old_pwr_info, gear);
		if (ret)
			dev_err(hba->dev, "%s: Failed to recover link: %d, retries: %d\n",
				__func__, ret, link_recover_retries);
	}

	return ret;
}

static int
ufs_qcom_apply_tx_eqtr_settings_hw_ver_7(struct ufs_hba *hba,
					 struct ufs_pa_layer_attr *pwr_mode,
					 struct tx_eqtr_iter *h_iter,
					 struct tx_eqtr_iter *d_iter)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 setting = 0;
	int lane;

	if (host->hw_ver.major != 0x7 || host->hw_ver.minor > 0x1)
		return 0;

	for (lane = 0; lane < pwr_mode->lane_tx; lane++) {
		setting |= TX_HS_PRESHOOT_BITS(lane, h_iter->preshoot);
		setting |= TX_HS_DEEMPHASIS_BITS(lane, h_iter->deemphasis);
	}

	return ufshcd_dme_set(hba, UIC_ARG_MIB(PA_TXEQG1SETTING), setting);
}

static int ufs_qcom_apply_tx_eqtr_settings(struct ufs_hba *hba,
					   struct ufs_pa_layer_attr *pwr_mode,
					   struct tx_eqtr_iter *h_iter,
					   struct tx_eqtr_iter *d_iter)
{
	return ufs_qcom_apply_tx_eqtr_settings_hw_ver_7(hba, pwr_mode, h_iter, d_iter);
}

static int
ufs_qcom_tx_eqtr_notify_hw_ver_7(struct ufs_hba *hba,
				 enum ufs_notify_change_status status,
				 struct ufs_pa_layer_attr *pwr_mode)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_pa_layer_attr pwr_mode_hs_g1 = {
		.gear_rx = UFS_HS_G1,
		.gear_tx = UFS_HS_G1,
		.lane_rx = pwr_mode->lane_rx,
		.lane_tx = pwr_mode->lane_tx,
		.pwr_rx = FAST_MODE,
		.pwr_tx = FAST_MODE,
		.hs_rate = pwr_mode->hs_rate,
	};
	u32 gear = pwr_mode->gear_tx;
	u32 rate = pwr_mode->hs_rate;
	int ret;

	if (host->hw_ver.major != 0x7 || host->hw_ver.minor > 0x1)
		return 0;

	if (status == PRE_CHANGE) {
		ret = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_TXEQG1SETTING),
				     &host->saved_tx_eq_g1_setting);
		if (ret)
			return ret;

		/* PMC to target HS Gear. */
		ret = ufshcd_change_power_mode(hba, pwr_mode,
					       UFSHCD_PMC_POLICY_DONT_FORCE);
		if (ret)
			dev_err(hba->dev, "%s: Failed to PMC to target HS-G%u, Rate-%s: %d\n",
				__func__, gear, ufs_hs_rate_to_str(rate), ret);
	} else {
		ret = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_TXEQG1SETTING),
				     host->saved_tx_eq_g1_setting);
		if (ret)
			return ret;

		/* PMC back to HS-G1. */
		ret = ufshcd_change_power_mode(hba, &pwr_mode_hs_g1,
					       UFSHCD_PMC_POLICY_DONT_FORCE);
		if (ret)
			dev_err(hba->dev, "%s: Failed to PMC to HS-G1, Rate-%s: %d\n",
				__func__, ufs_hs_rate_to_str(rate), ret);
	}

	return ret;
}

static int ufs_qcom_tx_eqtr_notify(struct ufs_hba *hba,
				   enum ufs_notify_change_status status,
				   struct ufs_pa_layer_attr *pwr_mode)
{
	int ret;
	u32 val;

	if (status == PRE_CHANGE) {
		ret = ufs_qcom_tx_eqtr_notify_hw_ver_7(hba, status, pwr_mode);
		if (ret)
			return ret;

		if (ufshcd_is_auto_hibern8_supported(hba)) {
			/* Stop AH8 idle timer */
			ufshcd_writel(hba, 0, REG_AUTO_HIBERNATE_IDLE_TIMER);
			/* Do a DME peer get to activate the link to be on the safe side */
			ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_CONNECTEDTXDATALANES), &val);
		}
	} else {
		/* Recover AH8 idle timer */
		if (ufshcd_is_auto_hibern8_supported(hba))
			ufshcd_writel(hba, hba->ahit, REG_AUTO_HIBERNATE_IDLE_TIMER);

		ret = ufs_qcom_tx_eqtr_notify_hw_ver_7(hba, status, pwr_mode);
		/* Do a DME_PEER_GET to check whether the link is good or not. */
		if (!ret)
			ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(PA_CONNECTEDTXDATALANES), &val);

		if (ret) {
			ret = ufs_qcom_link_recovery(hba);
			if (ret)
				dev_err(hba->dev, "%s: Failed to recover link: %d\n",
					__func__, ret);
		}
	}

	return ret;
}

/*
 * struct ufs_hba_qcom_vops - UFS QCOM specific variant operations
 *
 * The variant operations configure the necessary controller and PHY
 * handshake during initialization.
 */
static const struct ufs_hba_variant_ops ufs_hba_qcom_vops = {
	.name                   = "qcom",
	.init                   = ufs_qcom_init,
	.exit                   = ufs_qcom_exit,
	.get_ufs_hci_version	= ufs_qcom_get_ufs_hci_version,
	.set_dma_mask		= ufs_qcom_set_dma_mask,
	.clk_scale_notify	= ufs_qcom_clk_scale_notify,
	.event_notify           = ufs_qcom_event_notify,
	.setup_clocks           = ufs_qcom_setup_clocks,
	.hce_enable_notify      = ufs_qcom_hce_enable_notify,
	.link_startup_notify    = ufs_qcom_link_startup_notify,
	.negotiate_pwr_mode	= ufs_qcom_negotiate_pwr_mode,
	.pwr_change_notify	= ufs_qcom_pwr_change_notify,
	.hibern8_notify		= ufs_qcom_hibern8_notify,
	.apply_dev_quirks	= ufs_qcom_apply_dev_quirks,
	.suspend		= ufs_qcom_suspend,
	.resume			= ufs_qcom_resume,
	.dbg_register_dump	= ufs_qcom_dump_dbg_regs,
	.device_reset		= ufs_qcom_device_reset,
	.config_scaling_param   = ufs_qcom_config_scaling_param,
	.fixup_dev_quirks       = ufs_qcom_fixup_dev_quirks,
	.mcq_config_resource	= ufs_qcom_mcq_config_resource,
	.get_hba_mac		= ufs_qcom_get_hba_mac,
	.op_runtime_config	= ufs_qcom_op_runtime_config,
	.get_outstanding_cqs	= ufs_qcom_get_outstanding_cqs,
	.config_esi		= ufs_qcom_config_esi,
	.freq_to_gear_speed	= ufs_qcom_freq_to_gear_speed,
	.config_scsi_dev	= ufs_qcom_config_scsi_dev,
	.get_rx_fom		= ufs_qcom_get_rx_fom,
	.apply_tx_eqtr_settings	= ufs_qcom_apply_tx_eqtr_settings,
	.tx_eqtr_notify		= ufs_qcom_tx_eqtr_notify,
};

#define UFS_QCOM_UIC_CMD_TIMEOUT_MS		2000
#define UFS_QCOM_DEV_CMD_TIMEOUT_MS		2000
#define UFS_QCOM_DME_LINKSTARTUP_RETRIES	3
#define UFS_QCOM_FDEVICEINIT_COMPL_TIMEOUT	1500
#define UFS_QCOM_VERIFY_DEV_INIT_RETRIES	10
#define UFS_QCOM_QUERY_REQ_RETRIES		3
#define UFS_QCOM_MASK_QUERY_UPIU_FLAG_LOC	0xFF
#define UFS_QCOM_EH_IN_PROGRESS			BIT(0)

/**
 * ufs_qcom_print_overall_status - Dump high-level host/link/device state
 * @hba: per-adapter instance
 *
 * Emits state fields used by local recovery diagnostics, including current
 * power mode, saved error state, and UniPro PA error counters.
 */
static void ufs_qcom_print_overall_status(struct ufs_hba *hba)
{
	static const char * const names[] = {
		"INVALID MODE",
		"FAST MODE",
		"SLOW_MODE",
		"INVALID MODE",
		"FASTAUTO_MODE",
		"SLOWAUTO_MODE",
		"INVALID MODE",
	};

	dev_err(hba->dev, "UFS Host state=%d\n", hba->ufshcd_state);
	dev_err(hba->dev, "Device power mode=%d, UIC link state=%d\n",
		hba->curr_dev_pwr_mode, hba->uic_link_state);
	dev_err(hba->dev, "Current power mode [RX, TX]: gear=[%d, %d], lane[%d, %d], pwr[%s, %s], rate = %d\n",
		hba->pwr_info.gear_rx, hba->pwr_info.gear_tx,
		hba->pwr_info.lane_rx, hba->pwr_info.lane_tx,
		names[hba->pwr_info.pwr_rx],
		names[hba->pwr_info.pwr_tx],
		hba->pwr_info.hs_rate);
	dev_err(hba->dev, "saved_err=0x%x, saved_uic_err=0x%x\n",
		hba->saved_err, hba->saved_uic_err);
	dev_err(hba->dev, "hba->ahit=0x%x, AHIT reg=0x%x\n", hba->ahit,
		ufshcd_readl(hba, REG_AUTO_HIBERNATE_IDLE_TIMER));
	ufs_qcom_dump_pa_tfs_error_count(hba);
}

/*
 * Local link-recovery mirrors
 * ===========================
 * mirrors ufshcd.c ufshcd_link_recovery()
 *
 * Main behavioral difference vs the core call tree:
 * ufs_qcom_dev_man_lock() only takes hba->dev_cmd.lock (plus ufshcd_hold()).
 * It intentionally does not take hba->clk_scaling_lock read lock.
 *
 * Rationale: recovery can be invoked from paths that already hold
 * clk_scaling_lock for write (for example clock-scaling and TX-EQ retrain
 * flows). Taking a read lock here would deadlock in those contexts.
 *
 * Keep these local mirrors semantically aligned with the corresponding core
 * helpers as much as practical.
 */

/**
 * ufs_qcom_wait_for_register - Poll until masked register value matches
 * @hba: per-adapter instance
 * @reg: MMIO register offset
 * @mask: bit mask applied before comparison
 * @val: expected masked value
 * @interval_us: poll interval in microseconds
 * @timeout_ms: overall timeout in milliseconds
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_wait_for_register().
 *
 * Return: 0 on match, or -ETIMEDOUT if timeout expires.
 */
static int ufs_qcom_wait_for_register(struct ufs_hba *hba, u32 reg, u32 mask,
				      u32 val, unsigned long interval_us,
				      unsigned long timeout_ms)
{
	ktime_t timeout = ktime_add_ms(ktime_get(), timeout_ms);
	u32 reg_val;

	val &= mask;
	do {
		reg_val = ufshcd_readl(hba, reg);
		if ((reg_val & mask) == val)
			return 0;
		usleep_range(interval_us, interval_us + 50);
	} while (ktime_before(ktime_get(), timeout));

	return -ETIMEDOUT;
}

/**
 * ufs_qcom_set_eh_in_progress - Mark local recovery as in progress
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_set_eh_in_progress().
 */
static inline void ufs_qcom_set_eh_in_progress(struct ufs_hba *hba)
{
	hba->eh_flags |= UFS_QCOM_EH_IN_PROGRESS;
}

/**
 * ufs_qcom_clear_eh_in_progress - Clear local recovery-in-progress marker
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_clear_eh_in_progress().
 */
static inline void ufs_qcom_clear_eh_in_progress(struct ufs_hba *hba)
{
	hba->eh_flags &= ~UFS_QCOM_EH_IN_PROGRESS;
}

/**
 * ufs_qcom_send_uic_cmd - Send a UIC command through polled completion path
 * @hba: per-adapter instance
 * @uic_cmd: command payload and response argument storage
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_send_uic_cmd().
 *
 * Uses local register polling and temporarily masks UFS interrupts to avoid
 * racing with normal IRQ command completion handling.
 *
 * Return: 0 on success or a negative errno/UIC status on failure.
 */
static int ufs_qcom_send_uic_cmd(struct ufs_hba *hba, struct uic_command *uic_cmd)
{
	bool irq_was_enabled;
	int ret;

	ufshcd_hold(hba);
	mutex_lock(&hba->uic_cmd_mutex);

	irq_was_enabled = hba->is_irq_enabled;
	if (irq_was_enabled)
		ufshcd_disable_irq(hba);

	ret = ufs_qcom_wait_for_register(hba, REG_CONTROLLER_STATUS,
					 UIC_COMMAND_READY, UIC_COMMAND_READY,
					 500, UFS_QCOM_UIC_CMD_TIMEOUT_MS);
	if (ret) {
		dev_err(hba->dev, "%s: controller is not ready for UIC command\n",
			__func__);
		goto out;
	}

	/* Clear stale UIC command completion status before dispatch. */
	ufshcd_writel(hba, UIC_COMMAND_COMPL, REG_INTERRUPT_STATUS);

	ufshcd_writel(hba, uic_cmd->argument1, REG_UIC_COMMAND_ARG_1);
	ufshcd_writel(hba, uic_cmd->argument2, REG_UIC_COMMAND_ARG_2);
	ufshcd_writel(hba, uic_cmd->argument3, REG_UIC_COMMAND_ARG_3);
	ufshcd_writel(hba, uic_cmd->command & COMMAND_OPCODE_MASK,
		      REG_UIC_COMMAND);

	ret = ufs_qcom_wait_for_register(hba, REG_INTERRUPT_STATUS,
					 UIC_COMMAND_COMPL, UIC_COMMAND_COMPL,
					 500, UFS_QCOM_UIC_CMD_TIMEOUT_MS);
	if (ret) {
		dev_err(hba->dev,
			"%s: uic cmd 0x%x with arg3 0x%x completion timeout\n",
			__func__, uic_cmd->command, uic_cmd->argument3);
		goto out;
	}

	/* Ack UIC command completion. */
	ufshcd_writel(hba, UIC_COMMAND_COMPL, REG_INTERRUPT_STATUS);

	uic_cmd->argument2 = ufshcd_readl(hba, REG_UIC_COMMAND_ARG_2);
	uic_cmd->argument3 = ufshcd_readl(hba, REG_UIC_COMMAND_ARG_3);
	ret = uic_cmd->argument2 & MASK_UIC_COMMAND_RESULT;
	if (ret)
		dev_err(hba->dev,
			"%s: uic cmd 0x%x failed, arg2=0x%x arg3=0x%x ret=%d\n",
			__func__, uic_cmd->command, uic_cmd->argument2,
			uic_cmd->argument3, ret);

out:
	if (irq_was_enabled)
		ufshcd_enable_irq(hba);
	mutex_unlock(&hba->uic_cmd_mutex);
	ufshcd_release(hba);
	return ret;
}

/**
 * ufs_qcom_dme_link_startup - Issue DME_LINK_STARTUP through local UIC path
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_dme_link_startup().
 *
 * Return: 0 on success or a negative errno/UIC status on failure.
 */
static int ufs_qcom_dme_link_startup(struct ufs_hba *hba)
{
	struct uic_command uic_cmd = {
		.command = UIC_CMD_DME_LINK_STARTUP,
	};
	int ret;

	ret = ufs_qcom_send_uic_cmd(hba, &uic_cmd);
	if (ret)
		dev_err(hba->dev, "%s: dme-link-startup failed: %d\n",
			__func__, ret);

	return ret;
}

/**
 * ufs_qcom_dev_man_lock - Acquire local device-management serialization
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_dev_man_lock().
 *
 * This local mirror intentionally does not take hba->clk_scaling_lock.
 * Link-recovery paths may invoke it while already holding the write side
 * of that lock, so taking the core read lock would deadlock.
 */
static inline void ufs_qcom_dev_man_lock(struct ufs_hba *hba)
{
	ufshcd_hold(hba);
	mutex_lock(&hba->dev_cmd.lock);
}

/**
 * ufs_qcom_dev_man_unlock - Release local device-management serialization
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_dev_man_unlock().
 */
static inline void ufs_qcom_dev_man_unlock(struct ufs_hba *hba)
{
	mutex_unlock(&hba->dev_cmd.lock);
	ufshcd_release(hba);
}

/**
 * ufs_qcom_init_query - Initialize QUERY request/response wrappers
 * @hba: per-adapter instance
 * @request: output pointer for QUERY request object
 * @response: output pointer for QUERY response object
 * @opcode: query opcode
 * @idn: query identifier
 * @index: query index
 * @selector: query selector
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_init_query().
 */
static inline void ufs_qcom_init_query(struct ufs_hba *hba,
				       struct ufs_query_req **request,
				       struct ufs_query_res **response,
				       enum query_opcode opcode, u8 idn,
				       u8 index, u8 selector)
{
	*request = &hba->dev_cmd.query.request;
	*response = &hba->dev_cmd.query.response;
	memset(*request, 0, sizeof(struct ufs_query_req));
	memset(*response, 0, sizeof(struct ufs_query_res));
	(*request)->upiu_req.opcode = opcode;
	(*request)->upiu_req.idn = idn;
	(*request)->upiu_req.index = index;
	(*request)->upiu_req.selector = selector;
}

static inline enum upiu_response_transaction
ufs_qcom_get_req_rsp(struct utp_upiu_rsp *ucd_rsp_ptr)
{
	return ucd_rsp_ptr->header.transaction_code;
}

/**
 * ufs_qcom_copy_query_response - Copy Query response and descriptor payload
 * @hba: per-adapter instance
 * @lrbp: local reference block carrying response UPIU
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_copy_query_response().
 *
 * Handles READ_DESC payload copying into the caller-provided descriptor
 * buffer after validating the response data length.
 *
 * Return: 0 on success, negative errno on malformed response data.
 */
static int ufs_qcom_copy_query_response(struct ufs_hba *hba,
					struct ufshcd_lrb *lrbp)
{
	struct ufs_query_res *query_res = &hba->dev_cmd.query.response;

	memcpy(&query_res->upiu_res, &lrbp->ucd_rsp_ptr->qr, QUERY_OSF_SIZE);

	if (hba->dev_cmd.query.descriptor &&
	    lrbp->ucd_rsp_ptr->qr.opcode == UPIU_QUERY_OPCODE_READ_DESC) {
		u8 *descp = (u8 *)lrbp->ucd_rsp_ptr + GENERAL_UPIU_REQUEST_SIZE;
		u16 resp_len;
		u16 buf_len;

		resp_len = be16_to_cpu(lrbp->ucd_rsp_ptr->header.data_segment_length);
		buf_len = be16_to_cpu(hba->dev_cmd.query.request.upiu_req.length);
		if (likely(buf_len >= resp_len)) {
			memcpy(hba->dev_cmd.query.descriptor, descp, resp_len);
		} else {
			dev_warn(hba->dev,
				 "%s: rsp size %u is bigger than buffer size %u\n",
				 __func__, resp_len, buf_len);
			return -EINVAL;
		}
	}

	return 0;
}

/**
 * ufs_qcom_mcq_inc_sq_tail - Advance SQ tail pointer for local MCQ submit
 * @q: MCQ hardware queue
 *
 * Counterpart: common/drivers/ufs/core/ufshcd-priv.h::ufshcd_inc_sq_tail().
 */
static inline void ufs_qcom_mcq_inc_sq_tail(struct ufs_hw_queue *q)
{
	u32 val;

	q->sq_tail_slot++;
	if (q->sq_tail_slot == q->max_entries)
		q->sq_tail_slot = 0;
	val = q->sq_tail_slot * sizeof(struct utp_transfer_req_desc);
	writel(val, q->mcq_sq_tail);
}

/**
 * ufs_qcom_send_command - Submit a local device-management request
 * @hba: per-adapter instance
 * @task_tag: reserved dev-cmd task tag
 * @hwq: MCQ queue used for submission when MCQ is enabled
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_send_command().
 *
 * This local mirror is intentionally scoped to the device-management
 * command path used by local recovery and query helpers.
 *
 * Return: 0 on success or a negative errno value.
 */
static int ufs_qcom_send_command(struct ufs_hba *hba, unsigned int task_tag,
				 struct ufs_hw_queue *hwq)
{
	struct ufshcd_lrb *lrbp = &hba->lrb[task_tag];
	unsigned long flags;

	if (hba->mcq_enabled) {
		struct utp_transfer_req_desc *dest;

		if (!hwq)
			return -EINVAL;

		spin_lock(&hwq->sq_lock);
		dest = hwq->sqe_base_addr + hwq->sq_tail_slot;
		memcpy(dest, lrbp->utr_descriptor_ptr, sizeof(*dest));
		ufs_qcom_mcq_inc_sq_tail(hwq);
		spin_unlock(&hwq->sq_lock);
	} else {
		spin_lock_irqsave(&hba->outstanding_lock, flags);
		if (hba->vops && hba->vops->setup_xfer_req)
			hba->vops->setup_xfer_req(hba, lrbp->task_tag, false);
		__set_bit(lrbp->task_tag, &hba->outstanding_reqs);
		ufshcd_writel(hba, BIT(lrbp->task_tag),
			      REG_UTP_TRANSFER_REQ_DOOR_BELL);
		spin_unlock_irqrestore(&hba->outstanding_lock, flags);
	}

	return 0;
}

/**
 * ufs_qcom_prepare_req_desc_hdr - Initialize UTRD header for dev-cmd submit
 * @lrbp: local reference block for reserved dev-cmd slot
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_prepare_req_desc_hdr().
 */
static void ufs_qcom_prepare_req_desc_hdr(struct ufshcd_lrb *lrbp)
{
	struct utp_transfer_req_desc *req_desc = lrbp->utr_descriptor_ptr;
	struct request_desc_header *h = &req_desc->header;

	lrbp->command_type = UTP_CMD_TYPE_UFS_STORAGE;
	*h = (typeof(*h)){ };
	h->command_type = lrbp->command_type;
	h->data_direction = UTP_NO_DATA_TRANSFER;
	h->interrupt = 1;
	h->ocs = OCS_INVALID_COMMAND_STATUS;
	req_desc->prd_table_length = 0;
}

/**
 * ufs_qcom_setup_dev_cmd - Prepare reserved slot metadata for a dev command
 * @hba: per-adapter instance
 * @lrbp: local reference block for reserved dev-cmd slot
 * @cmd_type: command type to execute
 * @tag: task tag used by the reserved slot
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_setup_dev_cmd().
 */
static void ufs_qcom_setup_dev_cmd(struct ufs_hba *hba, struct ufshcd_lrb *lrbp,
				   enum dev_cmd_type cmd_type, int tag)
{
	memset(lrbp->ucd_req_ptr, 0, sizeof(*lrbp->ucd_req_ptr));
	lrbp->cmd = NULL;
	lrbp->task_tag = tag;
	lrbp->lun = 0;
	lrbp->intr_cmd = true;
	lrbp->req_abort_skip = false;
	hba->dev_cmd.type = cmd_type;
}

/**
 * ufs_qcom_compose_devman_upiu - Build Query/NOP UPIU for dev-cmd slot
 * @hba: per-adapter instance
 * @lrbp: local reference block for reserved dev-cmd slot
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_compose_devman_upiu().
 *
 * Return: 0 on success, or -EINVAL if the dev-cmd type is unsupported.
 */
static int ufs_qcom_compose_devman_upiu(struct ufs_hba *hba,
					struct ufshcd_lrb *lrbp)
{
	struct ufs_query *query = &hba->dev_cmd.query;
	struct utp_upiu_req *ucd_req_ptr = lrbp->ucd_req_ptr;
	u8 iid = !!(hba->android_quirks & UFSHCD_ANDROID_QUIRK_SET_IID_TO_ONE);
	u16 len = be16_to_cpu(query->request.upiu_req.length);

	ufs_qcom_prepare_req_desc_hdr(lrbp);

	if (hba->dev_cmd.type == DEV_CMD_TYPE_QUERY) {
		ucd_req_ptr->header = (struct utp_upiu_header){
			.transaction_code = UPIU_TRANSACTION_QUERY_REQ,
			.flags = UPIU_CMD_FLAGS_NONE,
			.lun = lrbp->lun,
			.task_tag = lrbp->task_tag,
			.iid = iid,
			.query_function = query->request.query_func,
			.data_segment_length =
				query->request.upiu_req.opcode ==
					UPIU_QUERY_OPCODE_WRITE_DESC ?
				cpu_to_be16(len) : 0,
		};
		memcpy(&ucd_req_ptr->qr, &query->request.upiu_req, QUERY_OSF_SIZE);
		if (query->request.upiu_req.opcode == UPIU_QUERY_OPCODE_WRITE_DESC)
			memcpy(ucd_req_ptr + 1, query->descriptor, len);
	} else if (hba->dev_cmd.type == DEV_CMD_TYPE_NOP) {
		memset(ucd_req_ptr, 0, sizeof(*ucd_req_ptr));
		ucd_req_ptr->header = (struct utp_upiu_header){
			.transaction_code = UPIU_TRANSACTION_NOP_OUT,
			.task_tag = lrbp->task_tag,
			.iid = iid,
		};
	} else {
		return -EINVAL;
	}

	memset(lrbp->ucd_rsp_ptr, 0, sizeof(struct utp_upiu_rsp));
	return 0;
}

/**
 * ufs_qcom_dev_cmd_completion - Validate and decode dev-cmd response UPIU
 * @hba: per-adapter instance
 * @lrbp: local reference block with completion data
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_dev_cmd_completion().
 *
 * Return: 0 on success, negative errno on response/transaction mismatch.
 */
static int ufs_qcom_dev_cmd_completion(struct ufs_hba *hba,
				       struct ufshcd_lrb *lrbp)
{
	enum upiu_response_transaction resp;
	int err = 0;

	hba->ufs_stats.last_hibern8_exit_tstamp = ktime_set(0, 0);
	resp = ufs_qcom_get_req_rsp(lrbp->ucd_rsp_ptr);

	switch (resp) {
	case UPIU_TRANSACTION_NOP_IN:
		if (hba->dev_cmd.type != DEV_CMD_TYPE_NOP) {
			err = -EINVAL;
			dev_err(hba->dev, "%s: unexpected response 0x%x\n",
				__func__, resp);
		}
		break;
	case UPIU_TRANSACTION_QUERY_RSP: {
		u8 response = lrbp->ucd_rsp_ptr->header.response;

		if (hba->dev_cmd.type != DEV_CMD_TYPE_QUERY) {
			err = -EINVAL;
			dev_err(hba->dev, "%s: unexpected response 0x%x\n",
				__func__, resp);
			break;
		}

		if (response == 0) {
			err = ufs_qcom_copy_query_response(hba, lrbp);
		} else {
			err = -EINVAL;
			dev_err(hba->dev, "%s: unexpected response in Query RSP: 0x%x\n",
				__func__, response);
		}
		break;
	}
	case UPIU_TRANSACTION_REJECT_UPIU:
		err = -EPERM;
		dev_err(hba->dev, "%s: Reject UPIU not fully implemented\n",
			__func__);
		break;
	case UPIU_TRANSACTION_RESPONSE:
		if (hba->dev_cmd.type != DEV_CMD_TYPE_RPMB) {
			err = -EINVAL;
			dev_err(hba->dev, "%s: unexpected response 0x%x\n",
				__func__, resp);
		}
		break;
	default:
		err = -EINVAL;
		dev_err(hba->dev, "%s: Invalid device management cmd response: 0x%x\n",
			__func__, resp);
		break;
	}

	WARN_ONCE(err > 0, "%s: Incorrect return value %d > 0\n", __func__, err);
	return err;
}

/**
 * ufs_qcom_issue_dev_cmd_locked - Submit dev-cmd and wait for completion
 * @hba: per-adapter instance
 * @cmd_type: request type for the reserved dev-cmd slot
 * @timeout_ms: completion timeout in milliseconds
 *
 * Counterpart sequence in common/drivers/ufs/core/ufshcd.c:
 * ufshcd_exec_dev_cmd(), ufshcd_issue_dev_cmd(),
 * ufshcd_wait_for_dev_cmd(), and ufshcd_dev_cmd_completion().
 *
 * The caller must hold hba->dev_cmd.lock.
 *
 * Return: 0 on success, negative errno, or OCS error code on failure.
 */
static int ufs_qcom_issue_dev_cmd_locked(struct ufs_hba *hba,
					 enum dev_cmd_type cmd_type,
					 int timeout_ms)
{
	struct ufshcd_lrb *lrbp = &hba->lrb[hba->nutrs - 1];
	unsigned long time_left;
	u32 ocs;
	int ret;

	lockdep_assert_held(&hba->dev_cmd.lock);

	ufs_qcom_setup_dev_cmd(hba, lrbp, cmd_type, hba->nutrs - 1);

	ret = ufs_qcom_compose_devman_upiu(hba, lrbp);
	if (ret)
		return ret;

	reinit_completion(&hba->dev_cmd.complete);

	ret = ufs_qcom_send_command(hba, lrbp->task_tag, hba->dev_cmd_queue);
	if (ret)
		return ret;

	time_left = wait_for_completion_timeout(&hba->dev_cmd.complete,
						msecs_to_jiffies(timeout_ms));
	if (!time_left) {
		dev_err(hba->dev, "%s: dev_cmd request timed out, tag %d\n",
			__func__, lrbp->task_tag);
		return -ETIMEDOUT;
	}

	ocs = lrbp->utr_descriptor_ptr->header.ocs & MASK_OCS;
	if (ocs != OCS_SUCCESS) {
		dev_err(hba->dev, "%s: dev cmd OCS error: 0x%x\n", __func__, ocs);
		return ocs;
	}

	return ufs_qcom_dev_cmd_completion(hba, lrbp);
}

/**
 * ufs_qcom_query_flag - Execute QUERY FLAG with local dev-cmd locking
 * @hba: per-adapter instance
 * @opcode: query opcode (read/set/clear/toggle flag)
 * @idn: flag identifier
 * @index: flag index used by the query request
 * @flag_res: output buffer for READ_FLAG result, unused for writes
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_query_flag().
 * Uses ufs_qcom_dev_man_lock() / ufs_qcom_dev_man_unlock() so it can be
 * safely called from local recovery paths that cannot use core locking.
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_query_flag(struct ufs_hba *hba, enum query_opcode opcode,
			       enum flag_idn idn, u8 index, bool *flag_res)
{
	struct ufs_query_req *request = NULL;
	struct ufs_query_res *response = NULL;
	int err, selector = 0;

	ufs_qcom_dev_man_lock(hba);

	ufs_qcom_init_query(hba, &request, &response, opcode, idn, index,
			    selector);

	switch (opcode) {
	case UPIU_QUERY_OPCODE_SET_FLAG:
	case UPIU_QUERY_OPCODE_CLEAR_FLAG:
	case UPIU_QUERY_OPCODE_TOGGLE_FLAG:
		request->query_func = UPIU_QUERY_FUNC_STANDARD_WRITE_REQUEST;
		break;
	case UPIU_QUERY_OPCODE_READ_FLAG:
		request->query_func = UPIU_QUERY_FUNC_STANDARD_READ_REQUEST;
		if (!flag_res) {
			err = -EINVAL;
			goto out_unlock;
		}
		break;
	default:
		err = -EINVAL;
		goto out_unlock;
	}

	err = ufs_qcom_issue_dev_cmd_locked(hba, DEV_CMD_TYPE_QUERY,
					    UFS_QCOM_DEV_CMD_TIMEOUT_MS);
	if (err) {
		dev_err(hba->dev,
			"%s: Sending flag query for idn %d failed, err = %d\n",
			__func__, idn, err);
		goto out_unlock;
	}

	if (flag_res)
		*flag_res = (be32_to_cpu(response->upiu_res.value) &
			     UFS_QCOM_MASK_QUERY_UPIU_FLAG_LOC) & 0x1;

out_unlock:
	ufs_qcom_dev_man_unlock(hba);
	return err;
}

/**
 * ufs_qcom_query_flag_retry - Retry wrapper around ufs_qcom_query_flag()
 * @hba: per-adapter instance
 * @opcode: query opcode
 * @idn: flag identifier
 * @index: flag index used by the query request
 * @flag_res: optional READ_FLAG output
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_query_flag_retry().
 *
 * Return: 0 on success or the last error returned by query execution.
 */
static int ufs_qcom_query_flag_retry(struct ufs_hba *hba,
				     enum query_opcode opcode,
				     enum flag_idn idn, u8 index, bool *flag_res)
{
	int ret;
	int retries;

	for (retries = 0; retries < UFS_QCOM_QUERY_REQ_RETRIES; retries++) {
		ret = ufs_qcom_query_flag(hba, opcode, idn, index, flag_res);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(hba->dev,
			"%s: opcode %d, idn %d, failed with error %d after %d retries\n",
			__func__, opcode, idn, ret, retries);

	return ret;
}

/**
 * ufs_qcom_query_attr - Execute QUERY ATTR with local dev-cmd locking
 * @hba: per-adapter instance
 * @opcode: query opcode (read/write attribute)
 * @idn: attribute identifier
 * @index: attribute index
 * @selector: attribute selector
 * @attr_val: value buffer used for both read and write
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_query_attr().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_query_attr(struct ufs_hba *hba, enum query_opcode opcode,
			       enum attr_idn idn, u8 index, u8 selector,
			       u32 *attr_val)
{
	struct ufs_query_req *request = NULL;
	struct ufs_query_res *response = NULL;
	int err;

	if (!attr_val)
		return -EINVAL;

	ufs_qcom_dev_man_lock(hba);

	ufs_qcom_init_query(hba, &request, &response, opcode, idn, index,
			    selector);

	switch (opcode) {
	case UPIU_QUERY_OPCODE_WRITE_ATTR:
		request->query_func = UPIU_QUERY_FUNC_STANDARD_WRITE_REQUEST;
		request->upiu_req.value = cpu_to_be32(*attr_val);
		break;
	case UPIU_QUERY_OPCODE_READ_ATTR:
		request->query_func = UPIU_QUERY_FUNC_STANDARD_READ_REQUEST;
		break;
	default:
		err = -EINVAL;
		goto out_unlock;
	}

	err = ufs_qcom_issue_dev_cmd_locked(hba, DEV_CMD_TYPE_QUERY,
					    UFS_QCOM_DEV_CMD_TIMEOUT_MS);
	if (err)
		goto out_unlock;

	*attr_val = be32_to_cpu(response->upiu_res.value);

out_unlock:
	ufs_qcom_dev_man_unlock(hba);
	return err;
}

/**
 * ufs_qcom_query_attr_retry - Retry wrapper around ufs_qcom_query_attr()
 * @hba: per-adapter instance
 * @opcode: query opcode
 * @idn: attribute identifier
 * @index: attribute index
 * @selector: attribute selector
 * @attr_val: value buffer used for both read and write
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_query_attr_retry().
 *
 * Return: 0 on success or the last error returned by query execution.
 */
static int ufs_qcom_query_attr_retry(struct ufs_hba *hba,
				     enum query_opcode opcode,
				     enum attr_idn idn, u8 index, u8 selector,
				     u32 *attr_val)
{
	int ret;
	int retries;

	for (retries = 0; retries < UFS_QCOM_QUERY_REQ_RETRIES; retries++) {
		ret = ufs_qcom_query_attr(hba, opcode, idn, index, selector,
					  attr_val);
		if (!ret)
			break;
	}

	return ret;
}

/**
 * ufs_qcom_query_descriptor - Execute QUERY DESC with local dev-cmd locking
 * @hba: per-adapter instance
 * @opcode: query opcode (read/write descriptor)
 * @idn: descriptor identifier
 * @index: descriptor index
 * @selector: descriptor selector
 * @desc_buf: descriptor data buffer
 * @buf_len: in/out buffer size and returned response size
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_query_descriptor().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_query_descriptor(struct ufs_hba *hba,
				     enum query_opcode opcode,
				     enum desc_idn idn, u8 index, u8 selector,
				     u8 *desc_buf, int *buf_len)
{
	struct ufs_query_req *request = NULL;
	struct ufs_query_res *response = NULL;
	int err;

	if (!desc_buf) {
		dev_err(hba->dev,
			"%s: descriptor buffer required for opcode 0x%x\n",
			__func__, opcode);
		return -EINVAL;
	}

	if (!buf_len || *buf_len < QUERY_DESC_MIN_SIZE ||
	    *buf_len > QUERY_DESC_MAX_SIZE) {
		dev_err(hba->dev,
			"%s: descriptor buffer size (%d) is out of range\n",
			__func__, buf_len ? *buf_len : -1);
		return -EINVAL;
	}

	ufs_qcom_dev_man_lock(hba);

	ufs_qcom_init_query(hba, &request, &response, opcode, idn, index,
			    selector);
	hba->dev_cmd.query.descriptor = desc_buf;
	request->upiu_req.length = cpu_to_be16(*buf_len);

	switch (opcode) {
	case UPIU_QUERY_OPCODE_WRITE_DESC:
		request->query_func = UPIU_QUERY_FUNC_STANDARD_WRITE_REQUEST;
		break;
	case UPIU_QUERY_OPCODE_READ_DESC:
		request->query_func = UPIU_QUERY_FUNC_STANDARD_READ_REQUEST;
		break;
	default:
		dev_err(hba->dev,
			"%s: expected query descriptor opcode but got = 0x%.2x\n",
			__func__, opcode);
		err = -EINVAL;
		goto out_unlock;
	}

	err = ufs_qcom_issue_dev_cmd_locked(hba, DEV_CMD_TYPE_QUERY,
					    UFS_QCOM_DEV_CMD_TIMEOUT_MS);
	if (err) {
		dev_err(hba->dev,
			"%s: opcode 0x%.2x for idn %d failed, index %d, err = %d\n",
			__func__, opcode, idn, index, err);
		goto out_unlock;
	}

	*buf_len = be16_to_cpu(response->upiu_res.length);

out_unlock:
	hba->dev_cmd.query.descriptor = NULL;
	ufs_qcom_dev_man_unlock(hba);
	return err;
}

/**
 * ufs_qcom_query_descriptor_retry - Retry wrapper for QUERY DESC requests
 * @hba: per-adapter instance
 * @opcode: query opcode
 * @idn: descriptor identifier
 * @index: descriptor index
 * @selector: descriptor selector
 * @desc_buf: descriptor data buffer
 * @buf_len: in/out buffer size and returned response size
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_query_descriptor_retry().
 *
 * Return: 0 on success or the last error returned by query execution.
 */
static int ufs_qcom_query_descriptor_retry(struct ufs_hba *hba,
					   enum query_opcode opcode,
					   enum desc_idn idn, u8 index,
					   u8 selector, u8 *desc_buf,
					   int *buf_len)
{
	int err;
	int retries;

	for (retries = UFS_QCOM_QUERY_REQ_RETRIES; retries > 0; retries--) {
		err = ufs_qcom_query_descriptor(hba, opcode, idn, index, selector,
						desc_buf, buf_len);
		if (!err || err == -EINVAL)
			break;
	}

	return err;
}

/**
 * ufs_qcom_read_desc_param - Read a descriptor or descriptor sub-field
 * @hba: per-adapter instance
 * @desc_id: descriptor identifier
 * @desc_index: descriptor index
 * @param_offset: offset inside descriptor payload
 * @param_read_buf: destination buffer
 * @param_size: number of bytes requested
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_read_desc_param().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_read_desc_param(struct ufs_hba *hba,
				    enum desc_idn desc_id, int desc_index,
				    u8 param_offset, u8 *param_read_buf,
				    u8 param_size)
{
	int ret;
	u8 *desc_buf;
	int buff_len = QUERY_DESC_MAX_SIZE;
	bool is_kmalloc = true;

	if (desc_id >= QUERY_DESC_IDN_MAX || !param_size)
		return -EINVAL;

	if (param_offset != 0 || param_size < buff_len) {
		desc_buf = kzalloc(buff_len, GFP_KERNEL);
		if (!desc_buf)
			return -ENOMEM;
	} else {
		desc_buf = param_read_buf;
		is_kmalloc = false;
	}

	ret = ufs_qcom_query_descriptor_retry(hba, UPIU_QUERY_OPCODE_READ_DESC,
					      desc_id, desc_index, 0,
					      desc_buf, &buff_len);
	if (ret) {
		dev_err(hba->dev,
			"%s: failed reading descriptor. desc_id %d, desc_index %d, param_offset %d, ret %d\n",
			__func__, desc_id, desc_index, param_offset, ret);
		goto out;
	}

	buff_len = desc_buf[QUERY_DESC_LENGTH_OFFSET];
	if (param_offset >= buff_len) {
		dev_err(hba->dev,
			"%s: invalid offset 0x%x in descriptor IDN 0x%x, length 0x%x\n",
			__func__, param_offset, desc_id, buff_len);
		ret = -EINVAL;
		goto out;
	}

	if (desc_buf[QUERY_DESC_DESC_TYPE_OFFSET] != desc_id) {
		dev_err(hba->dev, "%s: invalid desc_id %d in descriptor header\n",
			__func__, desc_buf[QUERY_DESC_DESC_TYPE_OFFSET]);
		ret = -EINVAL;
		goto out;
	}

	if (is_kmalloc) {
		if (param_offset >= buff_len)
			ret = -EINVAL;
		else
			memcpy(param_read_buf, &desc_buf[param_offset],
			       min_t(u32, param_size, buff_len - param_offset));
	}
out:
	if (is_kmalloc)
		kfree(desc_buf);
	return ret;
}

/**
 * ufs_qcom_verify_dev_init - Verify device readiness with NOP OUT
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_verify_dev_init().
 *
 * Uses the local device-management command path and retries NOP OUT
 * according to UFS_QCOM_VERIFY_DEV_INIT_RETRIES.
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_verify_dev_init(struct ufs_hba *hba)
{
	int err = 0;
	int retries;

	ufs_qcom_dev_man_lock(hba);
	for (retries = UFS_QCOM_VERIFY_DEV_INIT_RETRIES; retries > 0; retries--) {
		err = ufs_qcom_issue_dev_cmd_locked(hba, DEV_CMD_TYPE_NOP,
						    hba->nop_out_timeout);
		if (!err || err == -ETIMEDOUT)
			break;
		dev_dbg(hba->dev, "%s: error %d retrying\n", __func__, err);
	}
	ufs_qcom_dev_man_unlock(hba);

	if (err)
		dev_err(hba->dev, "%s: NOP OUT failed %d\n", __func__, err);
	return err;
}

/**
 * ufs_qcom_complete_dev_init - Complete fDeviceInit handshaking
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_complete_dev_init().
 *
 * Sets fDeviceInit and polls until the device clears it or the local
 * timeout expires.
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_complete_dev_init(struct ufs_hba *hba)
{
	bool flag_res = true;
	ktime_t timeout;
	int ret;

	ret = ufs_qcom_query_flag_retry(hba, UPIU_QUERY_OPCODE_SET_FLAG,
					QUERY_FLAG_IDN_FDEVICEINIT, 0, NULL);
	if (ret) {
		dev_err(hba->dev, "%s: setting fDeviceInit flag failed: %d\n",
			__func__, ret);
		return ret;
	}

	timeout = ktime_add_ms(ktime_get(), UFS_QCOM_FDEVICEINIT_COMPL_TIMEOUT);
	do {
		ret = ufs_qcom_query_flag(hba, UPIU_QUERY_OPCODE_READ_FLAG,
					  QUERY_FLAG_IDN_FDEVICEINIT, 0, &flag_res);
		if (!flag_res)
			break;
		usleep_range(500, 1000);
	} while (ktime_before(ktime_get(), timeout));

	if (ret) {
		dev_err(hba->dev, "%s: reading fDeviceInit flag failed: %d\n",
			__func__, ret);
	} else if (flag_res) {
		dev_err(hba->dev, "%s: fDeviceInit was not cleared by the device\n",
			__func__);
		ret = -EBUSY;
	}

	return ret;
}

static void ufs_qcom_clear_dbg_ufs_stats(struct ufs_hba *hba)
{
	hba->ufs_stats.hibern8_exit_cnt = 0;
	hba->ufs_stats.last_hibern8_exit_tstamp = ktime_set(0, 0);
	hba->req_abort_count = 0;
}

/**
 * ufs_qcom_init_pwr_info - Reset cached negotiated power-mode fields
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_init_pwr_info().
 *
 * Initializes link state to the same baseline used by core startup flow
 * before negotiated high-speed settings are restored.
 */
static void ufs_qcom_init_pwr_info(struct ufs_hba *hba)
{
	hba->pwr_info.gear_rx = UFS_PWM_G1;
	hba->pwr_info.gear_tx = UFS_PWM_G1;
	hba->pwr_info.lane_rx = UFS_LANE_1;
	hba->pwr_info.lane_tx = UFS_LANE_1;
	hba->pwr_info.pwr_rx = SLOWAUTO_MODE;
	hba->pwr_info.pwr_tx = SLOWAUTO_MODE;
	hba->pwr_info.hs_rate = 0;
}

/**
 * ufs_qcom_apply_valid_tx_eq_settings - Re-apply valid TX EQ settings
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufs-txeq.c::ufshcd_apply_valid_tx_eq_settings().
 */
static void ufs_qcom_apply_valid_tx_eq_settings(struct ufs_hba *hba)
{
	struct ufshcd_tx_eq_params *params;
	int gear, ret;

	if (!ufshcd_is_tx_eq_supported(hba))
		return;

	if (!hba->max_pwr_info.is_valid) {
		dev_err(hba->dev, "Max power info is invalid, skip applying TX EQ settings\n");
		return;
	}

	for (gear = UFS_HS_G1; gear <= UFS_HS_GEAR_MAX; gear++) {
		params = &hba->tx_eq_params[gear - 1];
		if (!params->is_valid)
			continue;

		ret = ufshcd_apply_tx_eq_settings(hba, params, gear);
		if (ret) {
			params->is_applied = false;
			dev_err(hba->dev,
				"Failed to apply TX EQ settings for HS-G%u: %d\n",
				gear, ret);
		} else {
			params->is_applied = true;
		}
	}
}

/**
 * ufs_qcom_link_startup - Run link startup with local retry handling
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c:: ufshcd_link_startup().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_link_startup(struct ufs_hba *hba)
{
	int ret;
	int retries = UFS_QCOM_DME_LINKSTARTUP_RETRIES;

	do {
		ret = ufs_qcom_link_startup_notify(hba, PRE_CHANGE);
		if (ret)
			return ret;

		ret = ufs_qcom_dme_link_startup(hba);
		if (!ret && !(ufshcd_readl(hba, REG_CONTROLLER_STATUS) & DEVICE_PRESENT)) {
			ret = -ENXIO;
			dev_err(hba->dev, "%s: Device not present\n", __func__);
		}

		/*
		 * Retry link startup after re-enabling HBA when startup fails.
		 * This mirrors the core ufshcd recovery behavior.
		 */
		if (ret && retries && ufshcd_hba_enable(hba)) {
			ufshcd_update_evt_hist(hba, UFS_EVT_LINK_STARTUP_FAIL,
					       (u32)ret);
			return ret;
		}
	} while (ret && retries--);

	if (ret) {
		ufshcd_update_evt_hist(hba, UFS_EVT_LINK_STARTUP_FAIL, (u32)ret);
		dev_err(hba->dev, "%s: link startup failed %d\n", __func__, ret);
		return ret;
	}

	ret = ufs_qcom_link_startup_notify(hba, POST_CHANGE);
	if (ret)
		return ret;

	/* Clear UECPA once due to LINERESET has happened during LINK_STARTUP. */
	ufshcd_readl(hba, REG_UIC_ERROR_CODE_PHY_ADAPTER_LAYER);

	return 0;
}

/**
 * ufs_qcom_config_mcq - Reconfigure MCQ resources after local re-init
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_config_mcq().
 */
static void ufs_qcom_config_mcq(struct ufs_hba *hba)
{
	int ret;

	ret = ufs_qcom_config_esi(hba);
	hba->mcq_esi_enabled = !ret;
	dev_info(hba->dev, "ESI %sconfigured\n", ret ? "is not " : "");

	ufshcd_mcq_make_queues_operational(hba);
	ufshcd_mcq_config_mac(hba, hba->nutrs);
	ufshcd_mcq_enable(hba);

	dev_info(hba->dev, "MCQ configured, nr_queues=%d, io_queues=%d, read_queue=%d, poll_queues=%d, queue_depth=%d\n",
		 hba->nr_hw_queues, hba->nr_queues[HCTX_TYPE_DEFAULT],
		 hba->nr_queues[HCTX_TYPE_READ], hba->nr_queues[HCTX_TYPE_POLL],
		 hba->nutrs);
}

/**
 * ufs_qcom_enable_auto_bkops - Enable BKOPS via QUERY FLAG
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_enable_auto_bkops().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_enable_auto_bkops(struct ufs_hba *hba)
{
	int err;

	if (hba->auto_bkops_enabled)
		return 0;

	err = ufs_qcom_query_flag_retry(hba, UPIU_QUERY_OPCODE_SET_FLAG,
					QUERY_FLAG_IDN_BKOPS_EN, 0, NULL);
	if (err) {
		dev_err(hba->dev, "%s: failed to enable bkops %d\n",
			__func__, err);
		return err;
	}

	hba->auto_bkops_enabled = true;
	return 0;
}

/**
 * ufs_qcom_disable_auto_bkops - Disable BKOPS via QUERY FLAG
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_disable_auto_bkops().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_disable_auto_bkops(struct ufs_hba *hba)
{
	int err;

	if (!hba->auto_bkops_enabled)
		return 0;

	err = ufs_qcom_query_flag_retry(hba, UPIU_QUERY_OPCODE_CLEAR_FLAG,
					QUERY_FLAG_IDN_BKOPS_EN, 0, NULL);
	if (err) {
		dev_err(hba->dev, "%s: failed to disable bkops %d\n",
			__func__, err);
		return err;
	}

	hba->auto_bkops_enabled = false;
	hba->urgent_bkops_lvl = BKOPS_STATUS_PERF_IMPACT;
	hba->is_urgent_bkops_lvl_checked = false;
	return 0;
}

/**
 * ufs_qcom_force_reset_auto_bkops - Rebuild BKOPS software state after reset
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_force_reset_auto_bkops().
 *
 * Reapplies policy based on
 * UFSHCD_CAP_KEEP_AUTO_BKOPS_ENABLED_EXCEPT_SUSPEND and synchronizes
 * urgent BKOPS bookkeeping.
 */
static void ufs_qcom_force_reset_auto_bkops(struct ufs_hba *hba)
{
	if (hba->caps & UFSHCD_CAP_KEEP_AUTO_BKOPS_ENABLED_EXCEPT_SUSPEND) {
		hba->auto_bkops_enabled = false;
		hba->ee_ctrl_mask |= MASK_EE_URGENT_BKOPS;
		ufs_qcom_enable_auto_bkops(hba);
	} else {
		hba->auto_bkops_enabled = true;
		hba->ee_ctrl_mask &= ~MASK_EE_URGENT_BKOPS;
		ufs_qcom_disable_auto_bkops(hba);
	}

	hba->urgent_bkops_lvl = BKOPS_STATUS_PERF_IMPACT;
	hba->is_urgent_bkops_lvl_checked = false;
}

static unsigned long ufs_qcom_ref_clk_freq_to_hz(u32 ref_clk_freq)
{
	switch (ref_clk_freq) {
	case REF_CLK_FREQ_19_2_MHZ:
		return 19200000;
	case REF_CLK_FREQ_26_MHZ:
		return 26000000;
	case REF_CLK_FREQ_38_4_MHZ:
		return 38400000;
	case REF_CLK_FREQ_52_MHZ:
		return 52000000;
	default:
		return 0;
	}
}

/**
 * ufs_qcom_set_dev_ref_clk - Program bRefClkFreq to the requested value
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_set_dev_ref_clk().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_set_dev_ref_clk(struct ufs_hba *hba)
{
	u32 freq = hba->dev_ref_clk_freq;
	unsigned long freq_hz;
	u32 ref_clk;
	int err;

	err = ufs_qcom_query_attr_retry(hba, UPIU_QUERY_OPCODE_READ_ATTR,
					QUERY_ATTR_IDN_REF_CLK_FREQ, 0, 0,
					&ref_clk);
	if (err) {
		dev_err(hba->dev, "failed reading bRefClkFreq. err = %d\n", err);
		return err;
	}

	if (ref_clk == freq)
		return 0;

	err = ufs_qcom_query_attr_retry(hba, UPIU_QUERY_OPCODE_WRITE_ATTR,
					QUERY_ATTR_IDN_REF_CLK_FREQ, 0, 0,
					&freq);
	if (err) {
		freq_hz = ufs_qcom_ref_clk_freq_to_hz(freq);
		if (freq_hz)
			dev_err(hba->dev, "bRefClkFreq setting to %lu Hz failed\n",
				freq_hz);
		else
			dev_err(hba->dev, "bRefClkFreq setting to enum %u failed\n",
				freq);
		return err;
	}

	freq_hz = ufs_qcom_ref_clk_freq_to_hz(freq);
	if (freq_hz)
		dev_dbg(hba->dev, "bRefClkFreq setting to %lu Hz succeeded\n",
			freq_hz);
	else
		dev_dbg(hba->dev, "bRefClkFreq setting to enum %u succeeded\n",
			freq);

	return 0;
}

/**
 * ufs_qcom_get_max_icc_level - Find highest supported ICC level for a rail
 * @sup_curr_uA: rail current capability in microamps
 * @start_scan: highest level index to consider
 * @buff: pointer to descriptor ICC table for a rail
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_get_max_icc_level().
 *
 * Return: selected ICC level index.
 */
static u32 ufs_qcom_get_max_icc_level(int sup_curr_uA, u32 start_scan,
				      const char *buff)
{
	int i;
	int curr_uA;
	u16 data;
	u16 unit;

	for (i = start_scan; i >= 0; i--) {
		data = get_unaligned_be16(&buff[2 * i]);
		unit = (data & ATTR_ICC_LVL_UNIT_MASK) >>
			ATTR_ICC_LVL_UNIT_OFFSET;
		curr_uA = data & ATTR_ICC_LVL_VALUE_MASK;
		switch (unit) {
		case UFSHCD_NANO_AMP:
			curr_uA = curr_uA / 1000;
			break;
		case UFSHCD_MILI_AMP:
			curr_uA = curr_uA * 1000;
			break;
		case UFSHCD_AMP:
			curr_uA = curr_uA * 1000 * 1000;
			break;
		case UFSHCD_MICRO_AMP:
		default:
			break;
		}
		if (sup_curr_uA >= curr_uA)
			break;
	}
	if (i < 0) {
		i = 0;
		pr_err("%s: Couldn't find valid icc_level = %d\n",
		       __func__, i);
	}

	return (u32)i;
}

/**
 * ufs_qcom_find_max_sup_active_icc_level - Compute common active ICC level
 * @hba: per-adapter instance
 * @desc_buf: power descriptor payload
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_find_max_sup_active_icc_level().
 *
 * Return: ICC level index supported by all relevant rails.
 */
static u32 ufs_qcom_find_max_sup_active_icc_level(struct ufs_hba *hba,
						  const u8 *desc_buf)
{
	u32 icc_level = 0;

	if (!hba->vreg_info.vcc || !hba->vreg_info.vccq ||
	    !hba->vreg_info.vccq2) {
		/*
		 * Using dev_dbg to avoid messages during runtime PM to avoid
		 * never-ending cycles of messages written back to storage by
		 * user space causing runtime resume, causing more messages and
		 * so on.
		 */
		dev_dbg(hba->dev,
			"%s: Regulator capability was not set, actvIccLevel=%u",
			__func__, icc_level);
		return icc_level;
	}

	if (hba->vreg_info.vcc->max_uA)
		icc_level = ufs_qcom_get_max_icc_level(
				hba->vreg_info.vcc->max_uA,
				POWER_DESC_MAX_ACTV_ICC_LVLS - 1,
				&desc_buf[PWR_DESC_ACTIVE_LVLS_VCC_0]);

	if (hba->vreg_info.vccq->max_uA)
		icc_level = ufs_qcom_get_max_icc_level(
				hba->vreg_info.vccq->max_uA,
				icc_level,
				&desc_buf[PWR_DESC_ACTIVE_LVLS_VCCQ_0]);

	if (hba->vreg_info.vccq2->max_uA)
		icc_level = ufs_qcom_get_max_icc_level(
				hba->vreg_info.vccq2->max_uA,
				icc_level,
				&desc_buf[PWR_DESC_ACTIVE_LVLS_VCCQ2_0]);

	return icc_level;
}

/**
 * ufs_qcom_set_active_icc_lvl - Program bActiveICCLevel after reset
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_set_active_icc_lvl().
 */
static void ufs_qcom_set_active_icc_lvl(struct ufs_hba *hba)
{
	int ret;
	u8 *desc_buf;
	u32 icc_level;

	desc_buf = kzalloc(QUERY_DESC_MAX_SIZE, GFP_KERNEL);
	if (!desc_buf)
		return;

	ret = ufs_qcom_read_desc_param(hba, QUERY_DESC_IDN_POWER, 0, 0,
				       desc_buf, QUERY_DESC_MAX_SIZE);
	if (ret) {
		dev_err(hba->dev,
			"%s: Failed reading power descriptor ret = %d\n",
			__func__, ret);
		goto out;
	}

	icc_level = ufs_qcom_find_max_sup_active_icc_level(hba, desc_buf);
	dev_dbg(hba->dev, "%s: setting icc_level 0x%x\n", __func__, icc_level);

	ret = ufs_qcom_query_attr_retry(hba, UPIU_QUERY_OPCODE_WRITE_ATTR,
					QUERY_ATTR_IDN_ACTIVE_ICC_LVL, 0, 0,
					&icc_level);
	if (ret)
		dev_err(hba->dev,
			"%s: Failed configuring bActiveICCLevel = %u ret = %d\n",
			__func__, icc_level, ret);

out:
	kfree(desc_buf);
}

/**
 * ufs_qcom_is_wb_buf_flush_allowed - Check if manual WB flush is permitted
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_is_wb_buf_flush_allowed().
 *
 * Kept local to avoid dependency on private ufshcd-priv.h.
 *
 * Return: true if WB flush can be toggled, false otherwise.
 */
static inline bool ufs_qcom_is_wb_buf_flush_allowed(struct ufs_hba *hba)
{
	return ufshcd_is_wb_allowed(hba) &&
		!(hba->quirks & UFSHCI_QUIRK_SKIP_MANUAL_WB_FLUSH_CTRL);
}

/**
 * __ufs_qcom_wb_toggle - Send WB flag operation for a selected flag IDN
 * @hba: per-adapter instance
 * @set: true to send SET_FLAG, false to send CLEAR_FLAG
 * @idn: WB-related flag to toggle
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::__ufshcd_wb_toggle().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int __ufs_qcom_wb_toggle(struct ufs_hba *hba, bool set,
				enum flag_idn idn)
{
	u8 index;
	enum query_opcode opcode = set ? UPIU_QUERY_OPCODE_SET_FLAG :
					   UPIU_QUERY_OPCODE_CLEAR_FLAG;

	index = ufshcd_wb_get_query_index(hba);
	return ufs_qcom_query_flag_retry(hba, opcode, idn, index, NULL);
}

/**
 * ufs_qcom_wb_toggle - Enable or disable Write Booster
 * @hba: per-adapter instance
 * @enable: requested WB state
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_wb_toggle().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_wb_toggle(struct ufs_hba *hba, bool enable)
{
	int ret;

	if (!ufshcd_is_wb_allowed(hba) ||
	    hba->dev_info.wb_enabled == enable)
		return 0;

	ret = __ufs_qcom_wb_toggle(hba, enable, QUERY_FLAG_IDN_WB_EN);
	if (ret) {
		dev_err(hba->dev, "%s: Write Booster %s failed %d\n",
			__func__, enable ? "enabling" : "disabling", ret);
		return ret;
	}

	hba->dev_info.wb_enabled = enable;
	dev_dbg(hba->dev, "%s: Write Booster %s\n",
		__func__, enable ? "enabled" : "disabled");

	return ret;
}

/**
 * ufs_qcom_wb_toggle_buf_flush_during_h8 - Toggle WB flush in Hibern8
 * @hba: per-adapter instance
 * @enable: requested WB flush-during-hibern8 state
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_wb_toggle_buf_flush_during_h8().
 */
static void ufs_qcom_wb_toggle_buf_flush_during_h8(struct ufs_hba *hba,
						   bool enable)
{
	int ret;

	ret = __ufs_qcom_wb_toggle(hba, enable,
				   QUERY_FLAG_IDN_WB_BUFF_FLUSH_DURING_HIBERN8);
	if (ret) {
		dev_err(hba->dev, "%s: WB-Buf Flush during H8 %s failed %d\n",
			__func__, enable ? "enabling" : "disabling", ret);
		return;
	}
	dev_dbg(hba->dev, "%s: WB-Buf Flush during H8 %s\n",
		__func__, enable ? "enabled" : "disabled");
}

/**
 * ufs_qcom_wb_toggle_buf_flush - Toggle manual WB buffer flush
 * @hba: per-adapter instance
 * @enable: requested WB buffer flush state
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_wb_toggle_buf_flush().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_wb_toggle_buf_flush(struct ufs_hba *hba, bool enable)
{
	int ret;

	if (!ufshcd_is_wb_allowed(hba) ||
	    hba->dev_info.wb_buf_flush_enabled == enable)
		return 0;

	ret = __ufs_qcom_wb_toggle(hba, enable, QUERY_FLAG_IDN_WB_BUFF_FLUSH_EN);
	if (ret) {
		dev_err(hba->dev, "%s: WB-Buf Flush %s failed %d\n",
			__func__, enable ? "enabling" : "disabling", ret);
		return ret;
	}

	hba->dev_info.wb_buf_flush_enabled = enable;
	dev_dbg(hba->dev, "%s: WB-Buf Flush %s\n",
		__func__, enable ? "enabled" : "disabled");

	return ret;
}

/**
 * ufs_qcom_configure_wb - Restore WB configuration after local recovery
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_configure_wb().
 */
static void ufs_qcom_configure_wb(struct ufs_hba *hba)
{
	if (!ufshcd_is_wb_allowed(hba))
		return;

	ufs_qcom_wb_toggle(hba, true);
	ufs_qcom_wb_toggle_buf_flush_during_h8(hba, true);

	if (ufs_qcom_is_wb_buf_flush_allowed(hba))
		ufs_qcom_wb_toggle_buf_flush(hba, true);
}

/**
 * __ufs_qcom_write_ee_control - Write EE control mask through QUERY ATTR
 * @hba: per-adapter instance
 * @ee_ctrl_mask: exception-event control mask to program
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::__ufshcd_write_ee_control().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int __ufs_qcom_write_ee_control(struct ufs_hba *hba, u32 ee_ctrl_mask)
{
	return ufs_qcom_query_attr_retry(hba, UPIU_QUERY_OPCODE_WRITE_ATTR,
					 QUERY_ATTR_IDN_EE_CONTROL, 0, 0,
					 &ee_ctrl_mask);
}

/**
 * ufs_qcom_write_ee_control - Write host EE control with serialization
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_write_ee_control().
 *
 * Return: 0 on success or negative errno on failure.
 */
static int ufs_qcom_write_ee_control(struct ufs_hba *hba)
{
	int err;

	mutex_lock(&hba->ee_ctrl_mutex);
	err = __ufs_qcom_write_ee_control(hba, hba->ee_ctrl_mask);
	mutex_unlock(&hba->ee_ctrl_mutex);
	if (err)
		dev_err(hba->dev, "%s: failed to write ee control %d\n",
			__func__, err);
	return err;
}

/**
 * ufs_qcom_configure_auto_hibern8 - Restore auto-hibern8 idle timer
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_configure_auto_hibern8().
 */
static void ufs_qcom_configure_auto_hibern8(struct ufs_hba *hba)
{
	if (!ufshcd_is_auto_hibern8_supported(hba))
		return;

	ufshcd_writel(hba, hba->ahit, REG_AUTO_HIBERNATE_IDLE_TIMER);
}

/**
 * ufs_qcom_quirk_override_pa_h8time - Extend PA_HIBERN8TIME for quirked devices
 * @hba: per-adapter instance
 *
 * Counterpart:
 * common/drivers/ufs/core/ufshcd.c::ufshcd_quirk_override_pa_h8time().
 */
static void ufs_qcom_quirk_override_pa_h8time(struct ufs_hba *hba)
{
	u32 pa_h8time;
	int ret;

	ret = ufshcd_dme_get(hba, UIC_ARG_MIB(PA_HIBERN8TIME), &pa_h8time);
	if (ret) {
		dev_err(hba->dev, "Failed to get PA_HIBERN8TIME: %d\n", ret);
		return;
	}

	/* Increment by 1 to increase hibernation time by 100 µs */
	ret = ufshcd_dme_set(hba, UIC_ARG_MIB(PA_HIBERN8TIME), pa_h8time + 1);
	if (ret)
		dev_err(hba->dev, "Failed updating PA_HIBERN8TIME: %d\n", ret);
}

/**
 * ufs_qcom_tune_unipro_params - Restore post-link-startup UniPro tuning state
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_tune_unipro_params().
 */
static void ufs_qcom_tune_unipro_params(struct ufs_hba *hba)
{
	ufs_qcom_apply_dev_quirks(hba);

	if (hba->dev_quirks & UFS_DEVICE_QUIRK_PA_TACTIVATE)
		/* set 1ms timeout for PA_TACTIVATE */
		ufshcd_dme_set(hba, UIC_ARG_MIB(PA_TACTIVATE), 10);

	if (hba->dev_quirks & UFS_DEVICE_QUIRK_PA_HIBER8TIME)
		ufs_qcom_quirk_override_pa_h8time(hba);

	ufs_qcom_apply_valid_tx_eq_settings(hba);
}

/**
 * ufs_qcom_ufs_system_init - Rebuild UFS runtime state after local reset
 * @hba: per-adapter instance
 *
 * Counterpart flow in common/drivers/ufs/core/ufshcd.c:
 * reset-and-restore path used by ufshcd_link_recovery().
 *
 * Re-runs link startup, makes the HBA operational, completes
 * fDeviceInit, restores UniPro tuning and runtime software state
 * (BKOPS, ref-clk, ICC level, WB, EE control, auto-hibern8).
 *
 * Return: 0 on success or a negative errno on the first failed step.
 */
static int ufs_qcom_ufs_system_init(struct ufs_hba *hba)
{
	int ret;

	ret = ufs_qcom_link_startup(hba);
	if (ret)
		return ret;

	ufs_qcom_init_pwr_info(hba);

	ret = ufshcd_make_hba_operational(hba);
	if (ret)
		return ret;

	ufshcd_set_link_active(hba);

	if (hba->mcq_enabled)
		ufs_qcom_config_mcq(hba);

	ret = ufs_qcom_verify_dev_init(hba);
	if (ret)
		return ret;

	ret = ufs_qcom_complete_dev_init(hba);
	if (ret)
		return ret;

	/* Debug counters initialization */
	ufs_qcom_clear_dbg_ufs_stats(hba);

	/* UFS device is active now after link re-initialization. */
	ufshcd_set_ufs_dev_active(hba);

	ufs_qcom_tune_unipro_params(hba);

	/* Indicate that DME QoS Monitor has been reset. */
	atomic_set(&hba->dme_qos_notification, 0x1);
	if (hba->dme_qos_sysfs_handle)
		sysfs_notify_dirent(hba->dme_qos_sysfs_handle);

	/* Keep BKOPS software state in sync after device reset. */
	ufs_qcom_force_reset_auto_bkops(hba);

	/*
	 * Set the right value to bRefClkFreq before attempting to
	 * switch to HS gears.
	 */
	if (hba->dev_ref_clk_freq != REF_CLK_FREQ_INVAL)
		ufs_qcom_set_dev_ref_clk(hba);

	ufs_qcom_set_active_icc_lvl(hba);

	/* Enable UFS Write Booster if supported */
	ufs_qcom_configure_wb(hba);

	if (hba->ee_usr_mask)
		ufs_qcom_write_ee_control(hba);

	ufs_qcom_configure_auto_hibern8(hba);

	return 0;
}

/**
 * ufs_qcom_link_recovery - Perform variant-local UFS link recovery
 * @hba: per-adapter instance
 *
 * Counterpart: common/drivers/ufs/core/ufshcd.c::ufshcd_link_recovery().
 *
 * This sequence keeps behavior aligned with the core recovery flow but
 * avoids the core dev-man locking model that can deadlock when recovery
 * is triggered from paths already holding clk_scaling_lock for write.
 *
 * Return: 0 on success or a negative errno on recovery failure.
 */
static int ufs_qcom_link_recovery(struct ufs_hba *hba)
{
	unsigned long flags;
	int ret;

	dev_err(hba->dev, ">>>>>> Qcom UFS Link recovery <<<<<<\n");

	ufs_qcom_print_overall_status(hba);

	spin_lock_irqsave(hba->host->host_lock, flags);
	hba->saved_err = 0;
	hba->saved_uic_err = 0;
	hba->ufshcd_state = UFSHCD_STATE_RESET;
	ufs_qcom_set_eh_in_progress(hba);
	spin_unlock_irqrestore(hba->host->host_lock, flags);

	/* Hard reset attached device + host/PHY. */
	ret = ufs_qcom_device_reset(hba);
	if (ret && ret != -EOPNOTSUPP)
		dev_warn(hba->dev, "%s: device reset returned %d\n",
			 __func__, ret);
	ufshcd_update_evt_hist(hba, UFS_EVT_DEV_RESET, ret);

	ufshcd_hba_stop(hba);

	ret = ufshcd_hba_enable(hba);
	if (!ret)
		ret = ufs_qcom_ufs_system_init(hba);

	spin_lock_irqsave(hba->host->host_lock, flags);
	if (ret)
		hba->ufshcd_state = UFSHCD_STATE_ERROR;
	else if (hba->ufshcd_state == UFSHCD_STATE_RESET)
		hba->ufshcd_state = UFSHCD_STATE_OPERATIONAL;
	ufs_qcom_clear_eh_in_progress(hba);
	spin_unlock_irqrestore(hba->host->host_lock, flags);

	ufshcd_update_evt_hist(hba, UFS_EVT_HOST_RESET, (u32)ret);

	if (ret)
		dev_err(hba->dev, "UFS Link recovery fails: %d\n", ret);
	else
		dev_err(hba->dev, "UFS Link recovery succeeds.\n");

	ufs_qcom_print_overall_status(hba);

	dev_err(hba->dev, "<<<<<< Qcom UFS Link recovery >>>>>>\n");

	return ret;
}

/**
 * QCOM specific sysfs group and nodes
 */
static int ufs_qcom_create_tx_eq_sysfs(struct ufs_hba *hba);
static void ufs_qcom_remove_tx_eq_sysfs(struct ufs_qcom_host *host);

static ssize_t err_state_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%d\n", !!host->err_occurred);
}

static DEVICE_ATTR_RO(err_state);

static ssize_t power_mode_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	static const char * const names[] = {
		"INVALID MODE",
		"FAST MODE",
		"SLOW MODE",
		"INVALID MODE",
		"FASTAUTO MODE",
		"SLOWAUTO MODE",
		"INVALID MODE",
	};

	/* Print current power info */
	return scnprintf(buf, PAGE_SIZE,
		"[Rx,Tx]: Gear[%d,%d], Lane[%d,%d], PWR[%s,%s], Rate-%c\n",
		hba->pwr_info.gear_rx, hba->pwr_info.gear_tx,
		hba->pwr_info.lane_rx, hba->pwr_info.lane_tx,
		names[hba->pwr_info.pwr_rx],
		names[hba->pwr_info.pwr_tx],
		hba->pwr_info.hs_rate == PA_HS_MODE_B ? 'B' : 'A');
}

static DEVICE_ATTR_RO(power_mode);

static ssize_t bus_speed_mode_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%d\n",
			 !!atomic_read(&host->scale_up));
}

static DEVICE_ATTR_RO(bus_speed_mode);

static ssize_t clk_status_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%d\n",
			 !!atomic_read(&host->clks_on));
}

static DEVICE_ATTR_RO(clk_status);

static unsigned int ufs_qcom_gec(struct ufs_hba *hba, u32 id,
				 char *err_name)
{
	unsigned long flags;
	int i, cnt_err = 0;
	struct ufs_event_hist *e;

	if (id >= UFS_EVT_CNT)
		return -EINVAL;

	e = &hba->ufs_stats.event[id];

	spin_lock_irqsave(hba->host->host_lock, flags);
	for (i = 0; i < UFS_EVENT_HIST_LENGTH; i++) {
		int p = (i + e->pos) % UFS_EVENT_HIST_LENGTH;

		if (e->tstamp[p] == 0)
			continue;
		dev_err(hba->dev, "%s[%d] = 0x%x at %lld us\n", err_name, p,
			e->val[p], ktime_to_us(e->tstamp[p]));

		++cnt_err;
	}

	spin_unlock_irqrestore(hba->host->host_lock, flags);
	return cnt_err;
}

static ssize_t err_count_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE,
			 "%s: %d\n%s: %d\n%s: %d\n%s: %d\n",
			 "pa_err_cnt_total",
			 ufs_qcom_gec(hba, UFS_EVT_PA_ERR,
				      "pa_err_cnt_total"),
			 "dl_err_cnt_total",
			 ufs_qcom_gec(hba, UFS_EVT_DL_ERR,
				      "dl_err_cnt_total"),
			 "dme_err_cnt",
			 ufs_qcom_gec(hba, UFS_EVT_DME_ERR,
				      "dme_err_cnt"),
			 "req_abort_cnt",
			  hba->req_abort_count);

}

static DEVICE_ATTR_RO(err_count);

static ssize_t dbg_state_store(struct device *dev,
			struct device_attribute *attr,
			const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	bool v;

	if (!capable(CAP_SYS_ADMIN))
		return -EACCES;

	if (kstrtobool(buf, &v))
		return -EINVAL;

	host->dbg_en = v;

	return count;
}

static ssize_t dbg_state_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

#if defined(CONFIG_UFS_DBG)
	host->dbg_en = true;
#endif

	return scnprintf(buf, PAGE_SIZE, "%d\n", host->dbg_en);
}


static DEVICE_ATTR_RW(dbg_state);

static ssize_t crash_on_err_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%d\n", !!host->crash_on_err);
}

static ssize_t crash_on_err_store(struct device *dev,
			struct device_attribute *attr,
			const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	bool v;

	if (!capable(CAP_SYS_ADMIN))
		return -EACCES;

	if (kstrtobool(buf, &v))
		return -EINVAL;

	host->crash_on_err = v;

	return count;
}


static DEVICE_ATTR_RW(crash_on_err);

static ssize_t hibern8_count_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	u32 hw_h8_enter;
	u32 sw_h8_enter;
	u32 sw_hw_h8_enter;
	u32 hw_h8_exit;
	u32	sw_h8_exit;
	struct ufs_hba *hba = dev_get_drvdata(dev);

	pm_runtime_get_sync(hba->dev);
	ufshcd_hold(hba);
	hw_h8_enter = ufshcd_readl(hba, REG_UFS_HW_H8_ENTER_CNT);
	sw_h8_enter = ufshcd_readl(hba, REG_UFS_SW_H8_ENTER_CNT);
	sw_hw_h8_enter = ufshcd_readl(hba, REG_UFS_SW_AFTER_HW_H8_ENTER_CNT);
	hw_h8_exit = ufshcd_readl(hba, REG_UFS_HW_H8_EXIT_CNT);
	sw_h8_exit = ufshcd_readl(hba, REG_UFS_SW_H8_EXIT_CNT);
	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return scnprintf(buf, PAGE_SIZE,
			 "%s: %d\n%s: %d\n%s: %d\n%s: %d\n%s: %d\n",
			 "hw_h8_enter", hw_h8_enter,
			 "sw_h8_enter", sw_h8_enter,
			 "sw_after_hw_h8_enter", sw_hw_h8_enter,
			 "hw_h8_exit", hw_h8_exit,
			 "sw_h8_exit", sw_h8_exit);
}

static DEVICE_ATTR_RO(hibern8_count);

static ssize_t ber_th_exceeded_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%d\n", host->ber_th_exceeded);
}

static DEVICE_ATTR_RO(ber_th_exceeded);

static ssize_t irq_affinity_support_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	bool value;

	if (!capable(CAP_SYS_ADMIN))
		return -EACCES;

	if (kstrtobool(buf, &value))
		return -EINVAL;

	/* if current irq_affinity_support is same as requested one, don't proceed */
	if (value == host->irq_affinity_support)
		goto out;

	/* if perf-mask is not set, don't proceed */
	if (!host->perf_mask.bits[0])
		goto out;

	if (ufs_qcom_partial_cpu_found(host) && !host->is_qultivate_support)
		goto out;

	host->irq_affinity_support = !!value;
	/* Reset cpu affinity accordingly */
	if (host->irq_affinity_support)
		ufs_qcom_set_affinity_hint(hba, true);
	else
		ufs_qcom_set_affinity_hint(hba, false);

	return count;

out:
	return -EINVAL;
}

static ssize_t irq_affinity_support_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%d\n", !!host->irq_affinity_support);
}

static DEVICE_ATTR_RW(irq_affinity_support);

static ssize_t boost_min_threshold_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret) {
		dev_err(hba->dev, "boost min thres load failed\n");
		return -EINVAL;
	}

	if (val >= host->max_boost_thres)
		return -EINVAL;

	host->min_boost_thres = val;
	return count;
}

static ssize_t boost_min_threshold_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%u\n", host->min_boost_thres);
}

static DEVICE_ATTR_RW(boost_min_threshold);

static ssize_t boost_max_threshold_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	u32 val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret) {
		dev_err(hba->dev, "boost max thres load failed\n");
		return -EINVAL;
	}

	if (val <= host->min_boost_thres)
		return -EINVAL;

	host->max_boost_thres = val;
	return count;
}

static ssize_t boost_max_threshold_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%u\n", host->max_boost_thres);
}

static DEVICE_ATTR_RW(boost_max_threshold);

static ssize_t boost_monitor_timer_ms_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	int ret;
	u32 val;

	ret = kstrtouint(buf, 0, &val);
	if (ret) {
		dev_err(hba->dev, "boost max thres store failed\n");
		return -EINVAL;
	}

	host->boost_monitor_timer = val;
	return count;
}

static ssize_t boost_monitor_timer_ms_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	return scnprintf(buf, PAGE_SIZE, "%u\n", host->boost_monitor_timer);
}

static DEVICE_ATTR_RW(boost_monitor_timer_ms);

static ssize_t cap_hs_gear_max_show(struct device *dev,
		 struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	u32 max_gear;

	if (host->cap_hs_gear_max) {
		max_gear = host->cap_hs_gear_max;
	} else {
		max_gear = min_t(u32, host_pwr_cap->hs_rx_gear,
				 host_pwr_cap->hs_tx_gear);
		if (hba->max_pwr_info.is_valid)
			max_gear = min_t(u32, max_gear,
					 hba->max_pwr_info.info.gear_rx);
	}

	return sysfs_emit(buf, "%u\n", max_gear);
}

static ssize_t cap_hs_gear_max_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct ufs_qcom_dev_params *host_pwr_cap = &host->host_pwr_cap;
	u32 value, cur_max_gear;

	if (!capable(CAP_SYS_ADMIN))
		return -EACCES;

	if (kstrtou32(buf, 0, &value))
		return -EINVAL;

	cur_max_gear = min_t(u32, host_pwr_cap->hs_rx_gear,
			     host_pwr_cap->hs_tx_gear);
	if (hba->max_pwr_info.is_valid)
		cur_max_gear = min_t(u32, cur_max_gear,
				     hba->max_pwr_info.info.gear_rx);

	if (value > cur_max_gear)
		return -EINVAL;

	host->cap_hs_gear_max = value;

	return count;
}

static DEVICE_ATTR_RW(cap_hs_gear_max);

static ssize_t ufs_pm_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	int ret = -1;
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	switch (host->ufs_pm_mode) {
	case 0:
		ret = scnprintf(buf, 6, "NONE\n");
		break;
	case 1:
		ret = scnprintf(buf, 5, "S2R\n");
		break;
	case 2:
		ret = scnprintf(buf, 12, "DEEPSLEEP\n");
		break;
	default:
		break;
	}

	return ret;
}

static ssize_t ufs_pm_mode_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t count)
{
	char kbuff[12] = {0};

	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (!buf)
		return -EINVAL;

	strscpy(kbuff, buf, 11);

	if (!strncasecmp(kbuff, "NONE", 4))
		host->ufs_pm_mode = 0;
	else if (!strncasecmp(kbuff, "S2R", 3))
		host->ufs_pm_mode = 1;
	else if (!strncasecmp(kbuff, "DEEPSLEEP", 9))
		host->ufs_pm_mode = 2;
	else
		dev_err(hba->dev, "Invalid entry for ufs_pm_mode\n");

	return count;
}


static DEVICE_ATTR_RW(ufs_pm_mode);

static ssize_t eom_pam4_eye_sel_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t eom_pam4_eye_sel_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 val, lane, sel;
	int ret;

	if (kstrtou32(buf, 0, &val))
		return -EINVAL;

	lane = FIELD_GET(UFS_QCOM_EOM_LANE_MASK, val);
	sel = FIELD_GET(UFS_QCOM_EOM_EYE_SEL_MASK, val);

	pm_runtime_get_sync(hba->dev);
	ufshcd_hold(hba);
	ret = ufs_qcom_phy_eom_pam4_eye_sel(phy, lane, sel);
	if (ret)
		dev_err(hba->dev, "Failed to select EOM PAM4 eye [lane: %d, sel: 0x%x], ret = %d\n",
			lane, sel, ret);
	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return ret ? ret : count;
}

static DEVICE_ATTR_RW(eom_pam4_eye_sel);

static ssize_t eom_vstep_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t eom_vstep_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 val, lane, dir, vstep;
	int ret;

	if (kstrtou32(buf, 0, &val))
		return -EINVAL;

	dir = FIELD_GET(UFS_QCOM_EOM_DIR_MASK, val);
	lane = FIELD_GET(UFS_QCOM_EOM_LANE_MASK, val);
	vstep = FIELD_GET(UFS_QCOM_EOM_VSTEP_MASK, val);

	pm_runtime_get_sync(hba->dev);
	ufshcd_hold(hba);
	ret = ufs_qcom_phy_eom_vstep_set(phy, lane, dir, vstep);
	if (ret)
		dev_err(hba->dev,
			"Failed to set EOM voltage step [lane: %d, dir: %d, vstep: %d], ret = %d\n",
			lane, dir, vstep, ret);
	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return ret ? ret : count;
}

static DEVICE_ATTR_RW(eom_vstep);

static ssize_t eom_vstep_clear_store(struct device *dev,
				     struct device_attribute *attr,
				     const char *buf, size_t count)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 lane;

	if (kstrtou32(buf, 0, &lane))
		return -EINVAL;

	if (lane != 0 && lane != 1) {
		dev_err(hba->dev,
			"%s: Invalid lane input\n", __func__);
		return -EINVAL;
	}

	pm_runtime_get_sync(hba->dev);
	ufshcd_hold(hba);
	ufs_qcom_phy_eom_vstep_clear(phy, lane);
	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return count;
}

static DEVICE_ATTR_WO(eom_vstep_clear);

static ssize_t err_hist_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	int i, j, len = 0;
	const struct ufs_event_hist *e;
	unsigned long flags;
	const char *evt_name;

	for (i = 0; i < UFS_EVT_CNT; i++) {
		switch (i) {
		case UFS_EVT_PA_ERR:
			evt_name = "pa_err";
			break;
		case UFS_EVT_DL_ERR:
			evt_name = "dl_err";
			break;
		case UFS_EVT_NL_ERR:
			evt_name = "nl_err";
			break;
		case UFS_EVT_TL_ERR:
			evt_name = "tl_err";
			break;
		case UFS_EVT_DME_ERR:
			evt_name = "dme_err";
			break;
		case UFS_EVT_AUTO_HIBERN8_ERR:
			evt_name = "auto_hibern8_err";
			break;
		case UFS_EVT_FATAL_ERR:
			evt_name = "fatal_err";
			break;
		case UFS_EVT_LINK_STARTUP_FAIL:
			evt_name = "link_startup_fail";
			break;
		case UFS_EVT_RESUME_ERR:
			evt_name = "resume_fail";
			break;
		case UFS_EVT_SUSPEND_ERR:
			evt_name = "suspend_fail";
			break;
		case UFS_EVT_WL_SUSP_ERR:
			evt_name = "wlun suspend_fail";
			break;
		case UFS_EVT_WL_RES_ERR:
			evt_name = "wlun resume_fail";
			break;
		case UFS_EVT_DEV_RESET:
			evt_name = "dev_reset";
			break;
		case UFS_EVT_HOST_RESET:
			evt_name = "host_reset";
			break;
		case UFS_EVT_ABORT:
			evt_name = "task_abort";
			break;
		default:
			evt_name = "unknown_error";
			break;
		}

		e = &hba->ufs_stats.event[i];

		len += scnprintf(buf + len, PAGE_SIZE - len,
				"%s: total cnt=%llu\n", evt_name, e->cnt);

		spin_lock_irqsave(hba->host->host_lock, flags);
		for (j = 0; j < UFS_EVENT_HIST_LENGTH; j++) {
			int p = (j + e->pos) % UFS_EVENT_HIST_LENGTH;

			if (e->tstamp[p] == 0)
				continue;

			len += scnprintf(buf + len, PAGE_SIZE - len,
					"  %s[%d] = 0x%x at %lld us\n", evt_name, p,
					e->val[p], ktime_to_us(e->tstamp[p]));
		}
		spin_unlock_irqrestore(hba->host->host_lock, flags);
	}

	return len;
}

static DEVICE_ATTR_RO(err_hist);

static ssize_t eom_eye_h_vth_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 vth;
	int i, ret = 0;

	pm_runtime_get_sync(hba->dev);
	ufshcd_hold(hba);

	for (i = 0; i < hba->lanes_per_direction; i++) {
		vth = ufs_qcom_phy_get_vth_status(phy, i, UFS_EOM_EYE_U);
		ret += scnprintf(buf + ret, PAGE_SIZE - ret, "Lane%d_EYE_H_VTH = %u\n", i, vth);
	}

	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return ret;
}

static DEVICE_ATTR_RO(eom_eye_h_vth);

static ssize_t eom_eye_l_vth_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct ufs_hba *hba = dev_get_drvdata(dev);
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	struct phy *phy = host->generic_phy;
	u32 vth;
	int i, ret = 0;

	pm_runtime_get_sync(hba->dev);
	ufshcd_hold(hba);

	for (i = 0; i < hba->lanes_per_direction; i++) {
		vth = ufs_qcom_phy_get_vth_status(phy, i, UFS_EOM_EYE_L);
		ret += scnprintf(buf + ret, PAGE_SIZE - ret, "Lane%d_EYE_L_VTH = %u\n", i, vth);
	}

	ufshcd_release(hba);
	pm_runtime_put_sync(hba->dev);

	return ret;
}

static DEVICE_ATTR_RO(eom_eye_l_vth);

static struct attribute *ufs_qcom_sysfs_attrs[] = {
	&dev_attr_err_state.attr,
	&dev_attr_power_mode.attr,
	&dev_attr_bus_speed_mode.attr,
	&dev_attr_clk_status.attr,
	&dev_attr_err_count.attr,
	&dev_attr_dbg_state.attr,
	&dev_attr_crash_on_err.attr,
	&dev_attr_hibern8_count.attr,
	&dev_attr_ber_th_exceeded.attr,
	&dev_attr_irq_affinity_support.attr,
	&dev_attr_boost_min_threshold.attr,
	&dev_attr_boost_max_threshold.attr,
	&dev_attr_boost_monitor_timer_ms.attr,
	&dev_attr_cap_hs_gear_max.attr,
	&dev_attr_ufs_pm_mode.attr,
	&dev_attr_eom_pam4_eye_sel.attr,
	&dev_attr_eom_vstep.attr,
	&dev_attr_eom_vstep_clear.attr,
	&dev_attr_err_hist.attr,
	&dev_attr_eom_eye_h_vth.attr,
	&dev_attr_eom_eye_l_vth.attr,
	NULL
};

static const struct attribute_group ufs_qcom_sysfs_group = {
	.name = "qcom",
	.attrs = ufs_qcom_sysfs_attrs,
};

static int ufs_qcom_init_sysfs(struct ufs_hba *hba)
{
	int ret;

	ret = sysfs_create_group(&hba->dev->kobj, &ufs_qcom_sysfs_group);
	if (ret)
		dev_err(hba->dev, "%s: Failed to create qcom sysfs group (err = %d)\n",
				 __func__, ret);

	if (ret)
		return ret;

	ret = ufs_qcom_create_tx_eq_sysfs(hba);
	if (ret)
		dev_err(hba->dev, "%s: Failed to create tx_eq sysfs tree (err = %d)\n",
			__func__, ret);

	return ret;
}

#define UFS_QCOM_TX_EQ_DIR_NAME "tx_eq"
#define UFS_QCOM_TX_EQ_GEAR_DIR_PREFIX "tx_eq_hs_gear"

static struct ufs_hba *ufs_qcom_tx_eq_get_hba(struct kobject *kobj)
{
	struct kobject *dev_kobj;
	struct device *dev;

	if (!kobj || !kobj->parent || !kobj->parent->parent)
		return NULL;

	dev_kobj = kobj->parent->parent;
	dev = container_of(dev_kobj, struct device, kobj);

	return dev_get_drvdata(dev);
}

static int ufs_qcom_tx_eq_get_gear(struct kobject *kobj, u32 *gear)
{
	const char *name = kobject_name(kobj);
	u32 value;
	char gear_name[32];

	if (!name)
		return -EINVAL;

	for (value = UFS_HS_G1; value <= UFS_HS_GEAR_MAX; value++) {
		scnprintf(gear_name, sizeof(gear_name), "%s%u",
			  UFS_QCOM_TX_EQ_GEAR_DIR_PREFIX, value);
		if (!strcmp(name, gear_name))
			break;
	}
	if (value > UFS_HS_GEAR_MAX)
		return -EINVAL;

	*gear = value;

	return 0;
}

static int ufs_qcom_tx_eq_value_sanity_check(struct ufs_hba *hba, u32 value,
					     u32 lanes, bool override_host)
{
	unsigned long preshoot_bitmap, deemphasis_bitmap;
	u8 preshoot, deemphasis;
	int lane, ret;
	u32 cap;

	if (override_host) {
		if (!hba->host_preshoot_cap) {
			ret = ufshcd_dme_get(hba, UIC_ARG_MIB(TX_HS_PRESHOOT_SETTING_CAP),
					     &cap);
			if (ret)
				return ret;

			hba->host_preshoot_cap = cap & TX_EQTR_CAP_MASK;
		}

		if (!hba->host_deemphasis_cap) {
			ret = ufshcd_dme_get(hba, UIC_ARG_MIB(TX_HS_DEEMPHASIS_SETTING_CAP),
					     &cap);
			if (ret)
				return ret;

			hba->host_deemphasis_cap = cap & TX_EQTR_CAP_MASK;
		}

		preshoot_bitmap = ((unsigned long)hba->host_preshoot_cap << 1) | 0x1;
		deemphasis_bitmap = ((unsigned long)hba->host_deemphasis_cap << 1) | 0x1;
	} else {
		if (!hba->device_preshoot_cap) {
			ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(TX_HS_PRESHOOT_SETTING_CAP),
						  &cap);
			if (ret)
				return ret;

			hba->device_preshoot_cap = cap & TX_EQTR_CAP_MASK;
		}

		if (!hba->device_deemphasis_cap) {
			ret = ufshcd_dme_peer_get(hba, UIC_ARG_MIB(TX_HS_DEEMPHASIS_SETTING_CAP),
						  &cap);
			if (ret)
				return ret;

			hba->device_deemphasis_cap = cap & TX_EQTR_CAP_MASK;
		}

		preshoot_bitmap = ((unsigned long)hba->device_preshoot_cap << 1) | 0x1;
		deemphasis_bitmap = ((unsigned long)hba->device_deemphasis_cap << 1) | 0x1;
	}

	for (lane = 0; lane < lanes; lane++) {
		preshoot = (value >> (lane * 4)) & 0xF;
		deemphasis = (value >> (16 + lane * 4)) & 0xF;

		if (preshoot >= TX_HS_NUM_PRESHOOT ||
		    deemphasis >= TX_HS_NUM_DEEMPHASIS) {
			dev_err(hba->dev,
				"%s: Invalid TX EQ input [lane=%d preshoot=%u deemphasis=%u]\n",
				__func__, lane, preshoot, deemphasis);
			return -EINVAL;
		}

		if (!test_bit(preshoot, &preshoot_bitmap) ||
		    !test_bit(deemphasis, &deemphasis_bitmap)) {
			dev_err(hba->dev,
				"%s: Unsupported TX EQ input by %s cap [lane=%d preshoot=%u deemphasis=%u]\n",
				__func__, override_host ? "host" : "device",
				lane, preshoot, deemphasis);
			return -EINVAL;
		}
	}

	return 0;
}

static void ufs_qcom_pm_qos_update(struct ufs_hba *hba, bool on)
{
	mutex_lock(&hba->pm_qos_mutex);
	if (hba->pm_qos_enabled)
		cpu_latency_qos_update_request(&hba->pm_qos_req,
					       on ? 0 : PM_QOS_DEFAULT_VALUE);
	mutex_unlock(&hba->pm_qos_mutex);
}

static int ufs_qcom_opp_set_rate(struct ufs_hba *hba, unsigned long freq)
{
	struct dev_pm_opp *opp;
	int ret;

	opp = dev_pm_opp_find_freq_floor_indexed(hba->dev, &freq, 0);
	if (IS_ERR(opp))
		return PTR_ERR(opp);

	ret = dev_pm_opp_set_opp(hba->dev, opp);
	dev_pm_opp_put(opp);

	return ret;
}

static int ufs_qcom_scale_clks(struct ufs_hba *hba, unsigned long freq, bool scale_up)
{
	int ret;

	ret = ufs_qcom_clk_scale_notify(hba, scale_up, freq, PRE_CHANGE);
	if (ret)
		return ret;

	if (hba->use_pm_opp)
		ret = ufs_qcom_opp_set_rate(hba, freq);
	else
		ret = ufs_qcom_set_clk_freq(hba, scale_up);
	if (ret)
		return ret;

	ret = ufs_qcom_clk_scale_notify(hba, scale_up, freq, POST_CHANGE);
	if (ret) {
		if (hba->use_pm_opp) {
			if (hba->devfreq)
				ufs_qcom_opp_set_rate(hba,
						      hba->devfreq->previous_freq);
			else
				ufs_qcom_set_clk_freq(hba, !scale_up);
		} else {
			ufs_qcom_set_clk_freq(hba, !scale_up);
		}
		return ret;
	}

	ufs_qcom_pm_qos_update(hba, scale_up);
	return 0;
}

static int ufs_qcom_override_tx_eq_params(struct ufs_hba *hba, u32 gear,
					  u32 value, bool override_host)
{
	struct ufs_pa_layer_attr new_pwr_info, final_params = {};
	u32 lanes = override_host ? hba->pwr_info.lane_tx :
				    hba->pwr_info.lane_rx;
	struct ufshcd_tx_eq_params *params;
	u8 preshoot, deemphasis;
	int lane, ret;

	if (hba->ufshcd_state != UFSHCD_STATE_OPERATIONAL ||
	    !hba->max_pwr_info.is_valid)
		return -EBUSY;

	if (!hba->ufs_device_wlun)
		return -ENODEV;

	down(&hba->host_sem);
	ufshcd_rpm_get_sync(hba);
	ufshcd_hold(hba);
	down_write(&hba->clk_scaling_lock);

	/*
	 * Input value shall follow bit assignment of PA_TxEQGnSetting:
	 *
	 * Bits    Description
	 * 31:28   Logical LANE 3 DeEmphasis
	 * 27:24   Logical LANE 2 DeEmphasis
	 * 23:20   Logical LANE 1 DeEmphasis
	 * 19:16   Logical LANE 0 DeEmphasis
	 * 15:12   Logical LANE 3 PreShoot
	 * 11:8    Logical LANE 2 PreShoot
	 * 7:4     Logical LANE 1 PreShoot
	 * 3:0     Logical LANE 0 PreShoot
	 */
	ret = ufs_qcom_tx_eq_value_sanity_check(hba, value, lanes, override_host);
	if (ret)
		goto out;

	/* Override TX Equalization params. */
	params = &hba->tx_eq_params[gear - 1];
	for (lane = 0; lane < lanes; lane++) {
		preshoot = (value >> (lane * 4)) & 0xF;
		deemphasis = (value >> (16 + lane * 4)) & 0xF;

		if (override_host) {
			params->host[lane].preshoot = preshoot;
			params->host[lane].deemphasis = deemphasis;
		} else {
			params->device[lane].preshoot = preshoot;
			params->device[lane].deemphasis = deemphasis;
		}
	}
	params->is_valid = true;

	/* Apply TX Equalization settings. */
	ret = ufshcd_apply_tx_eq_settings(hba, params, gear);
	if (ret) {
		dev_err(hba->dev, "%s: Failed to apply TX EQ settings for HS-G%u: %d\n",
			__func__, gear, ret);
		goto out;
	}
	params->is_applied = true;

	if (ufshcd_is_clkscaling_supported(hba))
		ufs_qcom_scale_clks(hba, ULONG_MAX, true);

	new_pwr_info = hba->pwr_info;
	new_pwr_info.gear_tx = gear;
	new_pwr_info.gear_rx = gear;

	ret = ufs_qcom_negotiate_pwr_mode(hba, &new_pwr_info, &final_params);
	if (ret)
		memcpy(&final_params, &new_pwr_info, sizeof(final_params));

	if (final_params.gear_tx != gear) {
		dev_err(hba->dev, "%s: Negotiated Gear (%u) does not match target Gear (%u)\n",
			__func__, final_params.gear_tx, gear);
		ret = -EINVAL;
		goto out;
	}

	/* Change Power Mode to apply the new TX EQ settings. */
	ret = ufshcd_change_power_mode(hba, &final_params,
				       UFSHCD_PMC_POLICY_FORCE);
	if (ret)
		dev_err(hba->dev, "%s: Failed to change Power Mode to HS-G%u, Rate-%s: %d\n",
			__func__, final_params.gear_tx,
			ufs_hs_rate_to_str(final_params.hs_rate), ret);

out:
	up_write(&hba->clk_scaling_lock);
	ufshcd_release(hba);
	ufshcd_rpm_put_sync(hba);
	up(&hba->host_sem);

	return ret;
}

static ssize_t host_tx_eq_override_store(struct kobject *kobj,
					 struct kobj_attribute *attr,
					 const char *buf, size_t count)
{
	struct ufs_hba *hba;
	u32 value, gear;
	int ret;

	if (kstrtou32(buf, 0, &value))
		return -EINVAL;

	hba = ufs_qcom_tx_eq_get_hba(kobj);
	if (!hba)
		return -ENODEV;

	if (ufs_qcom_tx_eq_get_gear(kobj, &gear))
		return -EINVAL;

	ret = ufs_qcom_override_tx_eq_params(hba, gear, value, true);

	return ret ? ret : count;
}

static ssize_t device_tx_eq_override_store(struct kobject *kobj,
					   struct kobj_attribute *attr,
					   const char *buf, size_t count)
{
	struct ufs_hba *hba;
	u32 value, gear;
	int ret;

	if (kstrtou32(buf, 0, &value))
		return -EINVAL;

	hba = ufs_qcom_tx_eq_get_hba(kobj);
	if (!hba)
		return -ENODEV;

	if (ufs_qcom_tx_eq_get_gear(kobj, &gear))
		return -EINVAL;

	ret = ufs_qcom_override_tx_eq_params(hba, gear, value, false);

	return ret ? ret : count;
}

static struct kobj_attribute host_tx_eq_override_attr =
	__ATTR_WO(host_tx_eq_override);
static struct kobj_attribute device_tx_eq_override_attr =
	__ATTR_WO(device_tx_eq_override);

static struct attribute *ufs_qcom_tx_eq_gear_attrs[] = {
	&host_tx_eq_override_attr.attr,
	&device_tx_eq_override_attr.attr,
	NULL,
};

static const struct attribute_group ufs_qcom_tx_eq_gear_attr_group = {
	.attrs = ufs_qcom_tx_eq_gear_attrs,
};

static int ufs_qcom_create_tx_eq_sysfs(struct ufs_hba *hba)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	char name[32];
	int ret, gear;

	if (!(hba->caps & UFSHCD_CAP_TX_EQUALIZATION) || host->tx_eq_kobj)
		return 0;

	host->tx_eq_kobj = kobject_create_and_add(UFS_QCOM_TX_EQ_DIR_NAME,
						  &hba->dev->kobj);
	if (!host->tx_eq_kobj)
		return -ENOMEM;

	for (gear = UFS_HS_G1; gear <= UFS_HS_GEAR_MAX; gear++) {
		scnprintf(name, sizeof(name), "tx_eq_hs_gear%d", gear);
		host->tx_eq_gear_kobj[gear - 1] = kobject_create_and_add(name,
							  host->tx_eq_kobj);
		if (!host->tx_eq_gear_kobj[gear - 1]) {
			ret = -ENOMEM;
			goto err_remove_gear_dirs;
		}
		ret = sysfs_create_group(host->tx_eq_gear_kobj[gear - 1],
					 &ufs_qcom_tx_eq_gear_attr_group);
		if (ret)
			goto err_remove_gear_dirs;
	}

	return 0;

err_remove_gear_dirs:
	dev_err(hba->dev, "%s: Failed to create %s (err = %d)\n",
		__func__, name, ret);
	kobject_put(host->tx_eq_gear_kobj[gear - 1]);
	host->tx_eq_gear_kobj[gear - 1] = NULL;
	while (gear-- > UFS_HS_G1) {
		kobject_put(host->tx_eq_gear_kobj[gear - 1]);
		host->tx_eq_gear_kobj[gear - 1] = NULL;
	}
	kobject_put(host->tx_eq_kobj);
	host->tx_eq_kobj = NULL;

	return ret;
}

static void ufs_qcom_remove_tx_eq_sysfs(struct ufs_qcom_host *host)
{
	int gear;

	if (!host->tx_eq_kobj)
		return;

	for (gear = UFS_HS_G1; gear <= UFS_HS_GEAR_MAX; gear++) {
		kobject_put(host->tx_eq_gear_kobj[gear - 1]);
		host->tx_eq_gear_kobj[gear - 1] = NULL;
	}
	kobject_put(host->tx_eq_kobj);
	host->tx_eq_kobj = NULL;
}

static void ufs_qcom_hook_send_command(void *param, struct ufs_hba *hba,
				       struct ufshcd_lrb *lrbp)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	unsigned long flags;

	if (!host->disable_lpm && host->broken_ahit_wa) {
		spin_lock_irqsave(hba->host->host_lock, flags);
		if ((++host->active_cmds) == 1)
			/* Stop the auto-hiberate idle timer */
			ufshcd_writel(hba, 0, REG_AUTO_HIBERNATE_IDLE_TIMER);
		spin_unlock_irqrestore(hba->host->host_lock, flags);
	}

	if (lrbp)
		ufs_qcom_qos(hba, lrbp->task_tag);

	if (lrbp && lrbp->cmd && lrbp->cmd->cmnd[0]) {
		struct request *rq = scsi_cmd_to_rq(lrbp->cmd);
		int sz = rq ? blk_rq_sectors(rq) : 0;

		if (!hba->mcq_enabled) {
			ufs_qcom_log_str(host, "<,%x,%d,%x,%d\n",
							lrbp->cmd->cmnd[0],
							lrbp->task_tag,
							ufshcd_readl(hba,
								REG_UTP_TRANSFER_REQ_DOOR_BELL),
							sz);
			if (host->dbg_en)
				trace_ufs_qcom_command(dev_name(hba->dev), UFS_QCOM_CMD_SEND,
						lrbp->cmd->cmnd[0],
						lrbp->task_tag,
						ufshcd_readl(hba,
							REG_UTP_TRANSFER_REQ_DOOR_BELL),
						sz);
			return;
		}

		if (rq) {
			/* The dev cmd would not be logged in MCQ mode provisionally */
			u32 utag = (rq->mq_hctx->queue_num << BLK_MQ_UNIQUE_TAG_BITS) |
						(rq->tag & BLK_MQ_UNIQUE_TAG_MASK);
			u32 idx = blk_mq_unique_tag_to_hwq(utag);
			struct ufs_hw_queue *hwq = &hba->uhq[idx];

			ufs_qcom_log_str(host, "<,%x,%d,%d,%d\n",
							lrbp->cmd->cmnd[0],
							lrbp->task_tag,
							hwq->id,
							sz);
			if (host->dbg_en)
				trace_ufs_qcom_command(dev_name(hba->dev), UFS_QCOM_CMD_SEND,
						lrbp->cmd->cmnd[0],
						lrbp->task_tag,
						hwq->id,
						sz);
		}
	}
}

static void ufs_qcom_hook_compl_command(void *param, struct ufs_hba *hba,
				       struct ufshcd_lrb *lrbp)
{

	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	unsigned long flags;

	if (!host->disable_lpm && host->broken_ahit_wa) {
		spin_lock_irqsave(hba->host->host_lock, flags);
		if ((--host->active_cmds) == 0)
			/* Activate the auto-hiberate idle timer */
			ufshcd_writel(hba, hba->ahit,
				      REG_AUTO_HIBERNATE_IDLE_TIMER);
		spin_unlock_irqrestore(hba->host->host_lock, flags);
	}

	if (lrbp && lrbp->cmd) {
		struct request *rq = scsi_cmd_to_rq(lrbp->cmd);
		int sz = rq ? blk_rq_sectors(rq) : 0;

		if (!hba->mcq_enabled) {
			ufs_qcom_log_str(host, ">,%x,%d,%x,%d\n",
							lrbp->cmd->cmnd[0],
							lrbp->task_tag,
							ufshcd_readl(hba,
								REG_UTP_TRANSFER_REQ_DOOR_BELL),
							sz);
			if (host->dbg_en)
				trace_ufs_qcom_command(dev_name(hba->dev), UFS_QCOM_CMD_COMPL,
						lrbp->cmd->cmnd[0],
						lrbp->task_tag,
						ufshcd_readl(hba,
							REG_UTP_TRANSFER_REQ_DOOR_BELL),
						sz);

			if ((host->irq_affinity_support) && atomic_read(&host->hi_pri_en) && rq)
				rq->cmd_flags |= REQ_POLLED;

			return;
		}

		if (rq) {
			/* The dev cmd would not be logged in MCQ mode provisionally */
			u32 utag = (rq->mq_hctx->queue_num << BLK_MQ_UNIQUE_TAG_BITS) |
						(rq->tag & BLK_MQ_UNIQUE_TAG_MASK);
			u32 idx = blk_mq_unique_tag_to_hwq(utag);
			struct ufs_hw_queue *hwq = &hba->uhq[idx];

			ufs_qcom_log_str(host, ">,%x,%d,%d,%d\n",
							lrbp->cmd->cmnd[0],
							lrbp->task_tag,
							hwq->id,
							sz);
			if (host->dbg_en)
				trace_ufs_qcom_command(dev_name(hba->dev), UFS_QCOM_CMD_COMPL,
						lrbp->cmd->cmnd[0],
						lrbp->task_tag,
						hwq->id,
						sz);
		}
	}
}

static void ufs_qcom_hook_send_uic_command(void *param, struct ufs_hba *hba,
					const struct uic_command *ucmd,
					int str_t)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);
	unsigned int a, b, c, cmd;
	char ch;

	if (str_t == UFS_CMD_SEND) {
		ufs_qcom_qos_vote_current_cpu(hba);
		a = ucmd->argument1;
		b = ucmd->argument2;
		c = ucmd->argument3;
		cmd = ucmd->command;
		ch = '(';
		if (host->dbg_en)
			trace_ufs_qcom_uic(dev_name(hba->dev), UFS_QCOM_CMD_SEND,
					cmd, a, b, c);
	} else {
		a = ufshcd_readl(hba, REG_UIC_COMMAND_ARG_1),
		b = ufshcd_readl(hba, REG_UIC_COMMAND_ARG_2),
		c = ufshcd_readl(hba, REG_UIC_COMMAND_ARG_3);
		cmd = ufshcd_readl(hba, REG_UIC_COMMAND);
		ch = ')';
		if (host->dbg_en)
			trace_ufs_qcom_uic(dev_name(hba->dev), UFS_QCOM_CMD_COMPL,
					cmd, a, b, c);
	}
	ufs_qcom_log_str(host, "%c,%x,%x,%x,%x\n",
				ch, cmd, a, b, c);
}

static void ufs_qcom_hook_send_tm_command(void *param, struct ufs_hba *hba,
					int tag, int str)
{

}

static void ufs_qcom_hook_check_int_errors(void *param, struct ufs_hba *hba,
					bool queue_eh_work)
{
	struct ufs_qcom_host *host = ufshcd_get_variant(hba);

	if (queue_eh_work) {
		ufs_qcom_log_str(host, "_,%x,%x\n",
					hba->errors, hba->uic_error);
		if (host->dbg_en)
			trace_ufs_qcom_hook_check_int_errors(dev_name(hba->dev), hba->errors,
						hba->uic_error);
	}
}

/*
 * Refer: common/include/trace/hooks/ufshcd.h for available hooks
 */
static void ufs_qcom_register_hooks(void)
{
	register_trace_android_vh_ufs_send_command(ufs_qcom_hook_send_command,
						NULL);
	register_trace_android_vh_ufs_compl_command(
				ufs_qcom_hook_compl_command, NULL);
	register_trace_android_vh_ufs_send_uic_command(
				ufs_qcom_hook_send_uic_command, NULL);
	register_trace_android_vh_ufs_send_tm_command(
				ufs_qcom_hook_send_tm_command, NULL);
	register_trace_android_vh_ufs_check_int_errors(
				ufs_qcom_hook_check_int_errors, NULL);
}

#ifdef CONFIG_ARM_QCOM_CPUFREQ_HW
static int ufs_cpufreq_status(void)
{
	struct cpufreq_policy *policy;

	policy = cpufreq_cpu_get(0);
	if (!policy) {
		pr_warn("cpufreq not probed yet, defer once\n");
		return -EPROBE_DEFER;
	}

	cpufreq_cpu_put(policy);

	return 0;
}
#else
static int ufs_cpufreq_status(void)
{
	return 0;
}
#endif

static bool is_bootdevice_ufs = true;

static bool ufs_qcom_read_boot_config(struct platform_device *pdev)
{
	u8 *buf;
	size_t len;
	struct nvmem_cell *cell;
	int boot_device_type, data;
	struct device *dev = &pdev->dev;

	cell = nvmem_cell_get(dev, "boot_conf");
	if (IS_ERR(cell)) {
		dev_dbg(dev, "nvmem cell get failed\n");
		goto ret;
	}
	buf = (u8 *)nvmem_cell_read(cell, &len);
	if (IS_ERR(buf)) {
		dev_warn(dev, "nvmem cell read failed\n");
		goto ret_put_nvmem;
	}

	/**
	 *  Boot_device_type value is passed from the dtsi node
	 */
	if (of_property_read_u32(dev->of_node, "boot_device_type",
				&boot_device_type)) {
		dev_warn(dev, "boot_device_type not present\n");
		goto ret_free_buf;
	}

	/*
	 * Storage boot device fuse is present in QFPROM_RAW_OEM_CONFIG_ROW0_LSB
	 * this fuse is blown by bootloader and pupulated in boot_config
	 * register[1:5] - hence shift read data by 1 and mask it with 0x1f.
	 */
	data = *buf >> 1 & 0x1f;


	/**
	 *  The value in the boot_device_type in dtsi node should match with the
	 * value read from the register for the probe to continue.
	 */
	is_bootdevice_ufs = (data == boot_device_type) ? true : false;
	if (!is_bootdevice_ufs)
		dev_err(dev, "boot dev in reg = 0x%x boot dev in dtsi = 0x%x\n",
				data, boot_device_type);

ret_free_buf:
	kfree(buf);
ret_put_nvmem:
	nvmem_cell_put(cell);
ret:
	return is_bootdevice_ufs;
}

/**
 * ufs_qcom_probe - probe routine of the driver
 * @pdev: pointer to Platform device handle
 *
 * Return: zero for success and non-zero for failure.
 */
static int ufs_qcom_probe(struct platform_device *pdev)
{
	int err = 0;
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;

	if (!ufs_qcom_read_boot_config(pdev)) {
		dev_err(dev, "UFS is not boot dev.\n");
		return err;
	}

	/**
	 * CPUFreq driver is needed for performance reasons.
	 * Assumption - cpufreq gets probed the second time.
	 * If cpufreq is not probed by the time the driver requests for cpu
	 * policy later on, cpufreq would be disabled and performance would be
	 * impacted adversly.
	 */
	err = ufs_cpufreq_status();
	if (err)
		return err;

	/*
	 * Defer secondary UFS device probe if all the LUNS of
	 * primary UFS boot device are not enumerated.
	 */
	if ((of_property_read_bool(np, "secondary-storage")) && (!ufs_qcom_hosts[0]
		|| !(ufs_qcom_hosts[0]->hba->luns_avail == 1))) {
		err = -EPROBE_DEFER;
		return err;
	}

	/* Perform generic probe */
	err = ufshcd_pltfrm_init(pdev, &ufs_hba_qcom_vops);
	if (err)
		return dev_err_probe(dev, err, "ufshcd_pltfrm_init() failed\n");

	ufs_qcom_register_hooks();
	return err;
}

/**
 * ufs_qcom_remove - set driver_data of the device to NULL
 * @pdev: pointer to platform device handle
 *
 * Always returns 0
 */
static void ufs_qcom_remove(struct platform_device *pdev)
{
	struct ufs_hba *hba;
	struct ufs_qcom_host *host;
	struct ufs_qcom_qos_req *r;
	struct qos_cpu_group *qcg;
	int i;

	if (!is_bootdevice_ufs) {
		dev_info(&pdev->dev, "UFS is not boot dev.\n");
		return;
	}

	hba =  platform_get_drvdata(pdev);
	host = ufshcd_get_variant(hba);

	if (host->ufs_qos) {
		r = host->ufs_qos;
		qcg = r->qcg;

		pm_runtime_get_sync(&(pdev)->dev);
		for (i = 0; i < r->num_groups; i++, qcg++)
			remove_group_qos(qcg);
	}
	if (msm_minidump_enabled())
		atomic_notifier_chain_unregister(&panic_notifier_list,
				&host->ufs_qcom_panic_nb);

	ufs_qcom_remove_tx_eq_sysfs(host);
	ufshcd_remove(hba);
	if (host->esi_irq_configured)
		platform_device_msi_free_irqs_all(hba->dev);
}

static void ufs_qcom_shutdown(struct platform_device *pdev)
{
	struct ufs_hba *hba;
	struct ufs_qcom_host *host;

	if (!is_bootdevice_ufs) {
		dev_info(&pdev->dev, "UFS is not boot dev.\n");
		return;
	}

	hba =  platform_get_drvdata(pdev);
	host = ufshcd_get_variant(hba);

	ufs_qcom_log_str(host, "0xdead\n");
	if (host->dbg_en)
		trace_ufs_qcom_shutdown(dev_name(hba->dev));

	/* UFS_RESET TLMM register cannot reset to POR value '1' after warm
	 * reset, so deassert ufs device reset line after UFS device shutdown
	 * to ensure the UFS_RESET TLMM register value is POR value
	 */
	if (!host->bypass_pbl_rst_wa)
		ufs_qcom_device_reset_ctrl(hba, false);
}

static int ufs_qcom_system_suspend(struct device *dev)
{
	struct device_node *np = dev->of_node;

	if (of_property_read_bool(np, "non-removable") && !is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return 0;
	}

	return ufshcd_system_suspend(dev);
}

static int ufs_qcom_system_resume(struct device *dev)
{
	if (!is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return 0;
	}

	return ufshcd_system_resume(dev);
}

#ifdef CONFIG_PM_SLEEP
static int ufs_qcom_suspend_prepare(struct device *dev)
{
	struct ufs_hba *hba;
	struct ufs_qcom_host *host;

	if (!is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return 0;
	}

	hba = dev_get_drvdata(dev);
	host = ufshcd_get_variant(hba);

	host->spm_lvl_prev = hba->spm_lvl;

	/*
	 * For deep sleep, if "set_ds_spm_level" flag is true, set the
	 * spm level to lvl 5 because all regulators is turned off in DS.
	 * For other scenarios like s2idle, retain the default spm level.
	 */
	switch (host->ufs_pm_mode) {
	case UFS_QCOM_SYSFS_NONE:
		if (host->set_ds_spm_level && (pm_suspend_target_state == PM_SUSPEND_MEM))
			hba->spm_lvl = UFS_PM_LVL_5;
		break;
	case UFS_QCOM_SYSFS_DEEPSLEEP:
		if (host->set_ds_spm_level)
			hba->spm_lvl = UFS_PM_LVL_5;
		break;
	case UFS_QCOM_SYSFS_S2R:
	default:
		break;
	}

	if (hba->spm_lvl != host->spm_lvl_prev)
		dev_info(dev, "spm level is changed from %d to %d\n",
			host->spm_lvl_prev, hba->spm_lvl);

	return ufshcd_suspend_prepare(dev);
}

static void ufs_qcom_resume_complete(struct device *dev)
{
	struct ufs_hba *hba;
	struct ufs_qcom_host *host;

	if (!is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return;
	}

	hba = dev_get_drvdata(dev);
	host = ufshcd_get_variant(hba);

	if (host->set_ds_spm_level)
		hba->spm_lvl = host->spm_lvl_prev;

	host->ufs_pm_mode = UFS_QCOM_SYSFS_NONE;

	return ufshcd_resume_complete(dev);
}

static int ufs_qcom_system_freeze(struct device *dev)
{
	if (!is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return 0;
	}

	return ufshcd_system_freeze(dev);
}

static int ufs_qcom_system_restore(struct device *dev)
{
	if (!is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return 0;
	}

	return ufshcd_system_restore(dev);
}

static int ufs_qcom_system_thaw(struct device *dev)
{
	if (!is_bootdevice_ufs) {
		dev_info(dev, "UFS is not boot dev.\n");
		return 0;
	}

	return ufshcd_system_thaw(dev);
}
#endif

static const struct of_device_id ufs_qcom_of_match[] = {
	{ .compatible = "qcom,ufshc" },
	{ .compatible = "qcom,sm8550-ufshc" },
	{},
};
MODULE_DEVICE_TABLE(of, ufs_qcom_of_match);

#ifdef CONFIG_ACPI
static const struct acpi_device_id ufs_qcom_acpi_match[] = {
	{ "QCOM24A5" },
	{ },
};
MODULE_DEVICE_TABLE(acpi, ufs_qcom_acpi_match);
#endif

static const struct dev_pm_ops ufs_qcom_pm_ops = {
	SET_RUNTIME_PM_OPS(ufshcd_runtime_suspend, ufshcd_runtime_resume, NULL)
	.prepare	 = ufs_qcom_suspend_prepare,
	.complete	 = ufs_qcom_resume_complete,
#ifdef CONFIG_PM_SLEEP
	.suspend         = ufs_qcom_system_suspend,
	.resume          = ufs_qcom_system_resume,
	.freeze          = ufs_qcom_system_freeze,
	.restore         = ufs_qcom_system_restore,
	.thaw            = ufs_qcom_system_thaw,
#endif
};

static struct platform_driver ufs_qcom_pltform = {
	.probe	= ufs_qcom_probe,
	.remove	= ufs_qcom_remove,
	.shutdown = ufs_qcom_shutdown,
	.driver	= {
		.name	= "ufshcd-qcom",
		.pm	= &ufs_qcom_pm_ops,
		.of_match_table = of_match_ptr(ufs_qcom_of_match),
		.acpi_match_table = ACPI_PTR(ufs_qcom_acpi_match),
	},
};
module_platform_driver(ufs_qcom_pltform);

MODULE_DESCRIPTION("Qualcomm UFS host controller driver");
MODULE_LICENSE("GPL v2");
