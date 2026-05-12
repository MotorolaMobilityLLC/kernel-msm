// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023, Linaro Limited
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/debugfs.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/regmap.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <linux/mutex.h>

/* eUSB2 status registers */
#define EUSB2_RPTR_STATUS		0x08
#define	RPTR_OK				BIT(7)

/* eUSB2 control registers */
#define EUSB2_EN_CTL1			0x46
#define EUSB2_RPTR_EN			BIT(7)

#define EUSB2_FORCE_EN_5		0xe8
#define F_CLK_19P2M_EN			BIT(6)

#define EUSB2_FORCE_VAL_5		0xeD
#define V_CLK_19P2M_EN			BIT(6)

#define EUSB2_TUNE_USB2_CROSSOVER	0x50
#define EUSB2_TUNE_IUSB2		0x51
#define EUSB2_TUNE_RES_FSDIF		0x52
#define EUSB2_TUNE_HSDISC		0x53
#define EUSB2_TUNE_SQUELCH_U		0x54
#define EUSB2_TUNE_USB2_SLEW		0x55
#define EUSB2_TUNE_USB2_EQU		0x56
#define EUSB2_TUNE_USB2_PREEM		0x57
#define EUSB2_TUNE_USB2_HS_COMP_CUR	0x58
#define EUSB2_TUNE_EUSB_SLEW		0x59
#define EUSB2_TUNE_EUSB_EQU		0x5A
#define EUSB2_TUNE_EUSB_HS_COMP_CUR	0x5B

struct eusb2_repeater_init_tbl_reg {
	unsigned int reg;
	unsigned int value;
};

struct eusb2_repeater_cfg {
	const struct eusb2_repeater_init_tbl_reg *init_tbl;
	int init_tbl_num;
	const char * const *vreg_list;
	int num_vregs;
};

struct eusb2_repeater {
	struct device *dev;
	struct regmap *regmap;
	struct phy *phy;
	struct regulator_bulk_data *vregs;
	const struct eusb2_repeater_cfg *cfg;
	u32 base;
	enum phy_mode mode;

	struct dentry		*root;
	u8			usb2_crossover;
	u8			iusb2;
	u8			res_fsdif;
	u8			hsdisc;
	u8			squelch_u;
	u8			usb2_slew;
	u8			usb2_equ;
	u8			usb2_preem;
	u8			usb2_hs_comp_current;
	u8			eusb_slew;
	u8			eusb_equ;
	u8			eusb_hs_comp_current;

	u32			*param_override_seq;
	u32			*host_param_override_seq;
	u8			param_override_seq_cnt;
	u8			host_param_override_seq_cnt;

	u32                     *user_param_override_seq;
	u8                      user_param_override_seq_cnt;
	u8                      user_param_override_seq_len;
	u32                     *user_host_param_override_seq;
	u8                      user_host_param_override_seq_cnt;
	u8                      user_host_param_override_seq_len;
	struct mutex            user_param_lock;
};

static const char * const pm8550b_vreg_l[] = {
	"vdd18", "vdd3",
};

static const struct eusb2_repeater_init_tbl_reg pm8550b_init_tbl[] = {
	{ EUSB2_TUNE_IUSB2, 0x8 },
	{ EUSB2_TUNE_SQUELCH_U, 0x3 },
	{ EUSB2_TUNE_USB2_PREEM, 0x5 },
};

static const struct eusb2_repeater_init_tbl_reg smb2360_init_tbl[] = {
	{ EUSB2_TUNE_IUSB2, 0x5 },
	{ EUSB2_TUNE_SQUELCH_U, 0x3 },
	{ EUSB2_TUNE_USB2_PREEM, 0x2 },
};

static const struct eusb2_repeater_init_tbl_reg pmih010x_init_tbl[] = {
	{ EUSB2_TUNE_IUSB2, 0xa },
	{ EUSB2_TUNE_SQUELCH_U, 0x3 },
	{ EUSB2_TUNE_USB2_PREEM, 0x3 },
};

