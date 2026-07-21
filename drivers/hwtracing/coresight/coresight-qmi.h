/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#ifndef _CORESIGHT_QMI_H
#define _CORESIGHT_QMI_H

#include <linux/soc/qcom/qmi.h>

#define CORESIGHT_QMI_VERSION			1

#define CORESIGHT_QMI_SET_ETM_REQ_V01		0x002C
#define CORESIGHT_QMI_SET_ETM_RESP_V01		0x002C
#define CORESIGHT_QMI_ETR_ASSIGN_REQ_V01	0x0042
#define CORESIGHT_QMI_ETR_ASSIGN_RESP_V01	0x0042
#define CORESIGHT_QMI_ATID_ASSIGN_V01		0x0044

/* QDCP for STM */
#define CORESIGHT_QMI_QDCP_STM_SET_STATE_REQ_V01 0x0003
#define CORESIGHT_QMI_QDCP_STM_SET_STATE_RESP_V01 0x0003
#define CORESIGHT_QMI_QDCP_STM_GET_STATE_REQ_V01 0x0004
#define CORESIGHT_QMI_QDCP_STM_GET_STATE_RESP_V01 0x0004
#define CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_REQ_V01 0x0005
#define CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_RESP_V01 0x0005
#define CORESIGHT_QMI_QDCP_STM_HWE_GET_STATE_REQ_V01 0x0006
#define CORESIGHT_QMI_QDCP_STM_HWE_GET_STATE_RESP_V01 0x0006
#define CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_V01 0x0007
#define CORESIGHT_QMI_QDCP_STM_SET_PARAM_RESP_V01 0x0007
#define CORESIGHT_QMI_QDCP_STM_GET_PARAM_REQ_V01 0x0008
#define CORESIGHT_QMI_QDCP_STM_GET_PARAM_RESP_V01 0x0008

/* QDCP for TPDM */
#define CORESIGHT_QMI_QDCP_TP_SET_STATE_REQ_V01 0x0009
#define CORESIGHT_QMI_QDCP_TP_SET_STATE_RESP_V01 0x0009
#define CORESIGHT_QMI_QDCP_TP_GET_STATE_REQ_V01 0x000A
#define CORESIGHT_QMI_QDCP_TP_GET_STATE_RESP_V01 0x000A
#define CORESIGHT_QMI_QDCP_TP_SET_DATASET_REQ_V01 0x000B
#define CORESIGHT_QMI_QDCP_TP_SET_DATASET_RESP_V01 0x000B
#define CORESIGHT_QMI_QDCP_TP_GET_DATASET_REQ_V01 0x000C
#define CORESIGHT_QMI_QDCP_TP_GET_DATASET_RESP_V01 0x000C
#define CORESIGHT_QMI_QDCP_TP_SET_REG_REQ_V01 0x000D
#define CORESIGHT_QMI_QDCP_TP_SET_REG_RESP_V01 0x000D
#define CORESIGHT_QMI_QDCP_TP_GET_REG_REQ_V01 0x000E
#define CORESIGHT_QMI_QDCP_TP_GET_REG_RESP_V01 0x000E
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_REQ_V01 0x000F
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_RESP_V01 0x000F
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCR_REQ_V01 0x0010
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCR_RESP_V01 0x0010
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_REQ_V01 0x0011
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_RESP_V01 0x0011

#define CORESIGHT_QMI_QDCP_TP_INT_TEST_REQ_V01 0x0012
#define CORESIGHT_QMI_QDCP_TP_INT_TEST_RESP_V01 0x0012
#define CORESIGHT_QMI_QDCP_TP_SET_PARAM_REQ_V01 0x0013
#define CORESIGHT_QMI_QDCP_TP_SET_PARAM_RESP_V01 0x0013
#define CORESIGHT_QMI_QDCP_TP_GET_PARAM_REQ_V01 0x0014
#define CORESIGHT_QMI_QDCP_TP_GET_PARAM_RESP_V01 0x0014
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_PARAM_REQ_V01 0x0015
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_PARAM_RESP_V01 0x0015
#define CORESIGHT_QMI_QDCP_TP_DSB_GET_PARAM_REQ_V01 0x0016
#define CORESIGHT_QMI_QDCP_TP_DSB_GET_PARAM_RESP_V01 0x0016
#define CORESIGHT_QMI_QDCP_TP_CMB_SET_PARAM_REQ_V01 0x0017
#define CORESIGHT_QMI_QDCP_TP_CMB_SET_PARAM_RESP_V01 0x0017
#define CORESIGHT_QMI_QDCP_TP_CMB_GET_PARAM_REQ_V01 0x0018
#define CORESIGHT_QMI_QDCP_TP_CMB_GET_PARAM_RESP_V01 0x0018

#define CORESIGHT_QMI_QDCP_TRACE_PATH_SET_REQ_V01 0x0035
#define CORESIGHT_QMI_QDCP_TRACE_PATH_SET_RESP_V01 0x0035

/* QDCP for CTI */
#define CORESIGHT_QMI_QDCP_CTI_MAP_REQ_V01 0x0019
#define CORESIGHT_QMI_QDCP_CTI_MAP_RESP_V01 0x0019
#define CORESIGHT_QMI_QDCP_CTI_UNMAP_REQ_V01 0x001A
#define CORESIGHT_QMI_QDCP_CTI_UNMAP_RESP_V01 0x001A
#define CORESIGHT_QMI_QDCP_CTI_RESET_REQ_V01 0x001B
#define CORESIGHT_QMI_QDCP_CTI_RESET_RESP_V01 0x001B
#define CORESIGHT_QMI_QDCP_CTI_TRIGGER_REQ_V01 0x001C
#define CORESIGHT_QMI_QDCP_CTI_TRIGGER_RESP_V01 0x001C
#define CORESIGHT_QMI_QDCP_CTI_SET_PARAM_REQ_V01 0x001D
#define CORESIGHT_QMI_QDCP_CTI_SET_PARAM_RESP_V01 0x001D
#define CORESIGHT_QMI_QDCP_CTI_GET_PARAM_REQ_V01 0x001E
#define CORESIGHT_QMI_QDCP_CTI_GET_PARAM_RESP_V01 0x001E

/* QDCP for TGU */
#define CORESIGHT_QMI_QDCP_TGU_SET_STATE_REQ_V01 0x001F
#define CORESIGHT_QMI_QDCP_TGU_SET_STATE_RESP_V01 0x001F
#define CORESIGHT_QMI_QDCP_TGU_GET_STATE_REQ_V01 0x0020
#define CORESIGHT_QMI_QDCP_TGU_GET_STATE_RESP_V01 0x0020
#define CORESIGHT_QMI_QDCP_TGU_SET_GROUP_REQ_V01 0x0021
#define CORESIGHT_QMI_QDCP_TGU_SET_GROUP_RESP_V01 0x0021
#define CORESIGHT_QMI_QDCP_TGU_GET_GROUP_REQ_V01 0x0022
#define CORESIGHT_QMI_QDCP_TGU_GET_GROUP_RESP_V01 0x0022
#define CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_DECODE_REQ_V01 0x0023
#define CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_DECODE_RESP_V01 0x0023
#define CORESIGHT_QMI_QDCP_TGU_GET_CONDITION_DECODE_REQ_V01 0x0024
#define CORESIGHT_QMI_QDCP_TGU_GET_CONDITION_DECODE_RESP_V01 0x0024
#define CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_SELECT_REQ_V01 0x0025
#define CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_SELECT_RESP_V01 0x0025
#define CORESIGHT_QMI_QDCP_TGU_GET_CONDITION_SELECT_REQ_V01 0x0026
#define CORESIGHT_QMI_QDCP_TGU_GET_CONDITION_SELECT_RESP_V01 0x0026
#define CORESIGHT_QMI_QDCP_TGU_SET_COUNTER_REQ_V01 0x0027
#define CORESIGHT_QMI_QDCP_TGU_SET_COUNTER_RESP_V01 0x0027
#define CORESIGHT_QMI_QDCP_TGU_GET_COUNTER_REQ_V01 0x0028
#define CORESIGHT_QMI_QDCP_TGU_GET_COUNTER_RESP_V01 0x0028
#define CORESIGHT_QMI_QDCP_TGU_SET_TIMER_REQ_V01 0x0029
#define CORESIGHT_QMI_QDCP_TGU_SET_TIMER_RESP_V01 0x0029
#define CORESIGHT_QMI_QDCP_TGU_GET_TIMER_REQ_V01 0x002A
#define CORESIGHT_QMI_QDCP_TGU_GET_TIMER_RESP_V01 0x002A

