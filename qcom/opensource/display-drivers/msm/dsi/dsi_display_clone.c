// SPDX-License-Identifier: GPL-2.0-only
/*
 * M81 brightness_clone recovered from the shipped msm_drm.ko. Clone state is
 * a composer input, not a second hardware backlight control or a readiness bit.
 * The effective clone is sent to genuine MI event subscribers. The vendor
 * MiBrightness consumer, not this setter, converts it to hardware backlight.
 */
#include <linux/device.h>
#include <linux/err.h>
#include <linux/kstrtox.h>
#include <linux/kernel.h>
#include <linux/math64.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/thermal.h>

#include "dsi_backlight_liuqin.h"
#include "dsi_display.h"
#include "dsi_display_clone.h"
#include "mi_disp_feature.h"

static DEFINE_MUTEX(mi_display_clone_lock);
static struct class *mi_display_clone_class;
static struct device *mi_display_clone_parent;
static struct dsi_display *mi_display_clone_slots[2];

void dsi_display_clone_init(struct dsi_display *display)
{
	struct dsi_display_clone *clone;
	struct dsi_parser_utils *utils;
	u32 value;

	if (!display || !display->panel)
		return;
	clone = &display->mi.clone;
	if (clone->initialized || !liuqin_backlight_supported(display->panel))
		return;
	utils = &display->panel->utils;

	clone->max = 4095;
	if (utils->read_u32 && !utils->read_u32(utils->data,
			"mi,max-brightness-clone", &value))
		clone->max = value;
	clone->normal_max = 4095;
	if (utils->read_u32 && !utils->read_u32(utils->data,
			"mi,normal-max-brightness-clone", &value))
		clone->normal_max = value;
	clone->thermal_dimming = utils->read_bool &&
			utils->read_bool(utils->data, "mi,thermal-dimming-flag");
	clone->thermal_max = clone->max;
	clone->requested = 0;
	clone->brightness = 0;
	clone->initialized = true;
}

int dsi_display_clone_set_brightness(struct dsi_display *display, u32 value)
{
	struct dsi_display_clone *clone;
	int ret;

	if (!display || !display->panel)
		return -EINVAL;
	clone = &display->mi.clone;
	mutex_lock(&display->panel->panel_lock);
	if (!clone->initialized) {
		mutex_unlock(&display->panel->panel_lock);
		return -EOPNOTSUPP;
	}
	clone->requested = value;
	if (!clone->thermal_dimming)
		value = min(value, clone->thermal_max);
	clone->brightness = min(value, clone->max);
	value = clone->brightness;
	/* Keep cache and subscriber FIFO order identical across concurrent writes. */
	ret = mi_disp_feature_event_notify(display,
			MI_DISP_EVENT_BRIGHTNESS_CLONE, value);
	mutex_unlock(&display->panel->panel_lock);
	return ret;
}

int dsi_display_clone_get_brightness(struct dsi_display *display, u32 *value)
{
	struct dsi_display_clone *clone;
	int ret = 0;

	if (!display || !display->panel || !value)
		return -EINVAL;
	clone = &display->mi.clone;
	mutex_lock(&display->panel->panel_lock);
	if (clone->initialized)
		*value = clone->brightness;
	else
		ret = -EOPNOTSUPP;
	mutex_unlock(&display->panel->panel_lock);
	return ret;
}

int dsi_display_clone_get_max_brightness(struct dsi_display *display, u32 *value)
{
	struct dsi_display_clone *clone;
	int ret = 0;

	if (!display || !display->panel || !value)
		return -EINVAL;
	clone = &display->mi.clone;
	mutex_lock(&display->panel->panel_lock);
	if (clone->initialized)
		*value = clone->max;
	else
		ret = -EOPNOTSUPP;
	mutex_unlock(&display->panel->panel_lock);
	return ret;
}

static ssize_t brightness_clone_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	u32 value;

	if (dsi_display_clone_get_brightness(dev_get_drvdata(dev), &value))
		return -EINVAL;
	return sysfs_emit(buf, "%u\n", value);
}

