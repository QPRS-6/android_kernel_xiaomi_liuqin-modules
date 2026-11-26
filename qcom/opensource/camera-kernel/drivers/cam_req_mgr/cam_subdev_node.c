// SPDX-License-Identifier: GPL-2.0-only
/* Camera-private V4L2 sub-device nodes using exported V4L2 interfaces. */

#include <linux/err.h>
#include <linux/errno.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/version.h>

#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-subdev.h>

#include "cam_subdev_node.h"

struct cam_subdev_video_node {
	struct video_device video;
	struct v4l2_subdev *sd;
	bool *registration_released;
};

#if defined(CONFIG_VIDEO_V4L2_SUBDEV_API)
static int cam_subdev_node_open(struct file *file)
{
	struct video_device *vdev = video_devdata(file);
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(vdev);
	struct v4l2_subdev_fh *fh;
	static struct lock_class_key state_lock_key;
	int rc;

	if (!sd->v4l2_dev || !video_is_registered(vdev))
		return -ENODEV;

	fh = kzalloc(sizeof(*fh), GFP_KERNEL);
	if (!fh)
		return -ENOMEM;

	fh->state = __v4l2_subdev_state_alloc(sd,
		"cam-subdev-fh->state->lock", &state_lock_key);
	if (IS_ERR(fh->state)) {
		rc = PTR_ERR(fh->state);
		kfree(fh);
		return rc;
	}

	v4l2_fh_init(&fh->vfh, vdev);
	v4l2_fh_add(&fh->vfh);
	file->private_data = &fh->vfh;

#if defined(CONFIG_MEDIA_CONTROLLER)
	if (vdev->v4l2_dev->mdev && vdev->v4l2_dev->mdev->dev) {
		struct device *dev = vdev->v4l2_dev->mdev->dev;
		struct module *owner;

		if (!dev->driver) {
			rc = -ENODEV;
			goto err;
		}
		owner = dev->driver->owner;
		if (!try_module_get(owner)) {
			rc = -EBUSY;
			goto err;
		}
		fh->owner = owner;
	}
#endif

	if (sd->internal_ops && sd->internal_ops->open) {
		rc = sd->internal_ops->open(sd, fh);
		if (rc < 0)
			goto err;
	}

	return 0;

err:
	module_put(fh->owner);
	v4l2_fh_del(&fh->vfh);
	v4l2_fh_exit(&fh->vfh);
	__v4l2_subdev_state_free(fh->state);
	kfree(fh);
	file->private_data = NULL;
	return rc;
}

static int cam_subdev_node_close(struct file *file)
{
	struct video_device *vdev = video_devdata(file);
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(vdev);
	struct v4l2_fh *vfh = file->private_data;
	struct v4l2_subdev_fh *fh = to_v4l2_subdev_fh(vfh);

	/* Like the native subdev API, close may follow unregistration. */
	if (sd->internal_ops && sd->internal_ops->close)
		sd->internal_ops->close(sd, fh);
	module_put(fh->owner);
	v4l2_fh_del(vfh);
	v4l2_fh_exit(vfh);
	__v4l2_subdev_state_free(fh->state);
	kfree(fh);
	file->private_data = NULL;
	return 0;
}

static long cam_subdev_node_default_ioctl(struct file *file, void *fh,
	bool valid_prio, unsigned int cmd, void *arg)
{
	struct video_device *vdev = video_devdata(file);
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(vdev);

	if (cmd == VIDIOC_SUBDEV_QUERYCAP) {
		struct v4l2_subdev_capability *cap = arg;

		memset(cap->reserved, 0, sizeof(cap->reserved));
		cap->version = LINUX_VERSION_CODE;
		cap->capabilities =
			test_bit(V4L2_FL_SUBDEV_RO_DEVNODE, &vdev->flags) ?
			V4L2_SUBDEV_CAP_RO_SUBDEV : 0;
		return 0;
	}

	/* In particular, VIDIOC_CAM_CONTROL keeps its real core callback. */
	return v4l2_subdev_call(sd, core, ioctl, cmd, arg);
}

static int cam_subdev_node_subscribe_event(struct v4l2_fh *fh,
	const struct v4l2_event_subscription *sub)
{
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(fh->vdev);
	struct v4l2_event_subscription subscription = *sub;

	return v4l2_subdev_call(sd, core, subscribe_event, fh, &subscription);
}

static int cam_subdev_node_unsubscribe_event(struct v4l2_fh *fh,
	const struct v4l2_event_subscription *sub)
{
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(fh->vdev);
	struct v4l2_event_subscription subscription = *sub;

	return v4l2_subdev_call(sd, core, unsubscribe_event, fh, &subscription);
}

static const struct v4l2_ioctl_ops cam_subdev_node_ioctl_ops = {
	.vidioc_subscribe_event = cam_subdev_node_subscribe_event,
	.vidioc_unsubscribe_event = cam_subdev_node_unsubscribe_event,
	.vidioc_default = cam_subdev_node_default_ioctl,
};

static long cam_subdev_node_ioctl(struct file *file, unsigned int cmd,
	unsigned long arg)
{
	struct video_device *vdev = video_devdata(file);
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(vdev);

	if (!sd->v4l2_dev || !video_is_registered(vdev))
		return -ENODEV;
	if (cmd == VIDIOC_DQEVENT && !(sd->flags & V4L2_SUBDEV_FL_HAS_EVENTS))
		return -ENOTTY;

	/* Includes genuine control-handler dispatch, event dequeue and usercopy. */
	return video_ioctl2(file, cmd, arg);
}