/* QDCP for TMC sinks */
#define CORESIGHT_QMI_QDCP_TMC_SET_STATE_REQ_V01 0x002B
#define CORESIGHT_QMI_QDCP_TMC_SET_STATE_RESP_V01 0x002B
#define CORESIGHT_QMI_QDCP_TMC_GET_STATE_REQ_V01 0x002C
#define CORESIGHT_QMI_QDCP_TMC_GET_STATE_RESP_V01 0x002C
#define CORESIGHT_QMI_QDCP_TMC_ASSIGN_BUFFER_REQ_V01 0x002D
#define CORESIGHT_QMI_QDCP_TMC_ASSIGN_BUFFER_RESP_V01 0x002D
#define CORESIGHT_QMI_QDCP_TMC_RECLAIM_BUFFER_REQ_V01 0x002E
#define CORESIGHT_QMI_QDCP_TMC_RECLAIM_BUFFER_RESP_V01 0x002E
#define CORESIGHT_QMI_QDCP_TMC_GET_BUFFERS_REQ_V01 0x002F
#define CORESIGHT_QMI_QDCP_TMC_GET_BUFFERS_RESP_V01 0x002F
#define CORESIGHT_QMI_QDCP_TMC_BEGIN_READ_REQ_V01 0x0030
#define CORESIGHT_QMI_QDCP_TMC_BEGIN_READ_RESP_V01 0x0030
#define CORESIGHT_QMI_QDCP_TMC_READ_REQ_V01 0x0031
#define CORESIGHT_QMI_QDCP_TMC_READ_RESP_V01 0x0031
#define CORESIGHT_QMI_QDCP_TMC_END_READ_REQ_V01 0x0032
#define CORESIGHT_QMI_QDCP_TMC_END_READ_RESP_V01 0x0032
#define CORESIGHT_QMI_QDCP_TMC_SET_PARAM_REQ_V01 0x0033
#define CORESIGHT_QMI_QDCP_TMC_SET_PARAM_RESP_V01 0x0033
#define CORESIGHT_QMI_QDCP_TMC_GET_PARAM_REQ_V01 0x0034
#define CORESIGHT_QMI_QDCP_TMC_GET_PARAM_RESP_V01 0x0034

/* QDCP for ETR*/
#define CORESIGHT_QMI_QDCP_TRACE_ETR_ASSIGN_REQ_V01 0x003A
#define CORESIGHT_QMI_QDCP_TRACE_ETR_ASSIGN_RESP_V01 0x003A
#define CORESIGHT_QMI_QDCP_ETR_SET_EGRESS_REQ_V01 0x003B
#define CORESIGHT_QMI_QDCP_ETR_SET_EGRESS_RESP_V01 0x003B
#define CORESIGHT_QMI_QDCP_ETR_GET_EGRESS_REQ_V01 0x003C
#define CORESIGHT_QMI_QDCP_ETR_GET_EGRESS_RESP_V01 0x003C

/* QDCP for CSR */
#define CORESIGHT_QMI_QDCP_CSR_SET_REG_REQ_V01 0x003D
#define CORESIGHT_QMI_QDCP_CSR_SET_REG_RESP_V01 0x003D
#define CORESIGHT_QMI_QDCP_CSR_GET_REG_REQ_V01 0x003E
#define CORESIGHT_QMI_QDCP_CSR_GET_REG_RESP_V01 0x003E

/* QDCP for atid */
#define CORESIGHT_QMI_QDCP_ATID_SET_REQ_V01 0x0036
#define CORESIGHT_QMI_QDCP_ATID_SET_RESP_V01 0x0036
#define CORESIGHT_QMI_QDCP_ATID_GET_REQ_V01 0x0037
#define CORESIGHT_QMI_QDCP_ATID_GET_RESP_V01 0x0037

#define CORESIGHT_QMI_SET_ETM_REQ_MAX_LEN	7
#define CORESIGHT_QMI_ETR_ASSIGN_REQ_MAX_LEN	36
#define CORESIGHT_QMI_ETR_ASSIGN_RESP_MAX_LEN	7
#define CORESIGHT_QMI_ATID_ASSIGN_REQ_MAX_LEN	34
#define CORESIGHT_QMI_ATID_ASSIGN_RESP_MAX_LEN	7

#define CORESIGHT_QMI_MAX_MSG_LEN			16401
#define CORESIGHT_QMI_TRACE_NAME_MAX_LEN	25
#define CORESIGHT_QMI_QDCP_STM_SET_STATE_REQ_MAX_LEN	18
#define CORESIGHT_QMI_QDCP_STM_HWE_SET_STATE_REQ_MAX_LEN	18
#define CORESIGHT_QMI_QDCP_STM_SET_PARAM_REQ_MAX_LEN		25
#define CORESIGHT_QMI_QDCP_ATID_SET_REQ_MAX_LEN		30
#define CORESIGHT_QMI_QDCP_STM_GET_PARAM_REQ_MAX_LEN	28

#define CORESIGHT_QMI_QDCP_TP_SET_STATE_REQ_MAX_LEN		18
#define CORESIGHT_QMI_QDCP_TP_GET_DATASET_REQ_MAX_LEN	11
#define CORESIGHT_QMI_QDCP_TP_SET_DATASET_REQ_MAX_LEN	25
#define CORESIGHT_QMI_QDCP_TP_SET_REG_REQ_MAX_LEN		34
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCMR_REQ_MAX_LEN		32
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_EDCR_REQ_MAX_LEN		32
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_TRIGGER_REQ_MAX_LEN	32
#define CORESIGHT_QMI_QDCP_TP_INT_TEST_REQ_MAX_LEN		25
#define CORESIGHT_QMI_QDCP_TP_SET_PARAM_REQ_MAX_LEN		25
#define CORESIGHT_QMI_QDCP_TP_DSB_SET_PARAM_REQ_MAX_LEN		25
#define CORESIGHT_QMI_QDCP_TP_CMB_SET_PARAM_REQ_MAX_LEN		25
#define CORESIGHT_QMI_QDCP_TRACE_PATH_SET_REQ_MAX_LEN		22
#define CORESIGHT_QMI_QDCP_TMC_SET_STATE_REQ_MAX_LEN 30
#define CORESIGHT_QMI_QDCP_TMC_ASSIGN_BUFFER_REQ_MAX_LEN 38
#define CORESIGHT_QMI_QDCP_TMC_BEGIN_READ_REQ_MAX_LEN 11
#define CORESIGHT_QMI_QDCP_TMC_READ_REQ_MAX_LEN 100
#define CORESIGHT_QMI_QDCP_TMC_END_READ_REQ_MAX_LEN 11
#define CORESIGHT_QMI_QDCP_TMC_SET_PARAM_REQ_MAX_LEN 30
#define CORESIGHT_QMI_QDCP_TMC_GET_PARAM_REQ_MAX_LEN 30
#define CORESIGHT_QMI_QDCP_CSR_SET_REG_REQ_MAX_LEN		25
#define CORESIGHT_QMI_QDCP_CSR_GET_REG_REQ_MAX_LEN		18
#define CORESIGHT_QMI_QDCP_CTI_MAP_REQ_MAX_LEN	26
#define CORESIGHT_QMI_QDCP_CTI_UNMAP_REQ_MAX_LEN	26
#define CORESIGHT_QMI_QDCP_CTI_RESET_REQ_MAX_LEN	11
#define CORESIGHT_QMI_QDCP_CTI_TRIGGER_REQ_MAX_LEN	22
#define CORESIGHT_QMI_QDCP_CTI_SET_PARAM_REQ_MAX_LEN	25
#define CORESIGHT_QMI_QDCP_CTI_GET_PARAM_REQ_MAX_LEN 18
#define CORESIGHT_QMI_QDCP_TGU_SET_STATE_REQ_MAX_LEN	18
#define CORESIGHT_QMI_QDCP_TGU_SET_GROUP_REQ_MAX_LEN	30
#define CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_DECODE_REQ_MAX_LEN	26
#define CORESIGHT_QMI_QDCP_TGU_SET_CONDITION_SELECT_REQ_MAX_LEN	26
#define CORESIGHT_QMI_QDCP_TGU_SET_COUNTER_REQ_MAX_LEN	22
#define CORESIGHT_QMI_QDCP_TGU_SET_TIMER_REQ_MAX_LEN	22
#define CORESIGHT_QMI_QDCP_TRACE_ETR_ASSIGN_REQ_MAX_LEN 33