static const struct eusb2_repeater_init_tbl_reg pmiv010x_init_tbl[] = {
	{ EUSB2_TUNE_IUSB2, 0xa },
	{ EUSB2_TUNE_SQUELCH_U, 0x3 },
	{ EUSB2_TUNE_USB2_PREEM, 0x3 },
};

static const struct eusb2_repeater_cfg pm8550b_eusb2_cfg = {
	.init_tbl	= pm8550b_init_tbl,
	.init_tbl_num	= ARRAY_SIZE(pm8550b_init_tbl),
	.vreg_list	= pm8550b_vreg_l,
	.num_vregs	= ARRAY_SIZE(pm8550b_vreg_l),
};

static const struct eusb2_repeater_cfg pmiv0104_eusb2_cfg = {
	/* No PMIC-specific init sequence, only board level tuning via DT */
	.init_tbl	= (struct eusb2_repeater_init_tbl_reg[]) {},
	.init_tbl_num	= 0,
	.vreg_list	= pm8550b_vreg_l,
	.num_vregs	= ARRAY_SIZE(pm8550b_vreg_l),
};

static const struct eusb2_repeater_cfg smb2360_eusb2_cfg = {
	.init_tbl	= smb2360_init_tbl,
	.init_tbl_num	= ARRAY_SIZE(smb2360_init_tbl),
	.vreg_list	= pm8550b_vreg_l,
	.num_vregs	= ARRAY_SIZE(pm8550b_vreg_l),
};

static const struct eusb2_repeater_cfg pmih010x_eusb2_cfg = {
	.init_tbl	= pmih010x_init_tbl,
	.init_tbl_num	= ARRAY_SIZE(pmih010x_init_tbl),
	.vreg_list	= pm8550b_vreg_l,
	.num_vregs	= ARRAY_SIZE(pm8550b_vreg_l),
};

static const struct eusb2_repeater_cfg pmiv010x_eusb2_cfg = {
	.init_tbl	= pmiv010x_init_tbl,
	.init_tbl_num	= ARRAY_SIZE(pmiv010x_init_tbl),
	.vreg_list	= pm8550b_vreg_l,
	.num_vregs	= ARRAY_SIZE(pm8550b_vreg_l),
};

static void eusb2_repeater_create_debugfs(struct eusb2_repeater *rptr)
{
	rptr->usb2_crossover = U8_MAX;
	rptr->iusb2 = U8_MAX;
	rptr->res_fsdif = U8_MAX;
	rptr->hsdisc = U8_MAX;
	rptr->squelch_u = U8_MAX;
	rptr->usb2_slew = U8_MAX;
	rptr->usb2_equ = U8_MAX;
	rptr->usb2_preem = U8_MAX;
	rptr->usb2_hs_comp_current = U8_MAX;
	rptr->eusb_slew = U8_MAX;
	rptr->eusb_equ = U8_MAX;
	rptr->eusb_hs_comp_current = U8_MAX;

	rptr->root = debugfs_create_dir(dev_name(rptr->dev), NULL);
	debugfs_create_x8("usb2_crossover", 0644, rptr->root,
					&rptr->usb2_crossover);
	debugfs_create_x8("iusb2", 0644, rptr->root, &rptr->iusb2);
	debugfs_create_x8("res_fsdif", 0644, rptr->root, &rptr->res_fsdif);
	debugfs_create_x8("hsdisc", 0644, rptr->root, &rptr->hsdisc);
	debugfs_create_x8("squelch_u", 0644, rptr->root, &rptr->squelch_u);
	debugfs_create_x8("usb2_slew", 0644, rptr->root, &rptr->usb2_slew);
	debugfs_create_x8("usb2_equ", 0644, rptr->root, &rptr->usb2_equ);
	debugfs_create_x8("usb2_preem", 0644, rptr->root, &rptr->usb2_preem);
	debugfs_create_x8("usb2_hs_comp_current", 0644, rptr->root,
					&rptr->usb2_hs_comp_current);
	debugfs_create_x8("eusb_slew", 0644, rptr->root, &rptr->eusb_slew);
	debugfs_create_x8("eusb_equ", 0644, rptr->root, &rptr->eusb_equ);
	debugfs_create_x8("eusb_hs_comp_current", 0644, rptr->root,
					&rptr->eusb_hs_comp_current);
}

