/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef _CAM_SUBDEV_NODE_H_
#define _CAM_SUBDEV_NODE_H_

struct v4l2_subdev;

/**
 * cam_subdev_register_node() - register one camera sub-device node
 * @sd: sub-device already registered with v4l2_device_register_subdev()
 *
 * The caller must serialize registration against sub-device unregistration.
 * This adapter supports the camera core ioctl, control and event interfaces;
 * it is not a replacement for the generic pad or multiplexed-stream API.
 * No node is created without V4L2_SUBDEV_FL_HAS_DEVNODE. An existing node is
 * left untouched. On failure, the caller must unregister @sd through
 * v4l2_device_unregister_subdev(), which also remains the normal teardown API.
 *
 * Return: 0 on success, or a negative error code.
 */
int cam_subdev_register_node(struct v4l2_subdev *sd);

#endif /* _CAM_SUBDEV_NODE_H_ */
