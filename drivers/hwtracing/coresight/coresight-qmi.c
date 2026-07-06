// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#include <linux/module.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/coresight.h>

#include "coresight-qmi.h"

static LIST_HEAD(qmi_data);

/*
 * Element info to descrbe the coresight_set_etm_req_msg_v01 struct
 * which is used to encode the request.
 */
static struct qmi_elem_info coresight_set_etm_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_etm_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_set_etm_req_msg_v01,
								state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

/*
 * Element info to describe the coresight_set_etm_resp_msg_v01 struct
 * which is used to decode the response.
 */
static struct qmi_elem_info coresight_set_etm_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_set_etm_resp_msg_v01,
								resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_etr_assign_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = 4,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_etr_assign_req_msg_v01,
				      etr_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = 4,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_etr_assign_req_msg_v01,
				      subsys_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = 8,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_etr_assign_req_msg_v01,
				      buffer_base),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = 8,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_etr_assign_req_msg_v01,
				      buffer_size),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_etr_assign_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_etr_assign_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_atid_assign_req_msg_v01_ei[] = {
	{
		.data_type = QMI_STRING,
		.elem_len  = CORESIGHT_QMI_TRACE_NAME_MAX_LEN,
		.elem_size = sizeof(char),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_atid_assign_req_msg_v01,
				      name),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 8,
		.elem_size = sizeof(u8),
		.array_type  = STATIC_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_atid_assign_req_msg_v01,
				      atids),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_atid_assign_req_msg_v01,
				      num_atids),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_atid_assign_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_atid_assign_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_set_state_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_stm_set_state_req_msg_v01,
				      stm_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_set_state_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_set_state_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_set_state_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_hwe_set_state_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_stm_hwe_set_state_req_msg_v01,
				      stm_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_hwe_set_state_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_hwe_set_state_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_hwe_set_state_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_get_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_stm_get_param_req_msg_v01,
				      stm_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_stm_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_get_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_get_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_get_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_stm_get_param_resp_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_set_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_stm_set_param_req_msg_v01,
				      stm_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_stm_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_set_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_stm_set_param_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_stm_set_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_stm_set_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_trace_source_type_v01_ei[] = {
	{
		.data_type = QMI_SIGNED_4_BYTE_ENUM,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_trace_source_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = QMI_COMMON_TLV_TYPE,
		.offset    = offsetof(struct coresight_qdcp_trace_source_type_v01,
				      trace_source_type),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = QMI_COMMON_TLV_TYPE,
		.offset    = offsetof(struct coresight_qdcp_trace_source_type_v01,
				      trace_source_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_atid_set_req_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct coresight_qdcp_trace_source_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_atid_set_req_msg_v01,
				      trace_source),
		.ei_array  = coresight_qdcp_trace_source_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = QDCP_SOURCE_ATID_MAX_V01,
		.elem_size = sizeof(u8),
		.array_type  = STATIC_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_atid_set_req_msg_v01,
				      atids),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_atid_set_req_msg_v01,
				      num_atids),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_atid_set_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_atid_set_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_set_state_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_set_state_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_set_state_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_set_state_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_set_state_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_set_dataset_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_set_dataset_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_set_dataset_req_msg_v01,
				      enable_mask),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_set_dataset_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_set_dataset_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_set_dataset_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_set_reg_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_set_reg_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_set_reg_req_msg_v01,
				      reg_num),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_tp_reg_type_enum_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_set_reg_req_msg_v01,
				      reg_type),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tp_set_reg_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_set_reg_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_set_reg_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01,
				      start),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01,
				      end),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_edcr_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcr_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcr_req_msg_v01,
				      start),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcr_req_msg_v01,
				      end),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_edcr_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcr_req_msg_v01,
				      edge_type),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_edcr_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcr_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_trigger_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_trigger_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_trigger_req_msg_v01,
				      start),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_trigger_req_msg_v01,
				      end),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_param_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_tp_dsb_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_param_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_dsb_set_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_dsb_set_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_cmb_set_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_cmb_set_param_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_tp_cmb_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_cmb_set_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_cmb_set_param_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_cmb_set_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_cmb_set_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_get_dataset_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_get_dataset_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_get_dataset_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_get_dataset_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_get_dataset_resp_msg_v01,
				      supported_mask),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tp_get_dataset_resp_msg_v01,
				      enable_mask),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tp_int_test_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tp_int_test_req_msg_v01,
				      tp_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_int_test_req_msg_v01,
				      test_param),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tp_int_test_req_msg_v01,
				      param_value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info  coresight_qdcp_tp_int_test_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tp_int_test_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_trace_path_set_req_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct coresight_qdcp_trace_source_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_trace_path_set_req_msg_v01,
				      trace_source),
		.ei_array  = coresight_qdcp_trace_source_type_v01_ei,
	},
	{
		.data_type = QMI_SIGNED_4_BYTE_ENUM,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_trace_path_set_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_csr_set_reg_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_csr_set_reg_req_msg_v01,
				      csr_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_csr_set_reg_req_msg_v01,
				      offset),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_csr_set_reg_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_trace_path_set_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_trace_path_set_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_csr_set_reg_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_csr_set_reg_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_csr_get_reg_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_csr_get_reg_req_msg_v01,
				      csr_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_csr_get_reg_req_msg_v01,
				      offset),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_csr_get_reg_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_csr_get_reg_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_csr_get_reg_resp_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_set_state_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tmc_set_state_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_set_state_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_set_state_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset = offsetof(struct coresight_qdcp_tmc_set_state_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_buffer_type_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len = 1,
		.elem_size = sizeof(u64),
		.array_type = NO_ARRAY,
		.tlv_type = QMI_COMMON_TLV_TYPE,
		.offset = offsetof(struct coresight_qdcp_tmc_buffer_type_v01, paddr),
		.ei_array = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len = 1,
		.elem_size = sizeof(u64),
		.array_type = NO_ARRAY,
		.tlv_type = QMI_COMMON_TLV_TYPE,
		.offset = offsetof(struct coresight_qdcp_tmc_buffer_type_v01, iaddr),
		.ei_array = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len = 1,
		.elem_size = sizeof(u64),
		.array_type = NO_ARRAY,
		.tlv_type = QMI_COMMON_TLV_TYPE,
		.offset = offsetof(struct coresight_qdcp_tmc_buffer_type_v01, size),
		.ei_array = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len = 0,
		.elem_size = 0,
		.array_type = NO_ARRAY,
		.tlv_type = QMI_COMMON_TLV_TYPE,
		.offset = 0,
		.ei_array = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_assign_buffer_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type = NO_ARRAY,
		.tlv_type = 0x01,
		.offset = offsetof(struct coresight_qdcp_tmc_assign_buffer_req_msg_v01,
				      tmc_id),
		.ei_array = NULL,
	},
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct coresight_qdcp_tmc_buffer_type_v01),
		.array_type = NO_ARRAY,
		.tlv_type = 0x02,
		.offset = offsetof(struct coresight_qdcp_tmc_assign_buffer_req_msg_v01,
				      buffer),
		.ei_array = coresight_qdcp_tmc_buffer_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_assign_buffer_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_assign_buffer_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_begin_read_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tmc_begin_read_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_begin_read_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_begin_read_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tmc_begin_read_resp_msg_v01,
				      write_ptr),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tmc_begin_read_resp_msg_v01,
				      status),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_read_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tmc_read_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_read_req_msg_v01,
				      size),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_read_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_read_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tmc_read_resp_msg_v01,
				      size_read),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = QDCP_TMC_READ_SIZE_MAX_V01,
		.elem_size = sizeof(u8),
		.array_type  = STATIC_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tmc_read_resp_msg_v01,
				      data),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_end_read_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tmc_end_read_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_end_read_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_end_read_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_set_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tmc_set_param_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_tmc_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_set_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tmc_set_param_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_set_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_set_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_get_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tmc_get_param_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_tmc_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_get_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tmc_get_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tmc_get_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tmc_get_param_resp_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_map_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_cti_map_req_msg_v01,
				      cti_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_cti_trig_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_map_req_msg_v01,
				      type),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_cti_map_req_msg_v01,
				      trigger),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_cti_map_req_msg_v01,
				      channel),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_map_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_map_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_unmap_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_cti_unmap_req_msg_v01,
				      cti_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_cti_trig_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_unmap_req_msg_v01,
				      type),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_cti_unmap_req_msg_v01,
				      trigger),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_cti_unmap_req_msg_v01,
				      channel),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_unmap_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_unmap_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_reset_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_cti_reset_req_msg_v01,
				      cti_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_reset_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_reset_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_trigger_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_cti_trigger_req_msg_v01,
				      cti_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_cti_trig_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_trigger_req_msg_v01,
				      type),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_cti_trigger_req_msg_v01,
				      channel),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_trigger_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_trigger_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_set_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_cti_set_param_req_msg_v01,
				      cti_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_cti_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_set_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_cti_set_param_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_set_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_set_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_get_param_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_cti_get_param_req_msg_v01,
				      cti_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_cti_param_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_get_param_req_msg_v01,
				      param_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_cti_get_param_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_cti_get_param_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_cti_get_param_resp_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_state_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_state_req_msg_v01,
				      tgu_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_state_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_state_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_state_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_group_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_group_req_msg_v01,
				      tgu_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_group_req_msg_v01,
				      group),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_group_req_msg_v01,
				      reg),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_group_req_msg_v01,
				      step),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x05,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_group_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_group_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_group_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_condition_decode_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_decode_req_msg_v01,
				      tgu_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_decode_req_msg_v01,
				      decode),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_decode_req_msg_v01,
				      step),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_decode_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_condition_decode_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_decode_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_condition_select_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_select_req_msg_v01,
				      tgu_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_select_req_msg_v01,
				      select),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_select_req_msg_v01,
				      step),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x04,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_select_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_condition_select_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_condition_select_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_counter_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_counter_req_msg_v01,
				      tgu_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_counter_req_msg_v01,
				      step),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_counter_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_counter_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_counter_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_timer_req_msg_v01_ei[] = {
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_timer_req_msg_v01,
				      tgu_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_1_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u8),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_timer_req_msg_v01,
				      step),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_UNSIGNED_4_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u32),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_timer_req_msg_v01,
				      value),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_tgu_set_timer_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_tgu_set_timer_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_trace_etr_assign_req_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct coresight_qdcp_trace_source_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x01,
		.offset    = offsetof(struct coresight_qdcp_trace_etr_assign_req_msg_v01,
				      trace_source),
		.ei_array  = coresight_qdcp_trace_source_type_v01_ei,
	},
	{
		.data_type = QMI_UNSIGNED_8_BYTE,
		.elem_len  = 1,
		.elem_size = sizeof(u64),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset    = offsetof(struct coresight_qdcp_trace_etr_assign_req_msg_v01,
				      tmc_id),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_SIGNED_4_BYTE_ENUM,
		.elem_len  = 1,
		.elem_size = sizeof(enum coresight_qdcp_state_enum_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x03,
		.offset    = offsetof(struct coresight_qdcp_trace_etr_assign_req_msg_v01,
				      state),
		.ei_array  = NULL,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset    = 0,
		.ei_array  = NULL,
	},
};