static int eusb2_repeater_init_vregs(struct eusb2_repeater *rptr)
{
	int num = rptr->cfg->num_vregs;
	struct device *dev = rptr->dev;
	int i;

	rptr->vregs = devm_kcalloc(dev, num, sizeof(*rptr->vregs), GFP_KERNEL);
	if (!rptr->vregs)
		return -ENOMEM;

	for (i = 0; i < num; i++)
		rptr->vregs[i].supply = rptr->cfg->vreg_list[i];

	return devm_regulator_bulk_get(dev, num, rptr->vregs);
}

static void eusb2_repeater_update_seq(struct eusb2_repeater *rptr,
				      u32 *seq, u8 cnt)
{
	int i;

	if (!cnt || !seq)
		return;

	dev_info(rptr->dev, "param override seq count:%d\n", cnt);
	for (i = 0; i < cnt; i = i + 2) {
		dev_info(rptr->dev, "write 0x%02x to 0x%02x\n",
				seq[i], seq[i + 1]);
		regmap_write(rptr->regmap, rptr->base + seq[i + 1], seq[i]);
	}
}

static int eusb2_repeater_read_overrides(struct device *dev, const char *prop,
					 u32 **seq, u8 *seq_cnt)
{
	int num_elem, ret;

	num_elem = of_property_count_elems_of_size(dev->of_node, prop, sizeof(**seq));
	if (num_elem > 0) {
		if (num_elem % 2) {
			dev_err(dev, "invalid len for %s\n", prop);
			return -EINVAL;
		}

		*seq_cnt = num_elem;
		*seq = devm_kcalloc(dev, num_elem, sizeof(**seq), GFP_KERNEL);
		if (!*seq)
			return -ENOMEM;

		ret = of_property_read_u32_array(dev->of_node, prop, *seq, num_elem);
		if (ret) {
			dev_err(dev, "%s read failed %d\n", prop, ret);
			return ret;
		}
	}

	return 0;
}

