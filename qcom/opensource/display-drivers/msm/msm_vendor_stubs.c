// SPDX-License-Identifier: GPL-2.0-only
/*
 * Stubs for vendor subsystems that are not part of this 6.6 tree.
 *
 *  - HDCP 1.x (hdcp1x) lives in Qualcomm's QSEECOM HDCP repository, which is
 *    not vendored here, and CONFIG_HDCP_QSEECOM is disabled because the 6.6
 *    tree has no QSEECOM driver.
 *  - msm_ext_display provides the USB-C DP audio/interface routing and is a
 *    separate vendor module that we do not build.
 *
 * None of these code paths can be reached with the features disabled, the
 * symbols only exist so that msm_drm.ko links.
 */

#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/soc/qcom/msm_ext_display.h>

/* ---- HDCP 1.x (QSEECOM HDCP) ---- */
void *hdcp1_init(void)
{
	return NULL;
}

void hdcp1_deinit(void *handle)
{
}

bool hdcp1_feature_supported(void *handle)
{
	return false;
}

int hdcp1_start(void *handle, u32 *aksv_msb, u32 *aksv_lsb)
{
	return -ENODEV;
}

int hdcp1_set_enc(void *handle, bool enable)
{
	return -ENODEV;
}

void hdcp1_stop(void *handle)
{
}

void hdcp1_ops_notify(void *handle, void *topology, bool is_connected)
{
}

void msm_hdcp_register_cb(struct device *dev, void *ctx,
		void (*cb)(void *ctx, u8 data))
{
}

void msm_hdcp_cache_repeater_topology(struct device *dev, void *tp)
{
}

/* ---- DP MST (needs the 6.7 topology API, disabled) ---- */
int dp_mst_init(void *dp_display)
{
	return 0;
}

void dp_mst_clear_edid_cache(void *dp_display)
{
}

/* ---- msm_ext_display (USB-C DP audio routing) ---- */
int msm_ext_disp_register_intf(struct platform_device *pdev,
		struct msm_ext_disp_init_data *init_data)
{
	return -ENODEV;
}

int msm_ext_disp_deregister_intf(struct platform_device *pdev,
		struct msm_ext_disp_init_data *init_data)
{
	return -ENODEV;
}