static struct qmi_elem_info coresight_qdcp_trace_etr_assign_resp_msg_v01_ei[] = {
	{
		.data_type = QMI_STRUCT,
		.elem_len  = 1,
		.elem_size = sizeof(struct qmi_response_type_v01),
		.array_type  = NO_ARRAY,
		.tlv_type  = 0x02,
		.offset = offsetof(struct coresight_qdcp_trace_etr_assign_resp_msg_v01,
				      resp),
		.ei_array  = qmi_response_type_v01_ei,
	},
	{
		.data_type = QMI_EOTI,
		.elem_len  = 0,
		.elem_size = 0,
		.array_type  = NO_ARRAY,
		.tlv_type  = 0,
		.offset = 0,
		.ei_array  = NULL,
	},
};

static int service_coresight_qmi_new_server(struct qmi_handle *qmi,
		struct qmi_service *svc)
{
	struct qmi_data *data = container_of(qmi,
					struct qmi_data, handle);

	data->s_addr.sq_family = AF_QIPCRTR;
	data->s_addr.sq_node = svc->node;
	data->s_addr.sq_port = svc->port;
	data->service_connected = true;
	pr_info("Connection established between QMI handle and %d service\n",
		data->connection.qmi_id);

	return 0;
}

static void service_coresight_qmi_del_server(struct qmi_handle *qmi,
		struct qmi_service *svc)
{
	struct qmi_data *data = container_of(qmi,
					struct qmi_data, handle);
	data->service_connected = false;
	pr_info("Connection disconnected between QMI handle and %d service\n",
		data->connection.qmi_id);
}