#ifdef CONFIG_COMPAT
static long cam_subdev_node_compat_ioctl32(struct file *file, unsigned int cmd,
	unsigned long arg)
{
	struct video_device *vdev = video_devdata(file);
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(vdev);

	if (!sd->v4l2_dev || !video_is_registered(vdev))
		return -ENODEV;
	/* The V4L2 core already routes standard compat ioctls to unlocked_ioctl. */
	return v4l2_subdev_call(sd, core, compat_ioctl32, cmd, arg);
}
#endif
#else /* CONFIG_VIDEO_V4L2_SUBDEV_API */
static int cam_subdev_node_open(struct file *file)
{
	return -ENODEV;
}

static int cam_subdev_node_close(struct file *file)
{
	return -ENODEV;
}

static long cam_subdev_node_ioctl(struct file *file, unsigned int cmd,
	unsigned long arg)
{
	return -ENODEV;
}

#ifdef CONFIG_COMPAT
static long cam_subdev_node_compat_ioctl32(struct file *file, unsigned int cmd,
	unsigned long arg)
{
	return -ENODEV;
}
#endif
#endif /* CONFIG_VIDEO_V4L2_SUBDEV_API */

static __poll_t cam_subdev_node_poll(struct file *file, poll_table *wait)
{
	struct video_device *vdev = video_devdata(file);
	struct v4l2_subdev *sd = vdev_to_v4l2_subdev(vdev);
	struct v4l2_fh *fh = file->private_data;

	if (!(sd->flags & V4L2_SUBDEV_FL_HAS_EVENTS))
		return EPOLLERR;
	poll_wait(file, &fh->wait, wait);
	return v4l2_event_pending(fh) ? EPOLLPRI : 0;
}

static const struct v4l2_file_operations cam_subdev_node_fops = {
	.owner = THIS_MODULE,
	.open = cam_subdev_node_open,
	.release = cam_subdev_node_close,
	.unlocked_ioctl = cam_subdev_node_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = cam_subdev_node_compat_ioctl32,
#endif
	.poll = cam_subdev_node_poll,
};

static void cam_subdev_video_node_release(struct video_device *vdev)
{
	struct cam_subdev_video_node *node =
		container_of(vdev, struct cam_subdev_video_node, video);
	struct v4l2_subdev *sd = node->sd;

	if (node->registration_released)
		*node->registration_released = true;
	if (sd->devnode == vdev)
		sd->devnode = NULL;

	/*
	 * A registration failure only releases the new node. The caller still
	 * owns the registered subdev and its module reference. Normal subdev
	 * unregistration clears v4l2_dev before unregistering the video device.
	 */
	if (!sd->v4l2_dev) {
		struct module *owner = !sd->owner_v4l2_dev ? sd->owner : NULL;

		/* The callback can free sd, so do not access it afterwards. */
		if (sd->internal_ops && sd->internal_ops->release)
			sd->internal_ops->release(sd);
		module_put(owner);
	}
	kfree(node);
}

int cam_subdev_register_node(struct v4l2_subdev *sd)
{
	struct cam_subdev_video_node *node;
	struct video_device *vdev;
	bool released = false;
	int rc;

	if (!sd)
		return -EINVAL;
	if (!(sd->flags & V4L2_SUBDEV_FL_HAS_DEVNODE))
		return 0;
	if (!sd->v4l2_dev)
		return -EINVAL;
	if (sd->devnode)
		return 0;

	node = kzalloc(sizeof(*node), GFP_KERNEL);
	if (!node)
		return -ENOMEM;
	node->sd = sd;
	node->registration_released = &released;
	vdev = &node->video;
	video_set_drvdata(vdev, sd);
	strscpy(vdev->name, sd->name, sizeof(vdev->name));
	vdev->dev_parent = sd->dev;
	vdev->v4l2_dev = sd->v4l2_dev;
	vdev->fops = &cam_subdev_node_fops;
	vdev->release = cam_subdev_video_node_release;
	vdev->ctrl_handler = sd->ctrl_handler;
#if defined(CONFIG_VIDEO_V4L2_SUBDEV_API)
	vdev->ioctl_ops = &cam_subdev_node_ioctl_ops;
#endif
	sd->devnode = vdev;

	/* The cdev pins the adapter's fops owner; subdev ownership stays in core. */
	rc = video_register_device(vdev, VFL_TYPE_SUBDEV, -1);
	if (rc < 0) {
		/* device_register failure can already have invoked our release. */
		if (!released)
			cam_subdev_video_node_release(vdev);
		return rc;
	}
	node->registration_released = NULL;

#if defined(CONFIG_MEDIA_CONTROLLER)
	sd->entity.info.dev.major = VIDEO_MAJOR;
	sd->entity.info.dev.minor = vdev->minor;
	if (vdev->v4l2_dev->mdev &&
		(!vdev->intf_devnode ||
		 !media_create_intf_link(&sd->entity, &vdev->intf_devnode->intf,
			 MEDIA_LNK_FL_ENABLED | MEDIA_LNK_FL_IMMUTABLE))) {
		/* Only this node is rolled back, never another subdev's node. */
		video_unregister_device(vdev);
		return -ENOMEM;
	}
#endif
	return 0;
}
