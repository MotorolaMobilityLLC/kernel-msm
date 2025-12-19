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