static int eusb2_repeater_init(struct phy *phy)
{
	struct eusb2_repeater *rptr = phy_get_drvdata(phy);
	struct device_node *np = rptr->dev->of_node;
	struct regmap *regmap = rptr->regmap;
	u32 base = rptr->base;
	u32 poll_val;
	int ret;
	u8 val;

	ret = regulator_bulk_enable(rptr->cfg->num_vregs, rptr->vregs);
	if (ret)
		return ret;

	regmap_write(regmap, base + EUSB2_EN_CTL1, EUSB2_RPTR_EN);

	/* Write registers from init table */
	for (int i = 0; i < rptr->cfg->init_tbl_num; i++)
		regmap_write(regmap, base + rptr->cfg->init_tbl[i].reg,
			     rptr->cfg->init_tbl[i].value);

	/* Override registers from devicetree values */
	if (!of_property_read_u8(np, "qcom,tune-usb2-preem", &val))
		regmap_write(regmap, base + EUSB2_TUNE_USB2_PREEM, val);

	if (!of_property_read_u8(np, "qcom,tune-usb2-disc-thres", &val))
		regmap_write(regmap, base + EUSB2_TUNE_HSDISC, val);

	if (!of_property_read_u8(np, "qcom,tune-usb2-amplitude", &val))
		regmap_write(regmap, base + EUSB2_TUNE_IUSB2, val);

	if (!of_property_read_u8(np, "qcom,tune-res-fsdif", &val))
		regmap_write(regmap, base + EUSB2_TUNE_RES_FSDIF, val);

	if (!of_property_read_u8(np, "qcom,tune-squelch", &val))
		regmap_write(regmap, base + EUSB2_TUNE_SQUELCH_U, val);

	/* override init sequence using devicetree based values */
	if (rptr->mode == PHY_MODE_USB_HOST)
		eusb2_repeater_update_seq(rptr, rptr->host_param_override_seq,
					  rptr->host_param_override_seq_cnt);
	else
		eusb2_repeater_update_seq(rptr, rptr->param_override_seq,
					  rptr->param_override_seq_cnt);

	/* override init sequence using values from userspace */
	mutex_lock(&rptr->user_param_lock);
	if (rptr->mode == PHY_MODE_USB_HOST)
		eusb2_repeater_update_seq(rptr, rptr->user_host_param_override_seq,
					  rptr->user_host_param_override_seq_cnt);
	else
		eusb2_repeater_update_seq(rptr, rptr->user_param_override_seq,
					  rptr->user_param_override_seq_cnt);
	mutex_unlock(&rptr->user_param_lock);

	/* Override registers from debugfs values */
	if (rptr->eusb_hs_comp_current <= 0x3)
		regmap_write(regmap, base + EUSB2_TUNE_EUSB_HS_COMP_CUR,
			     rptr->eusb_hs_comp_current);

	if (rptr->eusb_equ <= 0x3)
		regmap_write(regmap, base + EUSB2_TUNE_EUSB_EQU, rptr->eusb_equ);

	if (rptr->eusb_slew <= 0x3)
		regmap_write(regmap, base + EUSB2_TUNE_EUSB_SLEW, rptr->eusb_slew);

	if (rptr->usb2_hs_comp_current <= 0x3)
		regmap_write(regmap, base + EUSB2_TUNE_USB2_HS_COMP_CUR,
			     rptr->usb2_hs_comp_current);

	if (rptr->usb2_equ <= 0x3)
		regmap_write(regmap, base + EUSB2_TUNE_USB2_EQU, rptr->usb2_equ);

	if (rptr->usb2_slew <= 0x3)
		regmap_write(regmap, base + EUSB2_TUNE_USB2_SLEW, rptr->usb2_slew);

	if (rptr->squelch_u <= 0x7)
		regmap_write(regmap, base + EUSB2_TUNE_SQUELCH_U, rptr->squelch_u);

	if (rptr->res_fsdif <= 0x7)
		regmap_write(regmap, base + EUSB2_TUNE_RES_FSDIF, rptr->res_fsdif);

	if (rptr->usb2_crossover <= 0x7)
		regmap_write(regmap, base + EUSB2_TUNE_USB2_CROSSOVER,
			     rptr->usb2_crossover);

	if (rptr->usb2_preem <= 0x7)
		regmap_write(regmap, base + EUSB2_TUNE_USB2_PREEM, rptr->usb2_preem);

	if (rptr->hsdisc <= 0x7)
		regmap_write(regmap, base + EUSB2_TUNE_HSDISC, rptr->hsdisc);

	if (rptr->iusb2 <= 0xf)
		regmap_write(regmap, base + EUSB2_TUNE_IUSB2, rptr->iusb2);

	/* Wait for status OK */
	ret = regmap_read_poll_timeout(regmap, base + EUSB2_RPTR_STATUS, poll_val,
				       poll_val & RPTR_OK, 5, 25);
	if (ret)
		dev_err(rptr->dev, "initialization timed-out\n");

	return ret;
}

static int eusb2_repeater_set_mode(struct phy *phy,
				   enum phy_mode mode, int submode)
{
	struct eusb2_repeater *rptr = phy_get_drvdata(phy);
	struct regmap *regmap = rptr->regmap;
	u32 base = rptr->base;

