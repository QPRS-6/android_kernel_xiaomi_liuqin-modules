/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/* M81 wire ABI recovered from the shipped liuqin msm_drm.ko ioctl table. */
#ifndef _UAPI_MI_DISP_H_
#define _UAPI_MI_DISP_H_

#include <linux/types.h>
#include <asm/ioctl.h>

#define MI_DISP_FLAG_BLOCK 0
#define MI_DISP_FLAG_NONBLOCK 1
/* Wire revision, not a promise that every panel implements every feature. */
#define MI_DISP_FEATURE_VERSION 0x0100
#define MI_DISP_MAX 2

/* Only the physically implemented M81 scalar operations are named here. */
#define DISP_FEATURE_DIMMING 0
#define DISP_FEATURE_HBM_BACKLIGHT 22

enum disp_event_type {
	MI_DISP_EVENT_POWER = 0,
	MI_DISP_EVENT_BACKLIGHT = 1,
	MI_DISP_EVENT_FOD = 2,
	MI_DISP_EVENT_DOZE = 3,
	MI_DISP_EVENT_FPS = 4,
	MI_DISP_EVENT_BRIGHTNESS_CLONE = 5,
	MI_DISP_EVENT_51_BRIGHTNESS = 6,
	MI_DISP_EVENT_HBM = 7,
	MI_DISP_EVENT_DC = 8,
	MI_DISP_EVENT_PANEL_DEAD = 9,
	MI_DISP_EVENT_PANEL_EVENT = 10,
	MI_DISP_EVENT_DDIC_RESOLUTION = 11,
	MI_DISP_EVENT_FLAT_MODE = 12,
	MI_DISP_EVENT_MAX,
};

struct disp_base {
	__u32 flag;
	__u32 disp_id;
};

struct disp_version {
	struct disp_base base;
	__u32 version;
};

struct disp_feature_req {
	struct disp_base base;
	__u32 feature_id;
	__s32 feature_val;
	__u32 tx_len;
	__u32 tx_reserved;
	__aligned_u64 tx_ptr;
	__u32 rx_len;
	__u32 rx_reserved;
	__aligned_u64 rx_ptr;
};

struct disp_doze_brightness_req {
	struct disp_base base;
	__u32 doze_brightness;
};

struct disp_panel_info {
	struct disp_base base;
	__u32 info_len;
	__u32 reserved;
	__aligned_u64 info;
};

struct disp_wp_info {
	struct disp_base base;
	__u32 info_len;
	__u32 reserved;
	__aligned_u64 info;
};

struct disp_fps_info {
	struct disp_base base;
	__u32 fps;
};

struct disp_event_req {
	struct disp_base base;
	__u32 type;
};

struct disp_event {
	__s32 disp_id;
	__u32 type;
	__u32 length;
};

struct disp_event_resp {
	struct disp_event base;
	__u8 data[];
};

struct disp_dsi_cmd_req {
	struct disp_base base;
	__u8 tx_state;
	__u8 tx_reserved[3];
	__u32 tx_len;
	__aligned_u64 tx_ptr;
	__u8 rx_state;
	__u8 rx_reserved[3];
	__u32 rx_len;
	__aligned_u64 rx_ptr;
};

struct disp_brightness_req {
	struct disp_base base;
	__u32 brightness;
	__u32 brightness_clone;
};

struct disp_manufacturer_info_req {
	struct disp_base base;
	__aligned_u64 wp_info;
	__aligned_u64 maxbrightness;
	__aligned_u64 manufacturer_time;
	__u32 wp_info_len;
	__u32 max_brightness_len;
	__u32 manufacturer_time_len;
	__u32 reserved;
};

struct disp_local_hbm_req {
	struct disp_base base;
	__u32 local_hbm_value;
};

#define MI_DISP_IOCTL_VERSION _IOR('D', 0x00, struct disp_version)
#define MI_DISP_IOCTL_SET_FEATURE _IOWR('D', 0x01, struct disp_feature_req)
#define MI_DISP_IOCTL_SET_DOZE_BRIGHTNESS _IOW('D', 0x02, struct disp_doze_brightness_req)
#define MI_DISP_IOCTL_GET_DOZE_BRIGHTNESS _IOR('D', 0x03, struct disp_doze_brightness_req)
#define MI_DISP_IOCTL_GET_PANEL_INFO _IOWR('D', 0x04, struct disp_panel_info)
#define MI_DISP_IOCTL_GET_WP_INFO _IOWR('D', 0x05, struct disp_wp_info)
#define MI_DISP_IOCTL_GET_FPS _IOR('D', 0x06, struct disp_fps_info)
#define MI_DISP_IOCTL_REGISTER_EVENT _IOW('D', 0x07, struct disp_event_req)
#define MI_DISP_IOCTL_DEREGISTER_EVENT _IOW('D', 0x08, struct disp_event_req)
#define MI_DISP_IOCTL_WRITE_DSI_CMD _IOW('D', 0x09, struct disp_dsi_cmd_req)
#define MI_DISP_IOCTL_READ_DSI_CMD _IOWR('D', 0x0a, struct disp_dsi_cmd_req)
#define MI_DISP_IOCTL_GET_BRIGHTNESS _IOR('D', 0x0b, struct disp_brightness_req)
/* nr 0x0c is an empty slot in this device's shipped table. */
#define MI_DISP_IOCTL_GET_MANUFACTURER_INFO _IOWR('D', 0x0d, struct disp_manufacturer_info_req)
#define MI_DISP_IOCTL_SET_LOCAL_HBM _IOW('D', 0x0e, struct disp_local_hbm_req)
#define MI_DISP_IOCTL_GET_FEATURE _IOWR('D', 0x0f, struct disp_feature_req)

#endif
