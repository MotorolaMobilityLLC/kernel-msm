// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <ufs/ufshcd.h>
#include <ufs/ufshcd-crypto.h>
#include <ufs/ufshcd-crypto-qti.h>
#include "ufs-qcom.h"
#include <soc/qcom/ice.h>

/**
 * ufshcd_hba_init_crypto_capabilities - Read crypto capabilities, init crypto
 *					 fields in hba
 * @hba: Per adapter instance
 *
 * Return: 0 if crypto was initialized or is not supported, else a -errno value.
 */
int ufshcd_qti_hba_init_crypto_capabilities(struct ufs_hba *hba)
{
	return 0;
}
EXPORT_SYMBOL_GPL(ufshcd_qti_hba_init_crypto_capabilities);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("UFS Crypto ops QTI implementation");
