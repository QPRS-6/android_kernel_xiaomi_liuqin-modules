// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2020-2021, The Linux Foundation. All rights reserved.
 */

#include <linux/of.h>
#include <linux/pm_qos.h>
#include <linux/platform_device.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include "msm_cvp_debug.h"
#include "cvp_comm_def.h"
#include "cvp_core_hfi.h"
#include "cvp_hfi.h"
#include <linux/of_address.h>
#include <linux/firmware.h>
#include <linux/soc/qcom/mdt_loader.h>
#include "cvp_dump.h"

#define MAX_FIRMWARE_NAME_SIZE 128

static int __load_fw_to_memory(struct iris_hfi_device *device)
{
	int rc = 0;
	int cleanup_rc;
	struct platform_device *pdev = device->res->pdev;
	const char *fw_name = device->res->fw_name;
	const struct firmware *firmware = NULL;
	char firmware_name[MAX_FIRMWARE_NAME_SIZE] = {0};
	struct device_node *node = NULL;
	struct resource res = {0};
	phys_addr_t phys = 0;
	size_t res_size = 0;
	ssize_t fw_size = 0;
	void *virt = NULL;
	u32 pas_id = 0;

	if (!fw_name || !(*fw_name) || !pdev) {
		dprintk(CVP_ERR, "%s: Invalid inputs\n", __func__);
		return -EINVAL;
	}
	if (strlen(fw_name) >= MAX_FIRMWARE_NAME_SIZE - 4) {
		dprintk(CVP_ERR, "%s: Invalid fw name\n", __func__);
		return -EINVAL;
	}
	scnprintf(firmware_name, ARRAY_SIZE(firmware_name), "%s.mdt", fw_name);

	rc = of_property_read_u32(pdev->dev.of_node, "pas-id", &pas_id);
	if (rc) {
		dprintk(CVP_ERR,
			"%s: error %d while reading DT for \"pas-id\"\n",
				__func__, rc);
		goto exit;
	}
	if (!pas_id || pas_id > INT_MAX) {
		rc = -EINVAL;
		goto exit;
	}

	node = of_parse_phandle(pdev->dev.of_node, "memory-region", 0);
	if (!node) {
		dprintk(CVP_ERR,
			"%s: DT error getting \"memory-region\" property\n",
				__func__);
		return -EINVAL;
	}

	rc = of_address_to_resource(node, 0, &res);
	of_node_put(node);
	if (rc) {
		dprintk(CVP_ERR,
			"%s: error %d getting \"memory-region\" resource\n",
				__func__, rc);
		goto exit;
	}
	phys = res.start;
	res_size = (size_t)resource_size(&res);
	if (!res_size) {
		rc = -EINVAL;
		goto exit;
	}

	rc = request_firmware(&firmware, firmware_name, &pdev->dev);
	if (rc) {
		dprintk(CVP_ERR, "%s: error %d requesting \"%s\"\n",
				__func__, rc, firmware_name);
		goto exit;
	}

	fw_size = qcom_mdt_get_size(firmware);
	if (fw_size <= 0 || res_size < (size_t)fw_size) {
		rc = fw_size < 0 ? fw_size : -EINVAL;
		dprintk(CVP_ERR,
			"%s: Corrupted fw image. Alloc size: %zu, fw size: %zd\n",
				__func__, res_size, fw_size);
		goto exit;
	}

	virt = memremap(phys, res_size, MEMREMAP_WC);
	if (!virt) {
		rc = -ENOMEM;
		dprintk(CVP_ERR, "%s: unable to remap firmware memory\n",
				__func__);
		goto exit;
	}

	/* Keep ownership until PAS shutdown, including a failed load/auth. */
	device->resources.fw.cookie = pas_id;
	device->resources.fw_mem = virt;
	device->resources.fw_mem_size = res_size;
	virt = NULL;
	rc = qcom_mdt_load(&pdev->dev, firmware, firmware_name,
			pas_id, device->resources.fw_mem, phys, res_size, NULL);
	if (rc) {
		dprintk(CVP_ERR, "%s: error %d loading \"%s\"\n",
				__func__, rc, firmware_name);
		goto shutdown;
	}
	rc = qcom_scm_pas_auth_and_reset(pas_id);
	if (rc) {
		dprintk(CVP_ERR, "%s: error %d authenticating \"%s\"\n",
				__func__, rc, firmware_name);
		goto shutdown;
	}
	device->resources.fw_authenticated = true;
	cleanup_rc = md_eva_static_dump_register("evafwdata",
			(uintptr_t)device->resources.fw_mem, phys,
			min_t(size_t, res_size, EVAFW_IMAGE_SIZE));
	if (cleanup_rc) {
		dprintk(CVP_WARN, "%s: minidump registration failed: %d\n",
				__func__, cleanup_rc);
	} else {
		device->resources.fw_dump_registered = true;
	}

	release_firmware(firmware);
	dprintk(CVP_CORE, "%s: firmware \"%s\" loaded successfully\n",
			__func__, firmware_name);
	return 0;

shutdown:
	cleanup_rc = unload_cvp_fw_impl(device);
	if (cleanup_rc)
		dprintk(CVP_ERR, "%s: PAS cleanup failed: %d (load error %d)\n",
			__func__, cleanup_rc, rc);
exit:
	if (virt)
		memunmap(virt);
	if (firmware)
		release_firmware(firmware);
	return rc;
}

int load_cvp_fw_impl(struct iris_hfi_device *device)
{
	if (!device || !device->res || !device->res->pdev)
		return -EINVAL;
	if (device->resources.fw.cookie)
		return device->resources.fw_authenticated ? 0 : -EBUSY;
	if (device->resources.fw_mem)
		return -EBUSY;

	return __load_fw_to_memory(device);
}

int unload_cvp_fw_impl(struct iris_hfi_device *device)
{
	int rc;

	if (!device)
		return -EINVAL;
	if (device->resources.fw.cookie) {
		rc = qcom_scm_pas_shutdown(device->resources.fw.cookie);
		if (rc)
			return rc;
		device->resources.fw.cookie = 0;
		device->resources.fw_authenticated = false;
	}
	if (device->resources.fw_dump_registered) {
		rc = md_eva_static_dump_unregister();
		if (rc)
			return rc;
		device->resources.fw_dump_registered = false;
	}
	if (device->resources.fw_mem) {
		memunmap(device->resources.fw_mem);
		device->resources.fw_mem = NULL;
		device->resources.fw_mem_size = 0;
	}
	return 0;
}