static struct qmi_ops server_ops = {
	.new_server = service_coresight_qmi_new_server,
	.del_server = service_coresight_qmi_del_server,
};

static int coresight_qmi_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *node = pdev->dev.of_node;
	struct device_node *child_node;
	int ret;

	/**
	 * Get the instance id and service id of the QMI service connection
	 * from DT node. Creates QMI handle and register new lookup for each
	 * QMI connection.
	 */
	for_each_available_child_of_node(node, child_node) {
		struct qmi_data *data;

		data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
		if (!data) {
			of_node_put(child_node);
			return -ENOMEM;
		}

		ret = of_property_read_u32(child_node, "qmi-id", &data->connection.qmi_id);
		if (ret) {
			of_node_put(child_node);
			return ret;
		}

		ret = of_property_read_u32(child_node, "service-id", &data->connection.service_id);
		if (ret) {
			of_node_put(child_node);
			return ret;
		}

		ret = qmi_handle_init(&data->handle,
				CORESIGHT_QMI_MAX_MSG_LEN,
				&server_ops, NULL);
		if (ret < 0) {
			dev_err(dev, "qmi client init failed ret:%d\n", ret);
			of_node_put(child_node);
			return ret;
		}

		qmi_add_lookup(&data->handle,
				data->connection.service_id,
				CORESIGHT_QMI_VERSION,
				data->connection.qmi_id);

		list_add(&data->node, &qmi_data);
	}

	return 0;
}

/**
 * coresight_get_qmi_data() - Get the qmi data struct from qmi_data
 * @id:	instance id to get the qmi data
 *
 * Return: qmi data struct on success, NULL on failure.
 */
static struct qmi_data *coresight_get_qmi_data(int id)
{
	struct qmi_data *data;

	list_for_each_entry(data, &qmi_data, node) {
		if (data->connection.qmi_id == id)
			return data;
	}

	return NULL;
}

bool is_qdcp_service_connected(void)
{
	struct qmi_data *data;

	data = coresight_get_qmi_data(CORESIGHT_QMI_INSTANCE_QECP_V01);
	if (!data)
		return false;

	if (!data->service_connected)
		return false;

	return true;
}
EXPORT_SYMBOL_GPL(is_qdcp_service_connected);

/**
 * coresight_send_qmi_request() - Send a QMI message to remote subsystem
 * @instance_id:	QMI Instance id of the remote subsystem
 * @msg_id:	message id of the request
 * @resp_ei:	description of how to decode a matching response
 * @req_ei:	description of how to encode a matching request
 * @resp:	pointer to the object to decode the response info
 * @req:	pointer to the object to encode the request info
 * @len:	max length of the QMI message
 *
 * Return: 0 on success, negative errno on failure.
 */
static int coresight_send_qmi_request(int instance_id, int msg_id, struct qmi_elem_info *resp_ei,
			struct qmi_elem_info *req_ei, void *resp, void *req, int len)
{
	struct qmi_txn txn;
	int ret;
	struct qmi_data *data;

	data = coresight_get_qmi_data(instance_id);
	if (!data) {
		pr_err("No QMI data for QMI service!\n");
		return -EINVAL;
	}

	if (!data->service_connected) {
		pr_err("QMI service not connected!\n");
		return -EINVAL;
	}

	ret = qmi_txn_init(&data->handle, &txn,
			resp_ei,
			resp);

	if (ret < 0) {
		pr_err("QMI tx init failed , ret:%d\n", ret);
		return ret;
	}

	ret = qmi_send_request(&data->handle, &data->s_addr,
			&txn, msg_id,
			len,
			req_ei,
			req);

	if (ret < 0) {
		pr_err("QMI send ACK failed, ret:%d\n", ret);
		qmi_txn_cancel(&txn);
		return ret;
	}

	ret = qmi_txn_wait(&txn, msecs_to_jiffies(TIMEOUT_MS));
	if (ret < 0) {
		pr_err("QMI qmi txn wait failed, ret:%d\n", ret);
		return ret;
	}

	return 0;
}