	switch (mode) {
	case PHY_MODE_USB_HOST:
		/*
		 * CM.Lx is prohibited when repeater is already into Lx state as
		 * per eUSB 1.2 Spec. Below implement software workaround until
		 * PHY and controller is fixing seen observation.
		 */
		regmap_write(regmap, base + EUSB2_FORCE_EN_5, F_CLK_19P2M_EN);
		regmap_write(regmap, base + EUSB2_FORCE_VAL_5, V_CLK_19P2M_EN);
		break;
	case PHY_MODE_USB_DEVICE:
		/*
		 * In device mode clear host mode related workaround as there
		 * is no repeater reset available, and enable/disable of
		 * repeater doesn't clear previous value due to shared
		 * regulators (say host <-> device mode switch).
		 */
		regmap_write(regmap, base + EUSB2_FORCE_EN_5, 0);
		regmap_write(regmap, base + EUSB2_FORCE_VAL_5, 0);
		break;
	default:
		return -EINVAL;
	}
	rptr->mode = mode;

	return 0;
}

static int eusb2_repeater_exit(struct phy *phy)
{
	struct eusb2_repeater *rptr = phy_get_drvdata(phy);

	return regulator_bulk_disable(rptr->cfg->num_vregs, rptr->vregs);
}

static const struct phy_ops eusb2_repeater_ops = {
	.init		= eusb2_repeater_init,
	.exit		= eusb2_repeater_exit,
	.set_mode	= eusb2_repeater_set_mode,
	.owner		= THIS_MODULE,
};

static int update_user_param_override_seq(struct device *dev,
				const char *buf, size_t count,
				u32 **seq, u8 *seq_len, u8 *seq_cnt)
{
	int ret = 0;
	int i = 0;
	char *argbuf = NULL;
	u8 param_data = 0;
	int param_len = 0;
	char *param_head = NULL;
	u32 *param_seq = NULL;

	if (!strncmp(buf, "none", 4)) {
		*seq_cnt = 0;
		dev_info(dev, "Clear user parameters override\n");
		return count;
	}

	argbuf = kstrdup(buf, GFP_KERNEL);
	if (!argbuf)
		return -ENOMEM;

	/* validate parameters sequence: val, reg, val, reg, ... */
	for (i = 0; i < count; i++) {
		if (argbuf[i] != ' ' &&
		    argbuf[i] != ',' &&
		    argbuf[i] != '\0' &&
		    argbuf[i] != '\n' &&
		    argbuf[i] != '\r') {
			if (!param_head) {
				param_len++;
				param_head = &argbuf[i];
			}
		} else {
			argbuf[i] = '\0';
			if (param_head) {
				ret = kstrtou8(param_head, 0, &param_data);
				if (ret) {
					dev_err(dev, "invalid data: %s\n",
						param_head);
					goto free_buf;
				}
				param_head = NULL;
			}
		}
	}
	if (param_len <= 0 || (param_len % 2) != 0) {
		dev_err(dev, "invalid len=%d for %s\n", param_len, buf);
		ret = -EINVAL;
		goto free_buf;
	}

	if (param_len > *seq_len) {
		param_seq = kzalloc(param_len * sizeof(*param_seq), GFP_KERNEL);
		if (!param_seq) {
			ret = -ENOMEM;
			goto free_buf;
		}
		if (*seq)
			kfree(*seq);
		*seq_len = param_len;
	} else {
		param_seq = *seq;
	}

	dev_info(dev, "Update %d user parameters\n", param_len / 2);
	param_len = 0;
	param_head = NULL;
	for (i = 0; i < count; i++) {
		if (argbuf[i] != '\0') {
			if (!param_head) {
				param_head = &argbuf[i];
				ret = kstrtou8(param_head, 0, &param_data);
				if (ret) {
					dev_err(dev, "invalid data: %s\n",
						param_head);
					goto free_buf;
				}
				if (param_len > 0 && (param_len % 2) > 0) {
					dev_info(dev,
						 "update: 0x%02x to 0x%02x\n",
						 param_seq[param_len - 1],
						 param_data);
				}
				param_seq[param_len++] = param_data;
			}
		} else {
			if (param_head)
				param_head = NULL;
		}
	}
	*seq = param_seq;
	*seq_cnt = param_len;

free_buf:
	kfree(argbuf);
	return ret < 0 ? ret : count;
}