static ssize_t brightness_clone_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	unsigned long long value;
	int ret;

	ret = kstrtoull(buf, 0, &value);
	if (ret)
		return ret;
	/* Stock accepts a u64 and then narrows to u32, including wrapped inputs. */
	ret = dsi_display_clone_set_brightness(dev_get_drvdata(dev), (u32)value);
	sysfs_notify(&dev->kobj, NULL, "brightness_clone");
	if (ret)
		return ret;
	return count;
}

static ssize_t max_brightness_clone_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	u32 value;

	if (dsi_display_clone_get_max_brightness(dev_get_drvdata(dev), &value))
		return -EINVAL;
	return sysfs_emit(buf, "%u\n", value);
}

static DEVICE_ATTR_RW(brightness_clone);
static DEVICE_ATTR_RO(max_brightness_clone);

static struct attribute *mi_display_clone_attrs[] = {
	&dev_attr_brightness_clone.attr,
	&dev_attr_max_brightness_clone.attr,
	NULL,
};

static const struct attribute_group mi_display_clone_group = {
	.attrs = mi_display_clone_attrs,
};

static const struct attribute_group *mi_display_clone_groups[] = {
	&mi_display_clone_group,
	NULL,
};

/* Caller holds mi_display_clone_lock; never destroy another display's class. */
static void mi_display_clone_destroy_empty_class(void)
{
	if (!mi_display_clone_class || mi_display_clone_slots[0] ||
			mi_display_clone_slots[1])
		return;
	mi_disp_feature_destroy(mi_display_clone_parent);
	mi_display_clone_parent = NULL;
	class_destroy(mi_display_clone_class);
	mi_display_clone_class = NULL;
}

int dsi_display_clone_attach(struct dsi_display *display,
		struct drm_connector *connector)
{
	struct dsi_display_clone *clone;
	struct device *dev;
	unsigned int id;
	int ret = 0;

	if (!display || !display->panel || !connector)
		return -EINVAL;
	clone = &display->mi.clone;

	mutex_lock(&mi_display_clone_lock);
	if (!clone->initialized)
		goto out; /* Generic panels retain their existing interface. */
	if (!display->panel->type) {
		ret = -EINVAL;
		goto out;
	}
	id = strncmp(display->panel->type, "primary", 7) ? 1 : 0;
	if (clone->dev) {
		ret = clone->connector == connector ? 0 : -EBUSY;
		goto out;
	}
	if (mi_display_clone_slots[id]) {
		ret = -EBUSY;
		goto out;
	}
	if (!mi_display_clone_class) {
		mi_display_clone_class = class_create("mi_display");
		if (IS_ERR(mi_display_clone_class)) {
			ret = PTR_ERR(mi_display_clone_class);
			mi_display_clone_class = NULL;
			goto out;
		}
		/* Keep both the shipped sysfs/genfs path and the genuine cdev name. */
		mi_display_clone_class->devnode = mi_disp_feature_devnode;
		mi_display_clone_parent = mi_disp_feature_create(mi_display_clone_class,
				display, id);
		if (IS_ERR(mi_display_clone_parent)) {
			ret = PTR_ERR(mi_display_clone_parent);
			mi_display_clone_parent = NULL;
			class_destroy(mi_display_clone_class);
			mi_display_clone_class = NULL;
			goto out;
		}
	}
	ret = mi_disp_feature_attach(mi_display_clone_parent, display, id);
	if (ret) {
		mi_display_clone_destroy_empty_class();
		goto out;
	}
	dev = device_create_with_groups(mi_display_clone_class,
			mi_display_clone_parent, 0, display,
			mi_display_clone_groups, "disp-DSI-%u", id);
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		mi_disp_feature_detach(mi_display_clone_parent, display);
		mi_display_clone_destroy_empty_class();
		goto out;
	}
	clone->dev = dev;
	clone->connector = connector;
	mi_display_clone_slots[id] = display;
