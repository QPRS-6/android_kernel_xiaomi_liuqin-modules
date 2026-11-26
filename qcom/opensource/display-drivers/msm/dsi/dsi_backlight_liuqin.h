/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _DSI_BACKLIGHT_LIUQIN_H_
#define _DSI_BACKLIGHT_LIUQIN_H_

#include <linux/types.h>

struct dsi_panel;

bool liuqin_backlight_supported(struct dsi_panel *panel);
int liuqin_backlight_register(void);
void liuqin_backlight_unregister(void);
int liuqin_backlight_ready(struct dsi_panel *panel);
int liuqin_backlight_set(struct dsi_panel *panel, u32 level);
int liuqin_backlight_get(struct dsi_panel *panel);

#endif