static ssize_t user_param_override_store(struct device *dev,
					 struct device_attribute *attr,
					 const char *buf, size_t count)
{
	int ret = 0;
	struct eusb2_repeater *rptr = dev_get_drvdata(dev);

	if (!rptr)
		return -EINVAL;

	mutex_lock(&rptr->user_param_lock);
	ret = update_user_param_override_seq(dev, buf, count,
		&rptr->user_param_override_seq,
		&rptr->user_param_override_seq_len,
		&rptr->user_param_override_seq_cnt);
	mutex_unlock(&rptr->user_param_lock);
	return ret < 0 ? ret : count;
}

static ssize_t user_param_override_show(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	int i = 0, pos = 0;
	u32 *param_seq = NULL;
	struct eusb2_repeater *rptr = dev_get_drvdata(dev);

	if (!rptr)
		return -EINVAL;

	mutex_lock(&rptr->user_param_lock);
	param_seq = rptr->user_param_override_seq;
	for (i = 0; i < rptr->user_param_override_seq_cnt; i++)
		pos += sprintf(buf + pos, "0x%x,", param_seq[i]);

	pos += sprintf(buf + pos, "\n");
	mutex_unlock(&rptr->user_param_lock);

	return pos;
}
static DEVICE_ATTR(user_param_override, 0664,
		   user_param_override_show,
		   user_param_override_store);

static ssize_t user_host_param_override_store(struct device *dev,
					      struct device_attribute *attr,
					      const char *buf, size_t count)
{
	int ret = 0;
	struct eusb2_repeater *rptr = dev_get_drvdata(dev);

	if (!rptr)
		return -EINVAL;

	mutex_lock(&rptr->user_param_lock);
	ret = update_user_param_override_seq(dev, buf, count,
		&rptr->user_host_param_override_seq,
		&rptr->user_host_param_override_seq_len,
		&rptr->user_host_param_override_seq_cnt);
	mutex_unlock(&rptr->user_param_lock);
	return ret < 0 ? ret : count;
}

static ssize_t user_host_param_override_show(struct device *dev,
					     struct device_attribute *attr,
					     char *buf)
{
	int i = 0, pos = 0;
	u32 *param_seq = NULL;
	struct eusb2_repeater *rptr = dev_get_drvdata(dev);

	if (!rptr)
		return -EINVAL;

	mutex_lock(&rptr->user_param_lock);
	param_seq = rptr->user_host_param_override_seq;
	for (i = 0; i < rptr->user_host_param_override_seq_cnt; i++)
		pos += sprintf(buf + pos, "0x%x,", param_seq[i]);

	pos += sprintf(buf + pos, "\n");
	mutex_unlock(&rptr->user_param_lock);

	return pos;
}
static DEVICE_ATTR(user_host_param_override, 0664,
		   user_host_param_override_show,
		   user_host_param_override_store);

