/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _MI_DISP_FEATURE_H_
#define _MI_DISP_FEATURE_H_

#include <linux/types.h>
#include <drm/mi_disp.h>

struct class;
struct device;
struct dsi_display;

struct device *mi_disp_feature_create(struct class *class,
		struct dsi_display *display, unsigned int id);
void mi_disp_feature_destroy(struct device *parent);
char *mi_disp_feature_devnode(const struct device *dev, umode_t *mode);
int mi_disp_feature_attach(struct device *parent, struct dsi_display *display,
		unsigned int id);
void mi_disp_feature_detach(struct device *parent, struct dsi_display *display);
int mi_disp_feature_event_notify(struct dsi_display *display, u32 type, u32 value);
int mi_disp_ioctl_execute(struct dsi_display *display, unsigned int cmd, void *data);

#endif
