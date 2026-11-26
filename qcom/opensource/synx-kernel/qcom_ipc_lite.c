// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021, The Linux Foundation. All rights reserved.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/rpmsg.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/srcu.h>
#include <dt-bindings/soc/qcom,ipcc.h>

#include "qcom_ipc_lite.h"

#define IPCLITE_GLINK_GUID      "ipcliteglink-apps-dsp"
static struct ipc_lite_channel channel_info;
static DEFINE_MUTEX(ipc_channel_lock);
static DEFINE_MUTEX(ipc_client_lock);
DEFINE_STATIC_SRCU(ipc_callback_srcu);
static struct ipc_lite_client __rcu *ipc_client;

int ipc_lite_register_client(IPCC_Client cb_func_ptr, void *priv)
{
	struct ipc_lite_client *client;

	if (!cb_func_ptr)
		return -EINVAL;

	client = kzalloc(sizeof(*client), GFP_KERNEL);
	if (!client)
		return -ENOMEM;
	client->callback = cb_func_ptr;
	client->priv_data = priv;
	mutex_lock(&ipc_client_lock);
	if (rcu_access_pointer(ipc_client)) {
		mutex_unlock(&ipc_client_lock);
		kfree(client);
		return -EBUSY;
	}
	rcu_assign_pointer(ipc_client, client);
	mutex_unlock(&ipc_client_lock);
	pr_info("client callback registered with ipc_lite\n");
	return 0;
}
EXPORT_SYMBOL(ipc_lite_register_client);

int ipc_lite_unregister_client(IPCC_Client cb_func_ptr, void *priv)
{
	struct ipc_lite_client *client;

	mutex_lock(&ipc_client_lock);
	client = rcu_dereference_protected(ipc_client,
		lockdep_is_held(&ipc_client_lock));
	if (!client || client->callback != cb_func_ptr ||
		client->priv_data != priv) {
		mutex_unlock(&ipc_client_lock);
		return -EINVAL;
	}
	RCU_INIT_POINTER(ipc_client, NULL);
	synchronize_srcu(&ipc_callback_srcu);
	kfree(client);
	mutex_unlock(&ipc_client_lock);
	return 0;
}
EXPORT_SYMBOL(ipc_lite_unregister_client);

int ipc_lite_msg_send(int32_t client_id, uint64_t data, int allow_wait)
{
	int err = 0;

	if (client_id != IPCC_CLIENT_CDSP)
		return -EINVAL;

	/* remove must not invalidate the endpoint during a transport call. */
	mutex_lock(&ipc_channel_lock);
	if (!channel_info.rpdev || !channel_info.rpdev->ept) {
		err = -ENODEV;
		goto bail;
	}

	if (allow_wait)
		err = rpmsg_send(channel_info.rpdev->ept,
				(void *)&data, sizeof(data));
	else
		err = rpmsg_trysend(channel_info.rpdev->ept,
				(void *)&data, sizeof(data));
bail:
	mutex_unlock(&ipc_channel_lock);
	return err;
}
EXPORT_SYMBOL(ipc_lite_msg_send);

static int ipc_lite_rpmsg_callback(struct rpmsg_device *rpdev,
	void *data, int len, void *priv, u32 addr)
{
	struct ipc_lite_client *client;
	u64 message;
	int err = -ENODEV, idx;

	if (!data || len != sizeof(message))
		return -EMSGSIZE;
	/* RPMSG payload alignment is not part of the wire contract. */
	memcpy(&message, data, sizeof(message));
	idx = srcu_read_lock(&ipc_callback_srcu);
	client = srcu_dereference(ipc_client, &ipc_callback_srcu);
	if (client)
		err = client->callback(IPCC_CLIENT_CDSP, message,
			client->priv_data);
	srcu_read_unlock(&ipc_callback_srcu, idx);

	return err;
}

static int ipc_lite_rpmsg_probe(struct rpmsg_device *rpdev)
{
	int err = 0;

	VERIFY(err, !IS_ERR_OR_NULL(rpdev));
	if (err)
		return -ENODEV;

	mutex_lock(&ipc_channel_lock);
	if (channel_info.rpdev) {
		mutex_unlock(&ipc_channel_lock);
		return -EBUSY;
	}
	channel_info.rpdev = rpdev;
	mutex_unlock(&ipc_channel_lock);
	dev_info(&rpdev->dev, "rpmsg_probe for ipc_lite done\n");

	return err;
}

static void ipc_lite_rpmsg_remove(struct rpmsg_device *rpdev)
{
	mutex_lock(&ipc_channel_lock);
	if (channel_info.rpdev == rpdev)
		channel_info.rpdev = NULL;
	mutex_unlock(&ipc_channel_lock);
}

static const struct rpmsg_device_id ipc_lite_rpmsg_id_table[] = {
	{ IPCLITE_GLINK_GUID },
	{ },
};
MODULE_DEVICE_TABLE(rpmsg, ipc_lite_rpmsg_id_table);

static struct rpmsg_driver ipc_lite_rpmsg_client = {
	.id_table = ipc_lite_rpmsg_id_table,
	.probe = ipc_lite_rpmsg_probe,
	.remove = ipc_lite_rpmsg_remove,
	.callback = ipc_lite_rpmsg_callback,
	.drv = {
		.name = "qcom,msm_ipclite_rpmsg",
	},
};

module_rpmsg_driver(ipc_lite_rpmsg_client);

MODULE_LICENSE("GPL v2");