static int eusb2_repeater_probe(struct platform_device *pdev)
{
	struct eusb2_repeater *rptr;
	struct device *dev = &pdev->dev;
	struct phy_provider *phy_provider;
	struct device_node *np = dev->of_node;
	u32 res;
	int ret;

	rptr = devm_kzalloc(dev, sizeof(*rptr), GFP_KERNEL);
	if (!rptr)
		return -ENOMEM;

	rptr->dev = dev;
	dev_set_drvdata(dev, rptr);

	rptr->cfg = of_device_get_match_data(dev);
	if (!rptr->cfg)
		return -EINVAL;

	rptr->regmap = dev_get_regmap(dev->parent, NULL);
	if (!rptr->regmap)
		return -ENODEV;

	ret = of_property_read_u32(np, "reg", &res);
	if (ret < 0)
		return ret;

	rptr->base = res;

	ret = eusb2_repeater_init_vregs(rptr);
	if (ret < 0) {
		dev_err(dev, "unable to get supplies\n");
		return ret;
	}

	rptr->phy = devm_phy_create(dev, np, &eusb2_repeater_ops);
	if (IS_ERR(rptr->phy)) {
		dev_err(dev, "failed to create PHY: %d\n", ret);
		return PTR_ERR(rptr->phy);
	}

	phy_set_drvdata(rptr->phy, rptr);

	ret = eusb2_repeater_read_overrides(dev, "qcom,param-override-seq",
					   &rptr->param_override_seq,
					   &rptr->param_override_seq_cnt);
	if (ret < 0) {
		rptr->param_override_seq = NULL;
		rptr->param_override_seq_cnt = 0;
	}

	ret = eusb2_repeater_read_overrides(dev, "qcom,host-param-override-seq",
					   &rptr->host_param_override_seq,
					   &rptr->host_param_override_seq_cnt);
	if (ret < 0) {
		rptr->host_param_override_seq = NULL;
		rptr->host_param_override_seq_cnt = 0;
	}

	phy_provider = devm_of_phy_provider_register(dev, of_phy_simple_xlate);
	if (IS_ERR(phy_provider))
		return PTR_ERR(phy_provider);

	eusb2_repeater_create_debugfs(rptr);

	mutex_init(&rptr->user_param_lock);
	ret = device_create_file(dev, &dev_attr_user_param_override);
	if (ret)
		dev_err(dev, "unable to create user param seq attr\n");

	ret = device_create_file(dev, &dev_attr_user_host_param_override);
	if (ret)
		dev_err(dev, "unable to create user host param seq attr\n");

	return 0;
}

static void eusb2_repeater_remove(struct platform_device *pdev)
{
	struct eusb2_repeater *rptr = platform_get_drvdata(pdev);

	if (!rptr)
		return;

	device_remove_file(rptr->dev, &dev_attr_user_param_override);
	device_remove_file(rptr->dev, &dev_attr_user_host_param_override);
	if (rptr->user_param_override_seq)
		kfree(rptr->user_param_override_seq);
	if (rptr->user_host_param_override_seq)
		kfree(rptr->user_host_param_override_seq);

	debugfs_remove_recursive(rptr->root);
	eusb2_repeater_exit(rptr->phy);
}

static const struct of_device_id eusb2_repeater_of_match_table[] = {
	{
		.compatible = "qcom,pm8550b-eusb2-repeater",
		.data = &pm8550b_eusb2_cfg,
	},
	{
		.compatible = "qcom,pmiv0104-eusb2-repeater",
		.data = &pmiv0104_eusb2_cfg,
	},
	{
		.compatible = "qcom,smb2360-eusb2-repeater",
		.data = &smb2360_eusb2_cfg,
	},
	{
		.compatible = "qcom,pmih010x-eusb2-repeater",
		.data = &pmih010x_eusb2_cfg,
	},
	{
		.compatible = "qcom,pmiv010x-eusb2-repeater",
		.data = &pmiv010x_eusb2_cfg,
	},
	{ },
};
MODULE_DEVICE_TABLE(of, eusb2_repeater_of_match_table);

static struct platform_driver eusb2_repeater_driver = {
	.probe		= eusb2_repeater_probe,
	.remove		= eusb2_repeater_remove,
	.driver = {
		.name	= "qcom-eusb2-repeater",
		.of_match_table = eusb2_repeater_of_match_table,
	},
};

module_platform_driver(eusb2_repeater_driver);

MODULE_DESCRIPTION("Qualcomm PMIC eUSB2 Repeater driver");
MODULE_LICENSE("GPL");