/* Maximum number of ATIDs that can be assigned to a trace source */
#define QDCP_SOURCE_ATID_MAX_V01 8

/*  Maximum number of buffers that can be assigned to a TMC */
#define QDCP_TMC_BUFFERS_MAX_V01 8

/*Maximum size of data that can be requested in TMC read command */
#define QDCP_TMC_READ_SIZE_MAX_V01 4000

#define TIMEOUT_MS				10000

#define coresight_stm_qdcp_reg32(name, param_id)				\
	(&((struct stm_param_attribute[]) {					\
	   {									\
		__ATTR(name, 0444, coresight_stm_qdcp_param_show32, NULL),	\
		param_id,							\
	   }									\
	})[0].attr.attr)

struct qmi_connection_data {
	u32		qmi_id;
	u32		service_id;
};

/* Qmi data for the QMI connection */
struct qmi_data {
	struct qmi_connection_data	connection;
	struct list_head	node;
	struct qmi_handle	handle;
	bool			service_connected;
	struct sockaddr_qrtr	s_addr;
};

enum coresight_qdcp_state_enum_type_v01 {
	CORESIGHT_QDCP_STATE_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_STATE_DISABLED_V01 = 0,
	CORESIGHT_QDCP_STATE_ENABLED_V01 = 1,
	CORESIGHT_QDCP_STATE_ENUM_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

/**
 * QMI service IDs
 *
 * CORESIGHT_QMI_QDSSC_SVC_ID for remote etm
 * CORESIGHT_QMI_QDCP_SVC_ID for STM/TPDM/CTI
 */
enum coresight_qmi_service_id {
	CORESIGHT_QMI_QDSSC_SVC_ID = 0x33,
	CORESIGHT_QMI_QDCP_SVC_ID = 0xff,
};

enum coresight_qmi_instance_id {
	CORESIGHT_QMI_INSTANCE_MODEM_V01 = 2,
	CORESIGHT_QMI_INSTANCE_WLAN_V01 = 3,
	CORESIGHT_QMI_INSTANCE_AOP_V01 = 4,
	CORESIGHT_QMI_INSTANCE_ADSP_V01 = 5,
	CORESIGHT_QMI_INSTANCE_VENUS_V01 = 6,
	CORESIGHT_QMI_INSTANCE_GNSS_V01 = 7,
	CORESIGHT_QMI_INSTANCE_SENSOR_V01 = 8,
	CORESIGHT_QMI_INSTANCE_AUDIO_V01 = 9,
	CORESIGHT_QMI_INSTANCE_VPU_V01 = 10,
	CORESIGHT_QMI_INSTANCE_MODEM2_V01 = 11,
	CORESIGHT_QMI_INSTANCE_SENSOR2_V01 = 12,
	CORESIGHT_QMI_INSTANCE_CDSP_V01 = 13,
	CORESIGHT_QMI_INSTANCE_NPU_V01 = 14,
	CORESIGHT_QMI_INSTANCE_CDSP_USER_V01 = 15,
	CORESIGHT_QMI_INSTANCE_CDSP1_V01 = 16,
	CORESIGHT_QMI_INSTANCE_GPDSP0_V01 = 17,
	CORESIGHT_QMI_INSTANCE_GPDSP1_V01 = 18,
	CORESIGHT_QMI_INSTANCE_TBD_V01 = 19,
	CORESIGHT_QMI_INSTANCE_GPDSP0_AUDI0_V01 = 20,
	CORESIGHT_QMI_INSTANCE_GPDSP1_AUDI0_V01 = 21,
	CORESIGHT_QMI_INSTANCE_MODEM_OEM_V01 = 22,
	CORESIGHT_QMI_INSTANCE_ADSP1_V01 = 23,
	CORESIGHT_QMI_INSTANCE_ADSP1_AUDIO_V01 = 24,
	CORESIGHT_QMI_INSTANCE_ADSP2_V01 = 25,
	CORESIGHT_QMI_INSTANCE_ADSP2_AUDIO_V01 = 26,
	CORESIGHT_QMI_INSTANCE_CDSP2_V01 = 27,
	CORESIGHT_QMI_INSTANCE_CDSP3_V01 = 28,
	CORESIGHT_QMI_INSTANCE_SOCCP_V01 = 29,
	CORESIGHT_QMI_INSTANCE_QECP_V01 = 32,
};

enum coresight_qdcp_trace_source_enum_type_v01 {
	CORESIGHT_QDCP_TRACE_SOURCE_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_TRACE_SOURCE_STM_V01 = 0,
	CORESIGHT_QDCP_TRACE_SOURCE_ETM_V01 = 1,
	CORESIGHT_QDCP_TRACE_SOURCE_TP_V01 = 3,
	CORESIGHT_QDCP_TRACE_SOURCE_TPDA_V01 = 4,
	CORESIGHT_QDCP_TRACE_SOURCE_OCLA_V01 = 5,
	CORESIGHT_QDCP_TRACE_SOURCE_TNOC_V01 = 6,
	CORESIGHT_QDCP_TRACE_SOURCE_NOC_V01 = 7,
	CORESIGHT_QDCP_TRACE_SOURCE_DTM_V01 = 8,
	CORESIGHT_QDCP_TRACE_SOURCE_GPU_V01 = 9,
	CORESIGHT_QDCP_TRACE_SOURCE_ENUM_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

enum coresight_etm_state_enum_type_v01 {
	/* To force a 32 bit signed enum. Do not change or use */
	CORESIGHT_ETM_STATE_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_ETM_STATE_DISABLED_V01 = 0,
	CORESIGHT_ETM_STATE_ENABLED_V01 = 1,
	CORESIGHT_ETM_STATE_ENUM_TYPE_MAX_ENUM_VAL_01 = INT_MAX,
};

struct coresight_qdcp_trace_source_type_v01 {
	enum coresight_qdcp_trace_source_enum_type_v01 trace_source_type;
	u64 trace_source_id;
};

/**
 * Set remote etm request message
 *
 * @state enable/disable state
 */
struct coresight_set_etm_req_msg_v01 {
	enum coresight_etm_state_enum_type_v01 state;
};

/**
 * Set remote etm response message
 */
struct coresight_set_etm_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

struct coresight_etr_assign_req_msg_v01 {
	u32 etr_id;
	u32 subsys_id;
	u64 buffer_base;
	u64 buffer_size;
};

struct coresight_etr_assign_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

struct coresight_atid_assign_req_msg_v01 {
	char name[CORESIGHT_QMI_TRACE_NAME_MAX_LEN];
	u8 atids[8];
	u8 num_atids;
};

struct coresight_atid_assign_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Enable or disable specified STM */
struct coresight_qdcp_stm_set_state_req_msg_v01 {
	u64 stm_id;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable specified STM */
struct coresight_qdcp_stm_set_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the enabled or disabled state of the specified STM */
struct coresight_qdcp_stm_get_state_req_msg_v01 {
	u64 stm_id;
};

/* Response Message; Get the enabled or disabled state of the specified STM */
struct coresight_qdcp_stm_get_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Request Message; Enable or disable STM HW events */
struct coresight_qdcp_stm_hwe_set_state_req_msg_v01 {
	u64 stm_id;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable STM HW events */
struct coresight_qdcp_stm_hwe_set_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the enabled or disabled state of  STM HW events */
struct coresight_qdcp_stm_hwe_get_state_req_msg_v01 {
	u64 stm_id;
};

/* Response Message; Get the enabled or disabled state of  STM HW events */
struct coresight_qdcp_stm_hwe_get_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	enum coresight_qdcp_state_enum_type_v01 state;
};

enum coresight_qdcp_stm_param_enum_type_v01 {
	CORESIGHT_QDCP_STM_PARAM_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_STMHEER_V01 = 0xd00, /**<   STMHEER register */
	CORESIGHT_QDCP_STMHETER_V01 = 0xd20, /**<   STMHETER register */
	CORESIGHT_QDCP_STMTCSR_V01 = 0xe80, /**<   STMTCSR register */
	CORESIGHT_QDCP_STMTSFREQR_V01 = 0xe8c, /**<   STMTSFREQR register */
	CORESIGHT_QDCP_STMSYNCR_V01 = 0xe90, /**<   STMSYNCR register */
	CORESIGHT_QDCP_STMSPER_V01 = 0xe00, /**<   STMSPER register */
	CORESIGHT_QDCP_STMSPTER_V01 = 0xe20, /**<   STMSPTER register */
	CORESIGHT_QDCP_STMPRIVMASKR_V01 = 0xe40, /**<   STMPRIVMASKR register */
	CORESIGHT_QDCP_STMSPSCR_V01 = 0xe60, /**<   STMSPSCR register */
	CORESIGHT_QDCP_STMSPMSCR_V01 = 0xe64, /**<   STMSPMSCR register */
	CORESIGHT_QDCP_STMSPFEAT1R_V01 = 0xea0, /**<   STMSPFEAT1R register */
	CORESIGHT_QDCP_STMSPFEAT2R_V01 = 0xea4, /**<   STMSPFEAT2R register */
	CORESIGHT_QDCP_STMSPFEAT3R_V01 = 0xea8, /**<   STMSPFEAT3R register */
	CORESIGHT_QDCP_STMDEVID_V01 = 0xfc8, /**<   STMDEVID register */
	CORESIGHT_QDCP_STM_PORTSEL_V01 = 0x1001, /**<   STM port select  */
	CORESIGHT_QDCP_STM_PORTENABLE_V01 = 0x1002, /**<   STM port enable  */
	CORESIGHT_QDCP_STM_PARAM_ENUM_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

struct stm_param_attribute {
	struct device_attribute attr;
	enum coresight_qdcp_stm_param_enum_type_v01 param_id;
};

/* Request Message; Set the specified parameter on a STM block */
struct coresight_qdcp_stm_set_param_req_msg_v01 {
	u64 stm_id;
	enum coresight_qdcp_stm_param_enum_type_v01 param_id;
	u32 value;
};

/* Response Message; Set the specified parameter on a STM block */
struct coresight_qdcp_stm_set_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the value of a specified parameter for a STM  */
struct coresight_qdcp_stm_get_param_req_msg_v01 {
	u64 stm_id;
	enum coresight_qdcp_stm_param_enum_type_v01 param_id;
};

/* Response Message; Get the value of a specified parameter for a STM  */
struct coresight_qdcp_stm_get_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Get the set of ATIDs assigned to a trace source */
struct coresight_qdcp_atid_get_req_msg_v01 {
	struct coresight_qdcp_trace_source_type_v01 trace_source;
};

/* Response Message; Get the set of ATIDs assigned to a trace source */
struct coresight_qdcp_atid_get_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u8 atids[QDCP_SOURCE_ATID_MAX_V01];
	u8 num_atids;
};

/* Request Message; Assign ATIDs to a trace source */
struct coresight_qdcp_atid_set_req_msg_v01 {
	struct coresight_qdcp_trace_source_type_v01 trace_source;
	u8 atids[QDCP_SOURCE_ATID_MAX_V01];
	u8 num_atids;
};

/* Response Message; Assign ATIDs to a trace source */
struct coresight_qdcp_atid_set_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Enable or disable a specified TP (TPDM/Trace Probe) */
struct coresight_qdcp_tp_set_state_req_msg_v01 {
	u64 tp_id;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable a specified TP (TPDM/Trace Probe) */
struct coresight_qdcp_tp_set_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the enabled or disabled state of a specified TP */
struct coresight_qdcp_tp_get_state_req_msg_v01 {
	u64 tp_id;
};

/* Response Message; Get the enabled or disabled state of a specified TP */
struct coresight_qdcp_tp_get_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Request Message; Enable or disable TP datasets */
struct coresight_qdcp_tp_set_dataset_req_msg_v01 {
	u64 tp_id;
	u32 enable_mask;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable TP datasets */
struct coresight_qdcp_tp_set_dataset_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get information on supported and enabled datasets */
struct coresight_qdcp_tp_get_dataset_req_msg_v01 {
	u64 tp_id;
};

/* Response Message; Get information on supported and enabled datasets */
struct coresight_qdcp_tp_get_dataset_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 supported_mask;
	u32 enable_mask;
};

enum coresight_qdcp_tp_reg_type_enum_v01 {
	CORESIGHT_QDCP_TP_REG_TYPE_ENUM_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_TP_GPR_V01 = 0,
	CORESIGHT_QDCP_DSB_MSR_V01 = 1,
	CORESIGHT_QDCP_CMB_MSR_V01 = 2,
	CORESIGHT_QDCP_DSB_TRIG_PATT_MASK_V01 = 3,
	CORESIGHT_QDCP_DSB_TRIG_PATT_VAL_V01 = 4,
	CORESIGHT_QDCP_CMB_TRIG_PATT_MASK_V01 = 5,
	CORESIGHT_QDCP_CMB_TRIG_PATT_VAL_V01 = 6,
	CORESIGHT_QDCP_DSB_TS_PATT_MASK_V01 = 7,
	CORESIGHT_QDCP_DSB_TS_PATT_VAL_V01 = 8,
	CORESIGHT_QDCP_CMB_TS_PATT_MASK_V01 = 9,
	CORESIGHT_QDCP_CMB_TS_PATT_VAL_V01 = 10,
	CORESIGHT_QDCP_DSB_EDCMR_V01 = 11,
	CORESIGHT_QDCP_DSB_EDCR_V01 = 12,
	CORESIGHT_QDCP_DSB_TRIGGER_V01 = 13,
	CORESIGHT_QDCP_TP_REG_TYPE_ENUM_MAX_ENUM_VAL_V01 = INT_MAX,
};

/* Request Message; Set TP GPRs and MSRs  */
struct coresight_qdcp_tp_set_reg_req_msg_v01 {
	u64 tp_id;
	u32 reg_num;
	enum coresight_qdcp_tp_reg_type_enum_v01 reg_type;
	u32 value;
};

/* Response Message; Set TP GPRs and MSRs  */
struct coresight_qdcp_tp_set_reg_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get TP GPRs and MSRs  */
struct coresight_qdcp_tp_get_reg_req_msg_v01 {
	u64 tp_id;
	u32 reg_num;
	enum coresight_qdcp_tp_reg_type_enum_v01 reg_type;
};

/* Response Message; Get TP GPRs and MSRs  */
struct coresight_qdcp_tp_get_reg_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Sets TP DSB edge detection masks */
struct coresight_qdcp_tp_dsb_set_edcmr_req_msg_v01 {
	u64 tp_id;
	u32 start;
	u32 end;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Sets TP DSB edge detection masks */
struct coresight_qdcp_tp_dsb_set_edcmr_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

enum coresight_qdcp_edcr_enum_type_v01 {
	CORESIGHT_QDCP_EDCR_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_EDGE_TYPE_RISING_V01 = 0,
	CORESIGHT_QDCP_EDGE_TYPE_FALLING_V01 = 2,
	CORESIGHT_QDCP_EDGE_TYPE_BOTH_V01 = 3,
	CORESIGHT_QDCP_EDCR_ENUM_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

/* Request Message; Set DSB edge detection type */
struct coresight_qdcp_tp_dsb_set_edcr_req_msg_v01 {
	u64 tp_id;
	u32 start;
	u32 end;
	enum coresight_qdcp_edcr_enum_type_v01 edge_type;
};

/* Response Message; Set DSB edge detection type */
struct coresight_qdcp_tp_dsb_set_edcr_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Enable or disable CTI trigger on a DSB event */
struct coresight_qdcp_tp_dsb_set_trigger_req_msg_v01 {
	u64 tp_id;
	u32 start;
	u32 end;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable CTI trigger on a DSB event */
struct coresight_qdcp_tp_dsb_set_trigger_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

enum coresight_qdcp_tp_dsb_param_enum_type_v01 {
	CORESIGHT_QDCP_TP_DSB_PARAM_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_TP_DSB_MODE_V01 = 0,
	CORESIGHT_QDCP_TP_DSB_TS_PATT_MATCH_V01 = 1,
	CORESIGHT_QDCP_TP_DSB_TS_EXT_TRIGGER_V01 = 2,
	CORESIGHT_QDCP_TP_DSB_PARAM_ENUM_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

/* Request Message; Sets a DSB parameter value */
struct coresight_qdcp_tp_dsb_set_param_req_msg_v01 {
	u64 tp_id;
	enum coresight_qdcp_tp_dsb_param_enum_type_v01 param_id;
	u32 value;
};

/* Response Message; Sets a DSB parameter value */
struct coresight_qdcp_tp_dsb_set_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Gets a DSB parameter value */
struct coresight_qdcp_tp_dsb_get_param_req_msg_v01 {
	u64 tp_id;
	enum coresight_qdcp_tp_dsb_param_enum_type_v01 param_id;
};

/* Response Message; Gets a DSB parameter value */
struct coresight_qdcp_tp_dsb_get_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

enum coresight_qdcp_tp_cmb_param_enum_type_v01 {
	CORESIGHT_QDCP_TP_CMB_PARAM_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_TP_CMB_MODE_V01 = 0, /**<   CMB mode   */
	CORESIGHT_QDCP_TP_CMB_TS_FLOWCTRL_V01 = 1, /**<   Flow control   */
	CORESIGHT_QDCP_TP_CMB_TS_PATT_MATCH_V01 = 2, /**<   Timestamp with pattern match  */
	CORESIGHT_QDCP_TP_CMB_TS_EXT_TRIGGER_V01 = 3, /**<   Timestamp with CTI  */
	CORESIGHT_QDCP_TP_CMB_TS_PATT_VAL_LSW_V01 = 4, /**<   Timestamp pattern value lsw  */
	CORESIGHT_QDCP_TP_CMB_TS_PATT_VAL_MSW_V01 = 5, /**<   Timestamp pattern value msw  */
	CORESIGHT_QDCP_TP_CMB_TS_PATT_MASK_LSW_V01 = 6, /**<   Timestamp pattern mask lsw  */
	CORESIGHT_QDCP_TP_CMB_TS_PATT_MASK_MSW_V01 = 7, /**<   Timestamp pattern mask msw  */
	CORESIGHT_QDCP_TP_CMB_TS_ALL_V01 = 8, /**<   Timestamp always  */
	CORESIGHT_QDCP_TP_MCMB_LANES_SELECT_V01 = 9, /**<   MCMB lane select  */
	CORESIGHT_QDCP_TP_MCMB_CA_MODE_V01 = 10, /**<   MCMB cycle accurate mode  */
	CORESIGHT_QDCP_TP_MCMB_CA_XTRIG_LNSEL_V01 = 11, /**<   MCMB CA xtrig lane select  */
	CORESIGHT_QDCP_TP_CMB_PARAM_ENUM_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

/* Request Message; Sets a CMB subunit configurable parameter */
struct coresight_qdcp_tp_cmb_set_param_req_msg_v01 {
	u64 tp_id;
	enum coresight_qdcp_tp_cmb_param_enum_type_v01 param_id;
	u32 value;
};

/* Response Message; Sets a CMB subunit configurable parameter */
struct coresight_qdcp_tp_cmb_set_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Gets a CMB subunit configurable parameter */
struct coresight_qdcp_tp_cmb_get_param_req_msg_v01 {
	u64 tp_id;
	enum coresight_qdcp_tp_cmb_param_enum_type_v01 param_id;
};

/* Response Message; Gets a CMB subunit configurable parameter */
struct coresight_qdcp_tp_cmb_get_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Run integration test on a specified TP */
struct coresight_qdcp_tp_int_test_req_msg_v01 {
	u64 tp_id;
	u32 test_param;
	u32 param_value;
};

/* Response Message; Run integration test on a specified TP */
struct coresight_qdcp_tp_int_test_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

struct coresight_qdcp_trace_path_set_req_msg_v01 {
	struct coresight_qdcp_trace_source_type_v01 trace_source;
	enum coresight_qdcp_state_enum_type_v01 state;
};

struct coresight_qdcp_trace_path_set_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

struct coresight_qdcp_csr_set_reg_req_msg_v01 {
	u64 csr_id;
	u32 offset;
	u32 value;
};

struct coresight_qdcp_csr_set_reg_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

struct coresight_qdcp_csr_get_reg_req_msg_v01 {
	u64 csr_id;
	u32 offset;
};

struct coresight_qdcp_csr_get_reg_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Enable or disable specified TMC */
struct coresight_qdcp_tmc_set_state_req_msg_v01 {
	u64 tmc_id;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable specified TMC */
struct coresight_qdcp_tmc_set_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the enable or disable state of the specified TMC */
struct coresight_qdcp_tmc_get_state_req_msg_v01 {
	u64 tmc_id;
};

/* Response Message; Get the enable or disable state of the specified TMC */
struct coresight_qdcp_tmc_get_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	enum coresight_qdcp_state_enum_type_v01 state;
};

struct coresight_qdcp_tmc_buffer_type_v01 {
	u64 paddr;
	u64 iaddr;
	u64 size;
};

/* Request Message; Assign a buffer to a TMC block */
struct coresight_qdcp_tmc_assign_buffer_req_msg_v01 {
	u64 tmc_id;
	struct coresight_qdcp_tmc_buffer_type_v01 buffer;
};

/* Response Message; Assign a buffer to a TMC block */
struct coresight_qdcp_tmc_assign_buffer_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Reclaim a buffer from a TMC block */
struct coresight_qdcp_tmc_reclaim_buffer_req_msg_v01 {
	u64 tmc_id;
	struct coresight_qdcp_tmc_buffer_type_v01 buffer;
};

/* Response Message; Reclaim a buffer from a TMC block */
struct coresight_qdcp_tmc_reclaim_buffer_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the list of buffers currently assigned to a TMC */
struct coresight_qdcp_tmc_get_buffers_req_msg_v01 {
	u64 tmc_id;
};

/* Response Message; Get the list of buffers currently assigned to a TMC */
struct coresight_qdcp_tmc_get_buffers_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 buffers_len;
	struct coresight_qdcp_tmc_buffer_type_v01 buffers[QDCP_TMC_BUFFERS_MAX_V01];
};

/* Request Message; Prepare to read data from the specified TMC */
struct coresight_qdcp_tmc_begin_read_req_msg_v01 {
	u64 tmc_id;
};

/* Response Message; Prepare to read data from the specified TMC */
struct coresight_qdcp_tmc_begin_read_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u64 write_ptr;
	u32 status;
};

struct coresight_qdcp_tmc_read_req_msg_v01 {
	u64 tmc_id;
	u32 size;
};

struct coresight_qdcp_tmc_read_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 size_read;
	u8 data[QDCP_TMC_READ_SIZE_MAX_V01];
};

/* Request Message; End a TMC read session */
struct coresight_qdcp_tmc_end_read_req_msg_v01 {
	u64 tmc_id;
};

/* Response Message; End a TMC read session */
struct coresight_qdcp_tmc_end_read_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

enum coresight_qdcp_tmc_param_enum_type_v01 {
	CORESIGHT_QDCP_TMC_PARAM_ENUM_TYPE_MIN_ENUM_VAL_V01 = -2147483647,
	CORESIGHT_QDCP_TMC_TRG_V01 = 0x1C, /**<   TMC trigger counter  */
	CORESIGHT_QDCP_TMC_BUFWM_V01 = 0x34, /**<   TMC buffer watermark  */
	CORESIGHT_QDCP_TMC_FFCR_V01 = 0x304, /**<   TMC FFCR  */
	CORESIGHT_QDCP_TMC_MODE_V01 = 0x1001, /**<   CBUF,HWFIFO,SWFIO  */
	CORESIGHT_QDCP_TMC_SG_MODE_V01 = 0x1002, /**<   ETR scatter gather mode  */
	CORESIGHT_QDCP_TMC_RRP_HILO_V01 = 0x1003, /**<   TMC 64 bit Read Pointer  */
	CORESIGHT_QDCP_TMC_RWP_HILO_V01 = 0x1004, /**<   TMC 64 bit Write Pointer */
	CORESIGHT_QDCP_TMC_DBA_HILO_V01 = 0x1005, /**<   TMC 64 bit Buffer Base   */
	CORESIGHT_QDCP_TMC_PARAM_ENUM_TYPE_MAX_ENUM_VAL_V01 = 2147483647
};

/* Request Message; Set the specified parameter on a TMC block */
struct coresight_qdcp_tmc_set_param_req_msg_v01 {
	u64 tmc_id;
	enum coresight_qdcp_tmc_param_enum_type_v01 param_id;
	u64 value;
};

/* Response Message; Set the specified parameter on a TMC block */
struct coresight_qdcp_tmc_set_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the value of a specified parameter for a TMC  */
struct coresight_qdcp_tmc_get_param_req_msg_v01 {
	u64 tmc_id;
	enum coresight_qdcp_tmc_param_enum_type_v01 param_id;
};

/* Response Message; Get the value of a specified parameter for a TMC  */
struct coresight_qdcp_tmc_get_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u64 value;
};

enum coresight_qdcp_cti_trig_type_v01 {
	CORESIGHT_QDCP_CTI_TRIG_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_CTI_TRIGIN_V01 = 0,
	CORESIGHT_QDCP_CTI_TRIGOUT_V01 = 1,
	CORESIGHT_QDCP_CTI_TRIG_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

enum coresight_qdcp_cti_gen_trig_type_v01 {
	CORESIGHT_QDCP_CTI_GEN_TRIG_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_QDCP_CTI_GEN_TRIG_SET_V01 = 1,
	CORESIGHT_QDCP_CTI_GEN_TRIG_CLEAR_V01 = 2,
	CORESIGHT_QDCP_CTI_GEN_TRIG_PULSE_V01 = 3,
	CORESIGHT_QDCP_CTI_GEN_TRIG_TYPE_MAX_ENUM_VAL_V01 = INT_MAX,
};

/* Request Message; Map a CTI trigger */
struct coresight_qdcp_cti_map_req_msg_v01 {
	u64 cti_id;
	enum coresight_qdcp_cti_trig_type_v01 type;
	u8 trigger;
	u8 channel;
};

/* Response Message; Map a CTI trigger */
struct coresight_qdcp_cti_map_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Unmap a CTI trigger */
struct coresight_qdcp_cti_unmap_req_msg_v01 {
	u64 cti_id;
	enum coresight_qdcp_cti_trig_type_v01 type;
	u8 trigger;
	u8 channel;
};

/* Response Message; Unmap a CTI trigger */
struct coresight_qdcp_cti_unmap_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Reset a CTI block */
struct coresight_qdcp_cti_reset_req_msg_v01 {
	u64 cti_id;
};

/* Response Message; Reset a CTI block */
struct coresight_qdcp_cti_reset_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Generate a CTI trigger */
struct coresight_qdcp_cti_trigger_req_msg_v01 {
	u64 cti_id;
	enum coresight_qdcp_cti_trig_type_v01 type;
	u8 channel;
};

/* Response Message; Generate a CTI trigger */
struct coresight_qdcp_cti_trigger_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

enum coresight_qdcp_cti_param_enum_type_v01 {
	CORESIGHT_QDCP_CTI_PARAM_ENUM_TYPE_MIN_ENUM_VAL_V01 = -2147483647,
	CORESIGHT_QDCP_CTI_APPSET_V01 = 0x4, /**<   CITAPPSET  */
	CORESIGHT_QDCP_CTI_APPCLEAR_V01 = 0x8, /**<   CTIAPPCLEAR  */
	CORESIGHT_QDCP_CTI_APPPULSE_V01 = 0xC, /**<   CTIAPPPULSE  */
	CORESIGHT_QDCP_CTI_INTACK_V01 = 0x20, /**<   CITINTACK  */
	CORESIGHT_QDCP_CTI_GATE_V01 = 0x88, /**<   CTIGATE  */
	CORESIGHT_QDCP_CTI_ASICCTL_V01 = 0x8C, /**<   CTI ASICCTL  */
	CORESIGHT_QDCP_CTI_DEVID_V01 = 0xFC8, /**<   CTI DEVID  */
	CORESIGHT_QDCP_CTI_PARAM_ENUM_TYPE_MAX_ENUM_VAL_V01 = 2147483647,
};

/* Request Message; Set the specified parameter on a CTI block */
struct coresight_qdcp_cti_set_param_req_msg_v01 {
	u64 cti_id;
	enum coresight_qdcp_cti_param_enum_type_v01 param_id;
	u32 value;
};

/* Response Message; Set the specified parameter on a CTI block */
struct coresight_qdcp_cti_set_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the value of a specified parameter for a CTI  */
struct coresight_qdcp_cti_get_param_req_msg_v01 {
	u64 cti_id;
	enum coresight_qdcp_cti_param_enum_type_v01 param_id;
};

/* Response Message; Get the value of a specified parameter for a CTI  */
struct coresight_qdcp_cti_get_param_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

struct coresight_qdcp_tgu_set_state_req_msg_v01 {
	u64 tgu_id;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Response Message; Enable or disable specified TGU */
struct coresight_qdcp_tgu_set_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the enabled or disabled state of the specified TGU */
struct coresight_qdcp_tgu_get_state_req_msg_v01 {
	u64 tgu_id;
};

/* Response Message; Get the enabled or disabled state of the specified TGU */
struct coresight_qdcp_tgu_get_state_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	enum coresight_qdcp_state_enum_type_v01 state;
};

/* Request Message; Set the value of a specified group,reg,step */
struct coresight_qdcp_tgu_set_group_req_msg_v01 {
	u64 tgu_id;
	u8 group;
	u8 reg;
	u8 step;
	u32 value;
};

/* Response Message; Set the value of a specified group,reg,step */
struct coresight_qdcp_tgu_set_group_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the value of a specified group,reg,step */
struct coresight_qdcp_tgu_get_group_req_msg_v01 {
	u64 tgu_id;
	u8 group;
	u8 reg;
	u8 step;
};

/* Response Message; Get the value of a specified group,reg,step */
struct coresight_qdcp_tgu_get_group_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Set the value of a specified condition_decode,step */
struct coresight_qdcp_tgu_set_condition_decode_req_msg_v01 {
	u64 tgu_id;
	u8 decode;
	u8 step;
	u32 value;
};

/* Response Message; Set the value of a specified condition_decode,step */
struct coresight_qdcp_tgu_set_condition_decode_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the value of a specified decode,step */
struct coresight_qdcp_tgu_get_condition_decode_req_msg_v01 {
	u64 tgu_id;
	u8 decode;
	u8 step;
};

/* Response Message; Get the value of a specified decode,step */
struct coresight_qdcp_tgu_get_condition_decode_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Set the value of a specified condition_select,step */
struct coresight_qdcp_tgu_set_condition_select_req_msg_v01 {
	u64 tgu_id;
	u8 select;
	u8 step;
	u32 value;
};

/* Response Message; Set the value of a specified condition_select,step */
struct coresight_qdcp_tgu_set_condition_select_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the value of a specified select,step */
struct coresight_qdcp_tgu_get_condition_select_req_msg_v01 {
	u64 tgu_id;
	u8 select;
	u8 step;
};

/* Response Message; Get the value of a specified select,step */
struct coresight_qdcp_tgu_get_condition_select_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Set the counter value for a step */
struct coresight_qdcp_tgu_set_counter_req_msg_v01 {
	u64 tgu_id;
	u8 step;
	u32 value;
};

/* Response Message; Set the counter value for a step */
struct coresight_qdcp_tgu_set_counter_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the counter value of a specified step */
struct coresight_qdcp_tgu_get_counter_req_msg_v01 {
	u64 tgu_id;
	u8 step;
};

/* Response Message; Get the counter value of a specified step */
struct coresight_qdcp_tgu_get_counter_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

/* Request Message; Set the timer value for a step */
struct coresight_qdcp_tgu_set_timer_req_msg_v01 {
	u64 tgu_id;
	u8 step;
	u32 value;
};

/* Response Message; Set the timer value for a step */
struct coresight_qdcp_tgu_set_timer_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

/* Request Message; Get the timer value of a specified step */
struct coresight_qdcp_tgu_get_timer_req_msg_v01 {
	u64 tgu_id;
	u8 step;
};

/* Response Message; Get the timer value of a specified step */
struct coresight_qdcp_tgu_get_timer_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
	u32 value;
};

struct coresight_qdcp_trace_etr_assign_req_msg_v01 {
	struct coresight_qdcp_trace_source_type_v01 trace_source;
	u64 tmc_id;
	enum coresight_qdcp_state_enum_type_v01 state;
};

struct coresight_qdcp_trace_etr_assign_resp_msg_v01 {
	struct qmi_response_type_v01 resp;
};

#if IS_ENABLED(CONFIG_CORESIGHT_QMI)
extern int coresight_qmi_remote_etm_enable(u32 qmi_id);
extern void coresight_qmi_remote_etm_disable(u32 qmi_id);
extern int coresight_qmi_etr_assign(u32 qmi_id, struct coresight_etr_assign_req_msg_v01 *req);
extern int coresight_qmi_assign_atid(u32 qmi_id, struct coresight_atid_assign_req_msg_v01 *req);
extern int coresight_qmi_stm_enable(u64 stm_id);
extern int coresight_qmi_stm_disable(u64 stm_id);
extern int coresight_qmi_stm_hwevent_enable(u64 stm_id);
extern int coresight_qmi_stm_hwevent_disable(u64 stm_id);
extern int coresight_qmi_stm_port_enable(u64 stm_id, u32 stmsper);
extern int coresight_qmi_stm_port_disable(u64 stm_id);
extern int coresight_qmi_qdcp_set_atid(
			enum  coresight_qdcp_trace_source_enum_type_v01 trace_source,
			u64 trace_source_id, u8 *atid, u8 num_atids);
extern int coresight_qmi_stm_port_select(u64 stm_id, u32 stmspscr);
extern int coresight_qmi_stm_hwe_mask_set(u64 stm_id, u32 stmheer);
extern int coresight_qmi_stm_hwe_trig_mask_set(u64 stm_id, u32 stmheter);
extern int coresight_qmi_stm_get_param_value(u64 stm_id,
			enum coresight_qdcp_stm_param_enum_type_v01 param_id,
			u32 *value);
extern int coresight_qmi_tpdm_enable(u64 tpdm_id);
extern int coresight_qmi_tpdm_disable(u64 tpdm_id);
extern int coresight_qmi_tpdm_enable_dataset(u64 tpdm_id, u32 enable_mask);
extern int coresight_qmi_tpdm_disable_dataset(u64 tpdm_id, u8 enable_mask);
extern int coresight_qmi_tpdm_set_reg(u64 tpdm_id, u32 reg_num,
			enum coresight_qdcp_tp_reg_type_enum_v01 reg_type, u32 value);
extern int coresight_qmi_tpdm_dsb_edcmr_enable(u64 tpdm_id, u32 start, u32 end);
extern int coresight_qmi_tpdm_dsb_edcmr_disable(u64 tpdm_id, u32 start, u32 end);
extern int coresight_qmi_tpdm_set_dsb_edcr(u64 tpdm_id, u32 start, u32 end,
			enum coresight_qdcp_edcr_enum_type_v01 edge_type);
extern int coresight_qmi_tpdm_dsb_trigger_enable(u64 tpdm_id, u32 start, u32 end);
extern int coresight_qmi_tpdm_dsb_trigger_disable(u64 tpdm_id, u32 start, u32 end);
extern int coresight_qmi_tpdm_set_dsb_param(u64 tpdm_id,
			enum coresight_qdcp_tp_dsb_param_enum_type_v01 param_id, u32 value);
extern int coresight_qmi_tpdm_set_cmb_param(u64 tpdm_id,
			enum coresight_qdcp_tp_cmb_param_enum_type_v01 param_id, u32 value);
extern int coresight_qmi_tpdm_integration_test(u64 tpdm_id, u32 test_param, u32 param_value);
extern int coresight_qmi_tpdm_get_enabled_dataset(u64 tpdm_id);
extern int coresight_qmi_tpdm_get_supported_dataset(u64 tpdm_id);
extern int coresight_qmi_trace_path_set(enum coresight_qdcp_trace_source_enum_type_v01 source_type,
			u64 trace_source_id, enum coresight_qdcp_state_enum_type_v01 state);
extern bool is_qdcp_service_connected(void);
extern int coresight_qmi_csr_set_reg(u64 csr_id, u32 offset, u32 value);
extern int coresight_qmi_csr_get_reg(u64 csr_id, u32 offset, u32 *value);
extern int coresight_qmi_tmc_enable(u64 tmc_id);
extern int coresight_qmi_tmc_disable(u64 tmc_id);
extern int coresight_qmi_tmc_assign_buffer(u64 tmc_id, u64 paddr, u64 iaddr, u64 size);
extern int coresight_qmi_tmc_begin_read(u64 tmc_id);
extern int coresight_qmi_tmc_read(u64 tmc_id, u8 *data, u32 size, u32 *size_read);
extern int coresight_qmi_tmc_end_read(u64 tmc_id);
extern int coresight_qmi_tmc_set_param(u64 tmc_id,
			enum coresight_qdcp_tmc_param_enum_type_v01 param_id, u32 value);
extern int coresight_qmi_tmc_get_param(u64 tmc_id,
			enum coresight_qdcp_tmc_param_enum_type_v01 param_id, u64 *value);
extern int coresight_qmi_cti_map(u64 cti_id,
			enum coresight_qdcp_cti_trig_type_v01 type, u8 trigger, u8 channel);
extern int coresight_qmi_cti_unmap(u64 cti_id,
			enum coresight_qdcp_cti_trig_type_v01 type, u8 trigger, u8 channel);
extern int coresight_qmi_cti_reset(u64 cti_id);
extern int coresight_qmi_cti_trigger(u64 cti_id,
			enum coresight_qdcp_cti_trig_type_v01 type, u8 channel);
extern int coresight_qmi_cti_set_param(u64 cti_id,
			enum coresight_qdcp_cti_param_enum_type_v01 param_id, u32 value);
extern int coresight_qmi_cti_get_param(u64 cti_id,
			enum coresight_qdcp_cti_param_enum_type_v01 param_id, u32 *value);
extern int coresight_qmi_tgu_set_state(u64 tgu_id,
			enum coresight_qdcp_state_enum_type_v01 state);
extern int coresight_qmi_tgu_set_group(u64 tgu_id, u8 group, u8 reg, u8 step, u32 value);
extern int coresight_qmi_tgu_set_condition_decode(u64 tgu_id, u8 decode, u8 step, u32 value);
extern int coresight_qmi_tgu_set_condition_select(u64 tgu_id, u8 select, u8 step, u32 value);
extern int coresight_qmi_tgu_set_counter(u64 tgu_id, u8 step, u32 value);
extern int coresight_qmi_tgu_set_timer(u64 tgu_id, u8 step, u32 value);
extern int coresight_qmi_trace_etr_assign(
		enum coresight_qdcp_trace_source_enum_type_v01 source_type,
		u64 trace_source_id, u64 tmc_id,
		enum coresight_qdcp_state_enum_type_v01 state);
#else
static inline int coresight_qmi_remote_etm_enable(u32 qmi_id) { return -EINVAL; }
static inline void coresight_qmi_remote_etm_disable(u32 qmi_id) { }
static inline int coresight_qmi_etr_assign(u32 qmi_id,
		struct coresight_etr_assign_req_msg_v01 *req) { return -EINVAL; }
static inline int coresight_qmi_assign_atid(u32 qmi_id,
		struct coresight_atid_assign_req_msg_v01 *req) { return -EINVAL; }
static inline int coresight_qmi_stm_enable(u64 stm_id) { return -EINVAL; }
static inline int coresight_qmi_stm_disable(u64 stm_id) { return -EINVAL; }
static inline int coresight_qmi_stm_hwevent_enable(u64 stm_id) { return -EINVAL; }
static inline int coresight_qmi_stm_hwevent_disable(u64 stm_id) { return -EINVAL; }
static inline int coresight_qmi_stm_port_enable(u64 stm_id, u32 stmsper) { return -EINVAL; }
static inline int coresight_qmi_stm_port_disable(u64 stm_id) { return -EINVAL; }
static inline int coresight_qmi_qdcp_set_atid(
			enum coresight_qdcp_trace_source_enum_type_v01 trace_source,
			u64 trace_source_id, u8 *atid, u8 num_atids)
{
	return -EINVAL;
}
static inline int coresight_qmi_stm_port_select(u64 stm_id, u32 stmspscr) { return -EINVAL; }
static inline int coresight_qmi_stm_hwe_mask_set(u64 stm_id, u32 stmheer) { return -EINVAL; }
static inline int coresight_qmi_stm_hwe_trig_mask_set(u64 stm_id, u32 stmheter)
{
	return -EINVAL;
}
static inline int coresight_qmi_stm_get_param_value(u64 stm_id,
			enum coresight_qdcp_stm_param_enum_type_v01 param_id,
			u32 *value)
{
	return -EINVAL;
}
static inline int coresight_qmi_tpdm_enable(u64 tpdm_id) { return -EINVAL; }
static inline int coresight_qmi_tpdm_disable(u64 tpdm_id) { return -EINVAL; }
static inline int coresight_qmi_tpdm_enable_dataset(u64 tpdm_id,
			u32 enable_mask) { return -EINVAL; }
static inline int coresight_qmi_tpdm_disable_dataset(u64 tpdm_id,
			u8 enable_mask) { return -EINVAL; }
static inline int coresight_qmi_tpdm_set_reg(u64 tpdm_id, u32 reg_num,
			enum coresight_qdcp_tp_reg_type_enum_v01 reg_type,
			u32 value)
{
	return -EINVAL;
}
static inline int coresight_qmi_tpdm_dsb_edcmr_enable(u64 tpdm_id,
				u32 start, u32 end) { return -EINVAL; }
static inline int coresight_qmi_tpdm_dsb_edcmr_disable(u64 tpdm_id,
				u32 start, u32 end) {return -EINVAL; }
static inline int coresight_qmi_tpdm_set_dsb_edcr(u64 tpdm_id, u32 start, u32 end,
			enum coresight_qdcp_edcr_enum_type_v01 edge_type) {return -EINVAL; }
static inline int coresight_qmi_tpdm_dsb_trigger_enable(u64 tpdm_id,
				u32 start, u32 end) {return -EINVAL; }
static inline int coresight_qmi_tpdm_dsb_trigger_disable(u64 tpdm_id,
				u32 start, u32 end) {return -EINVAL; }
static inline int coresight_qmi_tpdm_set_dsb_param(u64 tpdm_id,
			enum coresight_qdcp_tp_dsb_param_enum_type_v01 param_id,
				u32 value) {return -EINVAL; }
static inline int coresight_qmi_tpdm_set_cmb_param(u64 tpdm_id,
			enum coresight_qdcp_tp_cmb_param_enum_type_v01 param_id,
				u32 value) {return -EINVAL; }
static inline int coresight_qmi_tpdm_integration_test(u64 tpdm_id,
				u32 test_param, u32 param_value) {return -EINVAL; }
static inline int coresight_qmi_tpdm_get_enabled_dataset(u64 tpdm_id) { return -EINVAL; }
static inline int coresight_qmi_tpdm_get_supported_dataset(u64 tpdm_id) { return -EINVAL; }
static inline int coresight_qmi_trace_path_set(
			enum coresight_qdcp_trace_source_enum_type_v01 source_type,
			u64 trace_source_id, enum coresight_qdcp_state_enum_type_v01 state)
{
	return -EINVAL;
}
static inline bool is_qdcp_service_connected(void) { return false; }
static inline int coresight_qmi_csr_set_reg(u64 csr_id,
		u32 offset, u32 value) { return -EINVAL; }
static inline int coresight_qmi_csr_get_reg(u64 csr_id, u32 offset, u32 *value) { return -EINVAL; }
static inline int coresight_qmi_tmc_enable(u64 tmc_id) {return -EINVAL; }
static inline int coresight_qmi_tmc_disable(u64 tmc_id) {return -EINVAL; }
static inline int coresight_qmi_tmc_assign_buffer(u64 tmc_id,
		u64 paddr, u64 iaddr, u64 size) {return -EINVAL; }
static inline int coresight_qmi_tmc_begin_read(u64 tmc_id) {return -EINVAL; }
static inline int coresight_qmi_tmc_read(u64 tmc_id, u8 *data,
		u32 size, u32 *size_read) {return -EINVAL; }
static inline int coresight_qmi_tmc_end_read(u64 tmc_id) {return -EINVAL; }
static inline int coresight_qmi_tmc_set_param(u64 tmc_id,
		enum coresight_qdcp_tmc_param_enum_type_v01 param_id, u32 value) {return -EINVAL; }
static inline int coresight_qmi_tmc_get_param(u64 tmc_id,
		enum coresight_qdcp_tmc_param_enum_type_v01 param_id, u64 *value) {return -EINVAL; }
static inline int coresight_qmi_cti_map(u64 cti_id,
		enum coresight_qdcp_cti_trig_type_v01 type, u8 trigger, u8 channel)
{
	return -EINVAL;
}
static inline int coresight_qmi_cti_unmap(u64 cti_id,
		enum coresight_qdcp_cti_trig_type_v01 type, u8 trigger, u8 channel)
{
	return -EINVAL;
}
static inline int coresight_qmi_cti_reset(u64 cti_id)  {return -EINVAL; }
static inline int coresight_qmi_cti_trigger(u64 cti_id,
		enum coresight_qdcp_cti_trig_type_v01 type, u8 channel)  {return -EINVAL; }
static inline int coresight_qmi_cti_set_param(u64 cti_id,
		enum coresight_qdcp_cti_param_enum_type_v01 param_id, u32 value)
{
	return -EINVAL;
}
static inline int coresight_qmi_cti_get_param(u64 cti_id,
		enum coresight_qdcp_cti_param_enum_type_v01 param_id, u32 *value) {return -EINVAL; }
static inline int coresight_qmi_tgu_set_state(u64 tgu_id,
		enum coresight_qdcp_state_enum_type_v01 state) {return -EINVAL; }
static inline int coresight_qmi_tgu_set_group(u64 tgu_id,
		u8 group, u8 reg, u8 step, u32 value) {return -EINVAL; }
static inline int coresight_qmi_tgu_set_condition_decode(u64 tgu_id,
		u8 decode, u8 step, u32 value) {return -EINVAL; }
static inline int coresight_qmi_tgu_set_condition_select(u64 tgu_id,
		u8 select, u8 step, u32 value) {return -EINVAL; }
static inline int coresight_qmi_tgu_set_counter(u64 tgu_id,
		u8 step, u32 value) {return -EINVAL; }
static inline int coresight_qmi_tgu_set_timer(u64 tgu_id,
		u8 step, u32 value) {return -EINVAL; }
static inline int coresight_qmi_trace_etr_assign(
		enum coresight_qdcp_trace_source_enum_type_v01 source_type,
		u64 trace_source_id,
		u64 tmc_id, enum coresight_qdcp_state_enum_type_v01 state)
{
	return -EINVAL;
}
#endif

#endif
