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

#define CORESIGHT_QMI_SET_ETM_REQ_MAX_LEN	7
#define CORESIGHT_QMI_ETR_ASSIGN_REQ_MAX_LEN	36
#define CORESIGHT_QMI_ETR_ASSIGN_RESP_MAX_LEN	7
#define CORESIGHT_QMI_ATID_ASSIGN_REQ_MAX_LEN	34
#define CORESIGHT_QMI_ATID_ASSIGN_RESP_MAX_LEN	7

#define CORESIGHT_QMI_MAX_MSG_LEN			50
#define CORESIGHT_QMI_TRACE_NAME_MAX_LEN	25


#define TIMEOUT_MS				10000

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

enum coresight_etm_state_enum_type_v01 {
	/* To force a 32 bit signed enum. Do not change or use */
	CORESIGHT_ETM_STATE_ENUM_TYPE_MIN_ENUM_VAL_V01 = INT_MIN,
	CORESIGHT_ETM_STATE_DISABLED_V01 = 0,
	CORESIGHT_ETM_STATE_ENABLED_V01 = 1,
	CORESIGHT_ETM_STATE_ENUM_TYPE_MAX_ENUM_VAL_01 = INT_MAX,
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

#if IS_ENABLED(CONFIG_CORESIGHT_QMI)
extern int coresight_qmi_remote_etm_enable(u32 qmi_id);
extern void coresight_qmi_remote_etm_disable(u32 qmi_id);
extern int coresight_qmi_etr_assign(u32 qmi_id, struct coresight_etr_assign_req_msg_v01 *req);
extern int coresight_qmi_assign_atid(u32 qmi_id, struct coresight_atid_assign_req_msg_v01 *req);
#else
static inline int coresight_qmi_remote_etm_enable(u32 qmi_id) { return -EINVAL; }
static inline void coresight_qmi_remote_etm_disable(u32 qmi_id) { }
static inline int coresight_qmi_etr_assign(u32 qmi_id,
		struct coresight_etr_assign_req_msg_v01 *req) { return -EINVAL; }
static inline int coresight_qmi_assign_atid(u32 qmi_id,
		struct coresight_atid_assign_req_msg_v01 *req) { return -EINVAL; }
#endif

#endif
