// SPDX-License-Identifier: GPL-2.0-only
/* M81 MI ioctls operate on the same real panel/controller as DRM/backlight. */
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <drm/drm_mipi_dsi.h>

#include "dsi_backlight_liuqin.h"
#include "dsi_display.h"
#include "dsi_display_clone.h"
#include "dsi_display_mi.h"
#include "dsi_panel.h"
#include "mi_disp_feature.h"
#include "sde_connector.h"
#include "sde_kms.h"
#include "sde_vm.h"

static struct sde_kms *mi_disp_get_kms(struct dsi_display *display)
{
	struct drm_connector *connector = display->mi.clone.connector;
	struct msm_drm_private *priv;

	if (!connector || !connector->dev || !connector->dev->dev_private)
		return NULL;
	priv = connector->dev->dev_private;
	return priv->kms ? to_sde_kms(priv->kms) : NULL;
}

static int mi_disp_set_feature(struct dsi_display *display,
		struct disp_feature_req *req)
{
	struct dsi_panel *panel = display->panel;
	struct sde_kms *kms;
	struct dsi_panel_cmd_set *set;
	u32 value;
	int ret;

	if (!liuqin_backlight_supported(panel))
		return -EOPNOTSUPP;
	if (req->tx_len || req->rx_len || req->base.flag == MI_DISP_FLAG_NONBLOCK)
		return -EOPNOTSUPP;
	if (req->feature_id != DISP_FEATURE_DIMMING &&
			req->feature_id != DISP_FEATURE_HBM_BACKLIGHT)
		return -EOPNOTSUPP;
	if (req->feature_val < 0 ||
			(req->feature_id == DISP_FEATURE_DIMMING && req->feature_val > 1))
		return -EINVAL;
	if (req->feature_id == DISP_FEATURE_HBM_BACKLIGHT &&
			req->feature_val > panel->bl_config.bl_max_level)
		return -EINVAL;
	/* The selected shipped M81 trees contain ON, not an OFF command. */
	if (req->feature_id == DISP_FEATURE_DIMMING && !req->feature_val)
		return -EOPNOTSUPP;
	kms = mi_disp_get_kms(display);
	if (!kms)
		return -ENODEV;
	sde_vm_lock(kms);
	if (!sde_vm_owns_hw(kms)) {
		ret = -EAGAIN;
		goto vm_unlock;
	}
	mutex_lock(&display->display_lock);
	mutex_lock(&panel->panel_lock);
	if (!panel->panel_initialized || panel->power_mode != SDE_MODE_DPMS_ON ||
			panel->mi.doze) {
		ret = -EHOSTDOWN;
		goto panel_unlock;
	}
	if (atomic_read(&panel->esd_recovery_pending)) {
		ret = -EAGAIN;
		goto panel_unlock;
	}
	if (req->feature_id == DISP_FEATURE_DIMMING) {
		if (panel->mi.lhbm_nits || panel->mi.hbm_active) {
			ret = -EBUSY;
			goto panel_unlock;
		}
		if (!panel->cur_mode || !panel->cur_mode->priv_info) {
			ret = -ENODATA;
			goto panel_unlock;
		}
		set = &panel->cur_mode->priv_info->cmd_sets[DSI_CMD_SET_MI_DIMMINGON];
		if (!set->count) {
			ret = -EOPNOTSUPP;
			goto panel_unlock;
		}
		ret = dsi_panel_tx_cmd_set(panel, DSI_CMD_SET_MI_DIMMINGON);
	} else {
		/* Shipped feature 22 programs DDIC register 0x51, NOT KTZ LED current.
		 * Keep its endian policy and the genuine MIPI host transfer. KTZ uses
		 * the vendor's separate backlight sysfs path with thermal/scale caps.
		 */
		value = req->feature_val;
		if (panel->bl_config.bl_inverted_dbv)
			value = ((value & 0xff) << 8) | (value >> 8);
		ret = mipi_dsi_dcs_set_display_brightness(&panel->mipi_device, value);
	}
panel_unlock:
	mutex_unlock(&panel->panel_lock);
	mutex_unlock(&display->display_lock);
vm_unlock:
	sde_vm_unlock(kms);
	return ret;
}

static int mi_disp_get_brightness(struct dsi_display *display,
		struct disp_brightness_req *req)
{
	struct dsi_panel *panel = display->panel;
	int level;

	if (!liuqin_backlight_supported(panel))
		return -EOPNOTSUPP;
	mutex_lock(&panel->panel_lock);
	if (!panel->bl_config.bl_max_level || !display->mi.clone.initialized) {
		mutex_unlock(&panel->panel_lock);
		return -ENODATA;
	}
	level = liuqin_backlight_get(panel);
	if (level >= 0) {
		req->brightness = mult_frac((u32)level,
				panel->bl_config.brightness_max_level,
				panel->bl_config.bl_max_level);
		req->brightness_clone = display->mi.clone.brightness;
	}
	mutex_unlock(&panel->panel_lock);
	return level < 0 ? level : 0;
}

static int mi_disp_get_fps(struct dsi_display *display, struct disp_fps_info *req)
{
	u32 fps;

	mutex_lock(&display->mi.lock);
	fps = display->mi.state[DSI_DISPLAY_MI_FPS];
	mutex_unlock(&display->mi.lock);
	/* This state is produced only by the actual completed mode programming. */
	if (!fps)
		return -ENODATA;
	req->fps = fps;
	return 0;
}

int mi_disp_ioctl_execute(struct dsi_display *display, unsigned int cmd, void *data)
{
	if (!display || !display->panel || !data)
		return -EINVAL;
	switch (cmd) {
	case MI_DISP_IOCTL_SET_FEATURE:
		return mi_disp_set_feature(display, data);
	case MI_DISP_IOCTL_GET_BRIGHTNESS:
		return mi_disp_get_brightness(display, data);
	case MI_DISP_IOCTL_GET_FPS:
		return mi_disp_get_fps(display, data);
	default:
		/* Never turn an unimplemented panel operation into a cache or success. */
		return -EOPNOTSUPP;
	}
}