int coresight_qmi_remote_etm_enable(u32 qmi_id)
{
	struct coresight_set_etm_req_msg_v01 req = {};
	struct coresight_set_etm_resp_msg_v01 resp = { { 0, 0 } };
	int ret = 0;

	req.state = CORESIGHT_ETM_STATE_ENABLED_V01;

	ret = coresight_send_qmi_request(qmi_id, CORESIGHT_QMI_SET_ETM_REQ_V01,
			coresight_set_etm_resp_msg_v01_ei,
			coresight_set_etm_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_SET_ETM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_remote_etm_enable);

void coresight_qmi_remote_etm_disable(u32 qmi_id)
{
	struct coresight_set_etm_req_msg_v01 req = {};
	struct coresight_set_etm_resp_msg_v01 resp = { { 0, 0 } };
	int ret = 0;

	req.state = CORESIGHT_ETM_STATE_DISABLED_V01;

	ret = coresight_send_qmi_request(qmi_id, CORESIGHT_QMI_SET_ETM_REQ_V01,
			coresight_set_etm_resp_msg_v01_ei,
			coresight_set_etm_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_SET_ETM_REQ_MAX_LEN);

	if (ret)
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01)
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);

}
EXPORT_SYMBOL_GPL(coresight_qmi_remote_etm_disable);