out:
	mutex_unlock(&mi_display_clone_lock);
	return ret;
}

/* No callback takes the lifetime lock: unregister can drain them under it. */
static void mi_display_clone_detach_locked(struct dsi_display *display)
{
	struct dsi_display_clone *clone = &display->mi.clone;
	struct device *dev = clone->dev;
	unsigned int id;

	if (!dev)
		return;
	clone->dev = NULL;
	clone->connector = NULL;
	for (id = 0; id < ARRAY_SIZE(mi_display_clone_slots); id++)
		if (mi_display_clone_slots[id] == display)
			mi_display_clone_slots[id] = NULL;
	/* device_unregister removes the supplied groups and drains active sysfs
	 * show/store callbacks before the caller can release the panel.
	 */
	device_unregister(dev);
	mi_disp_feature_detach(mi_display_clone_parent, display);
	mi_display_clone_destroy_empty_class();
}

void dsi_display_clone_detach(struct dsi_display *display,
		struct drm_connector *connector)
{
	if (!display || !connector)
		return;
	mutex_lock(&mi_display_clone_lock);
	if (display->mi.clone.connector == connector)
		mi_display_clone_detach_locked(display);
	mutex_unlock(&mi_display_clone_lock);
}

void dsi_display_clone_disconnect(struct dsi_display *display)
{
	if (!display)
		return;
	mutex_lock(&mi_display_clone_lock);
	mi_display_clone_detach_locked(display);
	mutex_unlock(&mi_display_clone_lock);
}

void dsi_display_clone_deinit(struct dsi_display *display)
{
	if (!display)
		return;
	mutex_lock(&mi_display_clone_lock);
	mi_display_clone_detach_locked(display);
	if (display->mi.clone.initialized && display->panel) {
		mutex_lock(&display->panel->panel_lock);
		display->mi.clone.initialized = false;
		mutex_unlock(&display->panel->panel_lock);
	} else
		display->mi.clone.initialized = false;
	mutex_unlock(&mi_display_clone_lock);
}

/* The real cooling device starts at state 200, including connector reprobe. */
void dsi_display_clone_reset_thermal_limit(struct dsi_display *display,
		struct drm_connector *connector)
{
	if (!display || !connector)
		return;
	mutex_lock(&mi_display_clone_lock);
	if (!display->mi.clone.initialized || !display->panel ||
			(display->mi.clone.connector &&
			 display->mi.clone.connector != connector))
		goto out;
	mutex_lock(&display->panel->panel_lock);
	if (display->mi.clone.initialized)
		display->mi.clone.thermal_max = display->mi.clone.max;
	mutex_unlock(&display->panel->panel_lock);
out:
	mutex_unlock(&mi_display_clone_lock);
}

void dsi_display_clone_cooling_notify(struct dsi_display *display,
		struct drm_connector *connector,
		struct thermal_cooling_device *cdev, unsigned long state)
{
	struct dsi_display_clone *clone;
	bool notify;

	if (!display || !connector || !cdev || !state ||
			state > DSI_DISPLAY_CLONE_MAX_THERMAL_STATE)
		return;
	clone = &display->mi.clone;
	mutex_lock(&mi_display_clone_lock);
	if (!clone->initialized || !display->panel ||
			(clone->connector && clone->connector != connector)) {
		mutex_unlock(&mi_display_clone_lock);
		return;
	}
	mutex_lock(&display->panel->panel_lock);
	clone->thermal_max = div_u64((u64)clone->max * state,
			DSI_DISPLAY_CLONE_MAX_THERMAL_STATE);
	notify = clone->thermal_dimming;
	mutex_unlock(&display->panel->panel_lock);
	mutex_unlock(&mi_display_clone_lock);
	/* Stock M81 publishes the genuine cooling state for Android to consume.
	 * Do not alter effective clone brightness when Android owns dimming.
	 * The existing connector hardware safety cap remains independently active.
	 */
	if (notify)
		sysfs_notify(&cdev->device.kobj, NULL, "cur_state");
}
