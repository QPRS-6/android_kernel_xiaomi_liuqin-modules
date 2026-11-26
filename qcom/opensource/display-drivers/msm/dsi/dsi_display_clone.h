/* SPDX-License-Identifier: GPL-2.0-only */
/* M81 composer brightness state; this interface never programs the backlight. */
#ifndef _DSI_DISPLAY_CLONE_H_
#define _DSI_DISPLAY_CLONE_H_

#include <linux/types.h>

struct device;
struct drm_connector;
struct dsi_display;
struct thermal_cooling_device;

#define DSI_DISPLAY_CLONE_MAX_THERMAL_STATE 200

/**
 * struct dsi_display_clone - bounded M81 brightness_clone contract
 * @dev: Class child, protected by the private class lifetime lock.
 * @connector: Connector owning @dev, protected by the same lifetime lock.
 * @initialized: Configuration was initialized for an identified M81 panel.
 * @requested: Original u32 request, before either software clamp.
 * @brightness: Effective composer clone value, not applied hardware brightness.
 * @max: Stock DT maximum, default 4095 (independent of hardware BL units).
 * @normal_max: Stock normal maximum, independently defaulting to 4095.
 * @thermal_max: Clone-domain limit from the genuine clone cooling state.
 * @thermal_dimming: Android performs thermal dimming; don't clamp clone state.
 *
 * Value fields are protected by panel_lock. Initialization/deinitialization
 * follows the existing display resource lifetime. Sysfs removal drains active
 * callbacks before that lifetime can release the panel.
 */
struct dsi_display_clone {
	struct device *dev;
	struct drm_connector *connector;
	bool initialized;
	u32 requested;
	u32 brightness;
	u32 max;
	u32 normal_max;
	u32 thermal_max;
	bool thermal_dimming;
};

void dsi_display_clone_init(struct dsi_display *display);
void dsi_display_clone_deinit(struct dsi_display *display);
/* Drain char-device hardware callbacks before taking the display mutex. */
void dsi_display_clone_disconnect(struct dsi_display *display);
int dsi_display_clone_attach(struct dsi_display *display,
		struct drm_connector *connector);
void dsi_display_clone_detach(struct dsi_display *display,
		struct drm_connector *connector);

int dsi_display_clone_set_brightness(struct dsi_display *display, u32 value);
int dsi_display_clone_get_brightness(struct dsi_display *display, u32 *value);
int dsi_display_clone_get_max_brightness(struct dsi_display *display, u32 *value);
void dsi_display_clone_reset_thermal_limit(struct dsi_display *display,
		struct drm_connector *connector);
void dsi_display_clone_cooling_notify(struct dsi_display *display,
		struct drm_connector *connector,
		struct thermal_cooling_device *cdev, unsigned long state);

#endif /* _DSI_DISPLAY_CLONE_H_ */