int coresight_qmi_etr_assign(u32 qmi_id, struct coresight_etr_assign_req_msg_v01 *req)
{
	struct coresight_etr_assign_resp_msg_v01 resp = { { 0, 0 } };
	int ret = 0;

	ret = coresight_send_qmi_request(qmi_id, CORESIGHT_QMI_ETR_ASSIGN_REQ_V01,
			coresight_etr_assign_resp_msg_v01_ei,
			coresight_etr_assign_req_msg_v01_ei,
			&resp, req, CORESIGHT_QMI_ETR_ASSIGN_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_etr_assign);

int coresight_qmi_assign_atid(u32 qmi_id,
		struct coresight_atid_assign_req_msg_v01 *req)
{
	struct coresight_atid_assign_resp_msg_v01 resp = { { 0, 0 } };
	int ret = 0;

	ret = coresight_send_qmi_request(qmi_id, CORESIGHT_QMI_ATID_ASSIGN_V01,
			coresight_atid_assign_resp_msg_v01_ei,
			coresight_atid_assign_req_msg_v01_ei,
			&resp, req, CORESIGHT_QMI_ATID_ASSIGN_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_assign_atid);

int coresight_qmi_stm_enable(u64 stm_id)
{
	struct coresight_qdcp_stm_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_SET_STATE_REQ_V01,
			coresight_qdcp_stm_set_state_resp_msg_v01_ei,
			coresight_qdcp_stm_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_enable);

int coresight_qmi_stm_disable(u64 stm_id)
{
	struct coresight_qdcp_stm_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_SET_STATE_REQ_V01,
			coresight_qdcp_stm_set_state_resp_msg_v01_ei,
			coresight_qdcp_stm_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_disable);

int coresight_qmi_stm_hwevent_enable(u64 stm_id)
{
	struct coresight_qdcp_stm_hwe_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_REQ_V01,
			coresight_qdcp_stm_hwe_set_state_resp_msg_v01_ei,
			coresight_qdcp_stm_hwe_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_hwevent_enable);

int coresight_qmi_stm_hwevent_disable(u64 stm_id)
{
	struct coresight_qdcp_stm_hwe_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_REQ_V01,
			coresight_qdcp_stm_hwe_set_state_resp_msg_v01_ei,
			coresight_qdcp_stm_hwe_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_hwevent_disable);

int coresight_qmi_stm_port_enable(u64 stm_id, u32 stmsper)
{
	struct coresight_qdcp_stm_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_param_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.param_id = CORESIGHT_QDCP_STM_PORTENABLE_V01;
	req.value = stmsper;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_V01,
			coresight_qdcp_stm_set_param_resp_msg_v01_ei,
			coresight_qdcp_stm_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_port_enable);

int coresight_qmi_stm_port_disable(u64 stm_id)
{
	struct coresight_qdcp_stm_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_param_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.param_id = CORESIGHT_QDCP_STM_PORTENABLE_V01;
	req.value = 0;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_V01,
			coresight_qdcp_stm_set_param_resp_msg_v01_ei,
			coresight_qdcp_stm_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_port_disable);

int coresight_qmi_stm_port_select(u64 stm_id, u32 stmspscr)
{
	struct coresight_qdcp_stm_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_stm_set_param_resp_msg_v01 resp = {};
	int ret = 0;

	req.stm_id = stm_id;
	req.param_id = CORESIGHT_QDCP_STM_PORTSEL_V01;
	req.value = stmspscr;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_V01,
			coresight_qdcp_stm_set_param_resp_msg_v01_ei,
			coresight_qdcp_stm_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_port_select);

int coresight_qmi_qdcp_set_atid(enum  coresight_qdcp_trace_source_enum_type_v01 trace_source,
			u64 trace_source_id, u8 *atid, u8 num_atids)
{
	struct coresight_qdcp_atid_set_req_msg_v01 req = {};
	struct coresight_qdcp_atid_set_resp_msg_v01 resp = {};
	int ret = 0;

	if (!atid || num_atids == 0 || num_atids > sizeof(req.atids))
		return -EINVAL;

	req.trace_source.trace_source_type = trace_source;
	req.trace_source.trace_source_id = trace_source_id;
	memcpy(&req.atids, atid, num_atids);
	req.num_atids = num_atids;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_ATID_SET_REQ_V01,
			coresight_qdcp_atid_set_resp_msg_v01_ei,
			coresight_qdcp_atid_set_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_ATID_SET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_qdcp_set_atid);

int coresight_qmi_stm_get_param_value(u64 stm_id,
		enum coresight_qdcp_stm_param_enum_type_v01 param_id,
		u32 *value)
{
	struct coresight_qdcp_stm_get_param_req_msg_v01 req = {};
	struct coresight_qdcp_stm_get_param_resp_msg_v01 resp = {};
	int ret;

	req.stm_id = stm_id;
	req.param_id = param_id;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_STM_GET_PARAM_REQ_V01,
			coresight_qdcp_stm_get_param_resp_msg_v01_ei,
			coresight_qdcp_stm_get_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_STM_GET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	*value = resp.value;

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_stm_get_param_value);

int coresight_qmi_tpdm_enable(u64 tpdm_id)
{
	struct coresight_qdcp_tp_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_tp_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.tp_id = tpdm_id;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_SET_STATE_REQ_V01,
			coresight_qdcp_tp_set_state_resp_msg_v01_ei,
			coresight_qdcp_tp_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_enable);

int coresight_qmi_tpdm_disable(u64 tpdm_id)
{
	struct coresight_qdcp_tp_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_tp_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.tp_id = tpdm_id;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_SET_STATE_REQ_V01,
			coresight_qdcp_tp_set_state_resp_msg_v01_ei,
			coresight_qdcp_tp_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_disable);

int coresight_qmi_tpdm_enable_dataset(u64 tpdm_id, u32 enable_mask)
{
	struct coresight_qdcp_tp_set_dataset_req_msg_v01 req = {};
	struct coresight_qdcp_tp_set_dataset_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.enable_mask = enable_mask;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_SET_DATASET_REQ_V01,
			coresight_qdcp_tp_set_dataset_resp_msg_v01_ei,
			coresight_qdcp_tp_set_dataset_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_SET_DATASET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_enable_dataset);

int coresight_qmi_tpdm_get_supported_dataset(u64 tpdm_id)
{
	struct coresight_qdcp_tp_get_dataset_req_msg_v01 req = {};
	struct coresight_qdcp_tp_get_dataset_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_GET_DATASET_REQ_V01,
			coresight_qdcp_tp_get_dataset_resp_msg_v01_ei,
			coresight_qdcp_tp_get_dataset_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_GET_DATASET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return resp.supported_mask;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_get_supported_dataset);

int coresight_qmi_tpdm_get_enabled_dataset(u64 tpdm_id)
{
	struct coresight_qdcp_tp_get_dataset_req_msg_v01 req = {};
	struct coresight_qdcp_tp_get_dataset_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_GET_DATASET_REQ_V01,
			coresight_qdcp_tp_get_dataset_resp_msg_v01_ei,
			coresight_qdcp_tp_get_dataset_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_GET_DATASET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return resp.enable_mask;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_get_enabled_dataset);

int coresight_qmi_tpdm_disable_dataset(u64 tpdm_id, u8 enable_mask)
{
	struct coresight_qdcp_tp_set_dataset_req_msg_v01 req = {};
	struct coresight_qdcp_tp_set_dataset_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.enable_mask = enable_mask;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_SET_DATASET_REQ_V01,
			coresight_qdcp_tp_set_dataset_resp_msg_v01_ei,
			coresight_qdcp_tp_set_dataset_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_SET_DATASET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_disable_dataset);

int coresight_qmi_tpdm_set_reg(u64 tpdm_id, u32 reg_num,
			enum coresight_qdcp_tp_reg_type_enum_v01 reg_type, u32 value)
{
	struct coresight_qdcp_tp_set_reg_req_msg_v01 req = {};
	struct coresight_qdcp_tp_set_reg_resp_msg_v01 resp = {};
	int ret;

	if (!value)
		return 0;

	req.tp_id = tpdm_id;
	req.reg_num = reg_num;
	req.reg_type = reg_type;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_SET_REG_REQ_V01,
			coresight_qdcp_tp_set_reg_resp_msg_v01_ei,
			coresight_qdcp_tp_set_reg_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_SET_REG_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_set_reg);

int coresight_qmi_tpdm_dsb_edcmr_enable(u64 tpdm_id, u32 start, u32 end)
{
	struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01 req = {};
	struct coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.start = start;
	req.end = end;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_REQ_V01,
			coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01_ei,
			coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_dsb_edcmr_enable);

int coresight_qmi_tpdm_dsb_edcmr_disable(u64 tpdm_id, u32 start, u32 end)
{
	struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01 req = {};
	struct coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.start = start;
	req.end = end;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_REQ_V01,
			coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01_ei,
			coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_dsb_edcmr_disable);

int coresight_qmi_tpdm_set_dsb_edcr(u64 tpdm_id, u32 start, u32 end,
			enum coresight_qdcp_edcr_enum_type_v01 edge_type)
{
	struct coresight_qdcp_tp_dsb_set_edcr_req_msg_v01 req = {};
	struct coresight_qdcp_tp_dsb_set_edcr_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.start = start;
	req.end = end;
	req.edge_type = edge_type;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCR_REQ_V01,
			coresight_qdcp_tp_dsb_set_edcr_resp_msg_v01_ei,
			coresight_qdcp_tp_dsb_set_edcr_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCR_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_set_dsb_edcr);

int coresight_qmi_tpdm_dsb_trigger_enable(u64 tpdm_id, u32 start, u32 end)
{
	struct coresight_qdcp_tp_dsb_set_trigger_req_msg_v01 req = {};
	struct coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.start = start;
	req.end = end;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_REQ_V01,
			coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01_ei,
			coresight_qdcp_tp_dsb_set_trigger_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_dsb_trigger_enable);

int coresight_qmi_tpdm_dsb_trigger_disable(u64 tpdm_id, u32 start, u32 end)
{
	struct coresight_qdcp_tp_dsb_set_trigger_req_msg_v01 req = {};
	struct coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.start = start;
	req.end = end;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_REQ_V01,
			coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01_ei,
			coresight_qdcp_tp_dsb_set_trigger_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_dsb_trigger_disable);

int coresight_qmi_tpdm_set_dsb_param(u64 tpdm_id,
			enum coresight_qdcp_tp_dsb_param_enum_type_v01 param_id, u32 value)
{
	struct coresight_qdcp_tp_dsb_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_tp_dsb_set_param_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.param_id = param_id;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_DSB_SET_PARAM_REQ_V01,
			coresight_qdcp_tp_dsb_set_param_resp_msg_v01_ei,
			coresight_qdcp_tp_dsb_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_DSB_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_set_dsb_param);

int coresight_qmi_tpdm_set_cmb_param(u64 tpdm_id,
			enum coresight_qdcp_tp_cmb_param_enum_type_v01 param_id, u32 value)
{
	struct coresight_qdcp_tp_cmb_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_tp_cmb_set_param_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.param_id = param_id;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_CMB_SET_PARAM_REQ_V01,
			coresight_qdcp_tp_cmb_set_param_resp_msg_v01_ei,
			coresight_qdcp_tp_cmb_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_CMB_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_set_cmb_param);

int coresight_qmi_tpdm_integration_test(u64 tpdm_id, u32 test_param, u32 param_value)
{
	struct coresight_qdcp_tp_int_test_req_msg_v01 req = {};
	struct coresight_qdcp_tp_int_test_resp_msg_v01 resp = {};
	int ret;

	req.tp_id = tpdm_id;
	req.test_param = test_param;
	req.param_value = param_value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TP_INT_TEST_REQ_V01,
			coresight_qdcp_tp_int_test_resp_msg_v01_ei,
			coresight_qdcp_tp_int_test_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TP_INT_TEST_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tpdm_integration_test);

int coresight_qmi_trace_path_set(
			enum coresight_qdcp_trace_source_enum_type_v01 source_type,
			u64 trace_source_id, enum coresight_qdcp_state_enum_type_v01 state)
{
	struct coresight_qdcp_trace_path_set_req_msg_v01 req = {};
	struct coresight_qdcp_trace_path_set_resp_msg_v01 resp = {};
	int ret = 0;

	req.trace_source.trace_source_type = source_type;
	req.trace_source.trace_source_id = trace_source_id;
	req.state = state;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TRACE_PATH_SET_REQ_V01,
			coresight_qdcp_trace_path_set_resp_msg_v01_ei,
			coresight_qdcp_trace_path_set_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TRACE_PATH_SET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_trace_path_set);

int coresight_qmi_csr_set_reg(u64 csr_id, u32 offset, u32 value)
{
	struct coresight_qdcp_csr_set_reg_req_msg_v01 req = {};
	struct coresight_qdcp_csr_set_reg_resp_msg_v01 resp = {};
	int ret;

	req.csr_id = csr_id;
	req.offset = offset;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CSR_SET_REG_REQ_V01,
			coresight_qdcp_csr_set_reg_resp_msg_v01_ei,
			coresight_qdcp_csr_set_reg_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CSR_SET_REG_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_csr_set_reg);

int coresight_qmi_csr_get_reg(u64 csr_id, u32 offset, u32 *value)
{
	struct coresight_qdcp_csr_get_reg_req_msg_v01 req = {};
	struct coresight_qdcp_csr_get_reg_resp_msg_v01 resp = {};
	int ret;

	req.csr_id = csr_id;
	req.offset = offset;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CSR_GET_REG_REQ_V01,
			coresight_qdcp_csr_get_reg_resp_msg_v01_ei,
			coresight_qdcp_csr_get_reg_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CSR_GET_REG_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	*value = resp.value;
	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_csr_get_reg);

int coresight_qmi_tmc_enable(u64 tmc_id)
{
	struct coresight_qdcp_tmc_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_tmc_set_state_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;
	req.state = CORESIGHT_QDCP_STATE_ENABLED_V01;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_SET_STATE_REQ_V01,
			coresight_qdcp_tmc_set_state_resp_msg_v01_ei,
			coresight_qdcp_tmc_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_enable);

int coresight_qmi_tmc_disable(u64 tmc_id)
{
	struct coresight_qdcp_tmc_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_tmc_set_state_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;
	req.state = CORESIGHT_QDCP_STATE_DISABLED_V01;
	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_SET_STATE_REQ_V01,
			coresight_qdcp_tmc_set_state_resp_msg_v01_ei,
			coresight_qdcp_tmc_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_disable);

int coresight_qmi_tmc_assign_buffer(u64 tmc_id, u64 paddr, u64 iaddr, u64 size)
{
	struct coresight_qdcp_tmc_assign_buffer_req_msg_v01  req = {};
	struct coresight_qdcp_tmc_assign_buffer_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;
	req.buffer.paddr = paddr;
	req.buffer.iaddr = iaddr;
	req.buffer.size = size;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_ASSIGN_BUFFER_REQ_V01,
			coresight_qdcp_tmc_assign_buffer_resp_msg_v01_ei,
			coresight_qdcp_tmc_assign_buffer_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_ASSIGN_BUFFER_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_assign_buffer);

int coresight_qmi_tmc_begin_read(u64 tmc_id)
{
	struct coresight_qdcp_tmc_begin_read_req_msg_v01 req = {};
	struct coresight_qdcp_tmc_begin_read_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_BEGIN_READ_REQ_V01,
			coresight_qdcp_tmc_begin_read_resp_msg_v01_ei,
			coresight_qdcp_tmc_begin_read_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_BEGIN_READ_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_begin_read);

static struct coresight_qdcp_tmc_read_resp_msg_v01 read_resp = {};

int coresight_qmi_tmc_read(u64 tmc_id, u8 *data, u32 size, u32 *size_read)
{
	struct coresight_qdcp_tmc_read_req_msg_v01 req = {};
	int ret;

	req.tmc_id = tmc_id;
	req.size = size;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_READ_REQ_V01,
			coresight_qdcp_tmc_read_resp_msg_v01_ei,
			coresight_qdcp_tmc_read_req_msg_v01_ei,
			&read_resp, &req, CORESIGHT_QMI_QDCP_TMC_READ_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (read_resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, read_resp.resp.error);
		return -EINVAL;
	}

	*size_read = read_resp.size_read;

	if (*size_read > 0)
		memcpy(data, (char *)read_resp.data, *size_read);

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_read);

int coresight_qmi_tmc_end_read(u64 tmc_id)
{
	struct coresight_qdcp_tmc_end_read_req_msg_v01 req = {};
	struct coresight_qdcp_tmc_end_read_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_END_READ_REQ_V01,
			coresight_qdcp_tmc_end_read_resp_msg_v01_ei,
			coresight_qdcp_tmc_end_read_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_END_READ_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_end_read);

int coresight_qmi_tmc_set_param(u64 tmc_id,
				enum coresight_qdcp_tmc_param_enum_type_v01 param_id, u32 value)
{
	struct coresight_qdcp_tmc_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_tmc_set_param_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;
	req.param_id = param_id;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_SET_PARAM_REQ_V01,
			coresight_qdcp_tmc_set_param_resp_msg_v01_ei,
			coresight_qdcp_tmc_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_set_param);

int coresight_qmi_tmc_get_param(u64 tmc_id,
			enum coresight_qdcp_tmc_param_enum_type_v01 param_id, u64 *value)
{
	struct coresight_qdcp_tmc_get_param_req_msg_v01 req = {};
	struct coresight_qdcp_tmc_get_param_resp_msg_v01 resp = {};
	int ret;

	req.tmc_id = tmc_id;
	req.param_id = param_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TMC_GET_PARAM_REQ_V01,
			coresight_qdcp_tmc_get_param_resp_msg_v01_ei,
			coresight_qdcp_tmc_get_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TMC_GET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	*value = resp.value;

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tmc_get_param);

int coresight_qmi_cti_map(u64 cti_id, enum coresight_qdcp_cti_trig_type_v01 type,
		u8 trigger, u8 channel)
{
	struct coresight_qdcp_cti_map_req_msg_v01 req = {};
	struct coresight_qdcp_cti_map_resp_msg_v01 resp = {};
	int ret;

	req.cti_id = cti_id;
	req.type = type;
	req.trigger = trigger;
	req.channel = channel;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CTI_MAP_REQ_V01,
			coresight_qdcp_cti_map_resp_msg_v01_ei,
			coresight_qdcp_cti_map_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CTI_MAP_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_cti_map);

int coresight_qmi_cti_unmap(u64 cti_id, enum coresight_qdcp_cti_trig_type_v01 type,
			u8 trigger, u8 channel)
{
	struct coresight_qdcp_cti_unmap_req_msg_v01 req = {};
	struct coresight_qdcp_cti_unmap_resp_msg_v01 resp = {};
	int ret;

	req.cti_id = cti_id;
	req.type = type;
	req.trigger = trigger;
	req.channel = channel;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CTI_UNMAP_REQ_V01,
			coresight_qdcp_cti_unmap_resp_msg_v01_ei,
			coresight_qdcp_cti_unmap_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CTI_UNMAP_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_cti_unmap);

int coresight_qmi_cti_reset(u64 cti_id)
{
	struct coresight_qdcp_cti_reset_req_msg_v01 req = {};
	struct coresight_qdcp_cti_reset_resp_msg_v01 resp = {};
	int ret;

	req.cti_id = cti_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CTI_RESET_REQ_V01,
			coresight_qdcp_cti_reset_resp_msg_v01_ei,
			coresight_qdcp_cti_reset_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CTI_RESET_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_cti_reset);

int coresight_qmi_cti_trigger(u64 cti_id, enum coresight_qdcp_cti_trig_type_v01 type, u8 channel)
{
	struct coresight_qdcp_cti_trigger_req_msg_v01 req = {};
	struct coresight_qdcp_cti_trigger_resp_msg_v01 resp = {};
	int ret;

	req.cti_id = cti_id;
	req.type = type;
	req.channel = channel;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CTI_TRIGGER_REQ_V01,
			coresight_qdcp_cti_trigger_resp_msg_v01_ei,
			coresight_qdcp_cti_trigger_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CTI_TRIGGER_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_cti_trigger);

int coresight_qmi_cti_set_param(u64 cti_id, enum coresight_qdcp_cti_param_enum_type_v01 param_id,
			u32 value)
{
	struct coresight_qdcp_cti_set_param_req_msg_v01 req = {};
	struct coresight_qdcp_cti_set_param_resp_msg_v01 resp = {};
	int ret;

	req.cti_id = cti_id;
	req.param_id = param_id;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CTI_SET_PARAM_REQ_V01,
			coresight_qdcp_cti_set_param_resp_msg_v01_ei,
			coresight_qdcp_cti_set_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CTI_SET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_cti_set_param);

int coresight_qmi_cti_get_param(u64 cti_id,
		enum coresight_qdcp_cti_param_enum_type_v01 param_id, u32 *value)
{
	struct coresight_qdcp_cti_get_param_req_msg_v01 req = {};
	struct coresight_qdcp_cti_get_param_resp_msg_v01 resp = {};
	int ret;

	req.cti_id = cti_id;
	req.param_id = param_id;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_CTI_GET_PARAM_REQ_V01,
			coresight_qdcp_cti_get_param_resp_msg_v01_ei,
			coresight_qdcp_cti_get_param_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_CTI_GET_PARAM_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	*value = resp.value;

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_cti_get_param);

int coresight_qmi_tgu_set_state(u64 tgu_id, enum coresight_qdcp_state_enum_type_v01 state)
{
	struct coresight_qdcp_tgu_set_state_req_msg_v01 req = {};
	struct coresight_qdcp_tgu_set_state_resp_msg_v01 resp = {};
	int ret = 0;

	req.tgu_id = tgu_id;
	req.state = state;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TGU_SET_STATE_REQ_V01,
			coresight_qdcp_tgu_set_state_resp_msg_v01_ei,
			coresight_qdcp_tgu_set_state_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TGU_SET_STATE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tgu_set_state);

int coresight_qmi_tgu_set_group(u64 tgu_id, u8 group, u8 reg, u8 step, u32 value)
{
	struct coresight_qdcp_tgu_set_group_req_msg_v01 req = {};
	struct coresight_qdcp_tgu_set_group_resp_msg_v01 resp = {};
	int ret = 0;

	req.tgu_id = tgu_id;
	req.group = group;
	req.reg = reg;
	req.step = step;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TGU_SET_GROUP_REQ_V01,
			coresight_qdcp_tgu_set_group_resp_msg_v01_ei,
			coresight_qdcp_tgu_set_group_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TGU_SET_GROUP_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tgu_set_group);

int coresight_qmi_tgu_set_condition_decode(u64 tgu_id, u8 decode, u8 step, u32 value)
{
	struct coresight_qdcp_tgu_set_condition_decode_req_msg_v01 req = {};
	struct coresight_qdcp_tgu_set_condition_decode_resp_msg_v01 resp = {};
	int ret = 0;

	req.tgu_id = tgu_id;
	req.decode = decode;
	req.step = step;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_DECODE_REQ_V01,
			coresight_qdcp_tgu_set_condition_decode_resp_msg_v01_ei,
			coresight_qdcp_tgu_set_condition_decode_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_DECODE_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tgu_set_condition_decode);

int coresight_qmi_tgu_set_condition_select(u64 tgu_id, u8 select, u8 step, u32 value)
{
	struct coresight_qdcp_tgu_set_condition_select_req_msg_v01 req = {};
	struct coresight_qdcp_tgu_set_condition_select_resp_msg_v01 resp = {};
	int ret = 0;

	req.tgu_id = tgu_id;
	req.select = select;
	req.step = step;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_SELECT_REQ_V01,
			coresight_qdcp_tgu_set_condition_select_resp_msg_v01_ei,
			coresight_qdcp_tgu_set_condition_select_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_SELECT_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tgu_set_condition_select);

int coresight_qmi_tgu_set_counter(u64 tgu_id, u8 step, u32 value)
{
	struct coresight_qdcp_tgu_set_counter_req_msg_v01 req = {};
	struct coresight_qdcp_tgu_set_counter_resp_msg_v01 resp = {};
	int ret = 0;

	req.tgu_id = tgu_id;
	req.step = step;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TGU_SET_COUNTER_REQ_V01,
			coresight_qdcp_tgu_set_counter_resp_msg_v01_ei,
			coresight_qdcp_tgu_set_counter_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TGU_SET_COUNTER_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tgu_set_counter);

int coresight_qmi_tgu_set_timer(u64 tgu_id, u8 step, u32 value)
{
	struct coresight_qdcp_tgu_set_timer_req_msg_v01 req = {};
	struct coresight_qdcp_tgu_set_timer_resp_msg_v01 resp = {};
	int ret = 0;

	req.tgu_id = tgu_id;
	req.step = step;
	req.value = value;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TGU_SET_TIMER_REQ_V01,
			coresight_qdcp_tgu_set_timer_resp_msg_v01_ei,
			coresight_qdcp_tgu_set_timer_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TGU_SET_TIMER_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_tgu_set_timer);

int coresight_qmi_trace_etr_assign(enum coresight_qdcp_trace_source_enum_type_v01 source_type,
						u64 trace_source_id, u64 tmc_id,
						enum coresight_qdcp_state_enum_type_v01 state)
{
	struct coresight_qdcp_trace_etr_assign_req_msg_v01 req = {};
	struct coresight_qdcp_trace_etr_assign_resp_msg_v01 resp = {};
	int ret = 0;

	req.trace_source.trace_source_type = source_type;
	req.trace_source.trace_source_id = trace_source_id;
	req.tmc_id = tmc_id;
	req.state = state;

	ret = coresight_send_qmi_request(CORESIGHT_QMI_INSTANCE_QECP_V01,
			CORESIGHT_QMI_QDCP_TRACE_ETR_ASSIGN_REQ_V01,
			coresight_qdcp_trace_etr_assign_resp_msg_v01_ei,
			coresight_qdcp_trace_etr_assign_req_msg_v01_ei,
			&resp, &req, CORESIGHT_QMI_QDCP_TRACE_ETR_ASSIGN_REQ_MAX_LEN);

	if (ret) {
		pr_err("%s: Failed to send QMI request (ret=%d)\n", __func__, ret);
		return ret;
	}

	if (resp.resp.result != QMI_RESULT_SUCCESS_V01) {
		pr_err("%s: QMI response error (code=0x%x)\n", __func__, resp.resp.error);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(coresight_qmi_trace_etr_assign);

static void coresight_qmi_remove(struct platform_device *pdev)
{
	struct qmi_data *data;

	list_for_each_entry(data, &qmi_data, node) {
		qmi_handle_release(&data->handle);
		list_del(&data->node);
	}
}

static const struct of_device_id coresight_qmi_match[] = {
	{.compatible = "qcom,coresight-qmi"},
	{}
};

static struct platform_driver coresight_qmi_driver = {
	.probe          = coresight_qmi_probe,
	.remove         = coresight_qmi_remove,
	.driver         = {
		.name   = "coresight-qmi",
		.of_match_table = coresight_qmi_match,
	},
};

static int __init coresight_qmi_init(void)
{
	return platform_driver_register(&coresight_qmi_driver);
}
module_init(coresight_qmi_init);

static void __exit coresight_qmi_exit(void)
{
	platform_driver_unregister(&coresight_qmi_driver);
}
module_exit(coresight_qmi_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("CoreSight QMI driver");
