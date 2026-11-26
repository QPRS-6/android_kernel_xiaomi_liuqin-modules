// SPDX-License-Identifier: GPL-2.0-only
/* Real MI display event device. No event is a hardware-ready acknowledgement. */
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#include "mi_disp_feature.h"

#define MI_DISP_EVENT_SPACE 4096

struct mi_disp_pending_event {
	struct list_head link;
	u32 offset;
	struct {
		struct disp_event base;
		u32 value;
	} event;
};

struct mi_disp_feature {
	struct device dev;
	struct cdev cdev;
	struct mutex display_lock;
	struct dsi_display *display[MI_DISP_MAX];
	struct list_head clients;
	bool dead;
};

struct mi_disp_client {
	struct mi_disp_feature *feature;
	struct list_head link;
	struct list_head events;
	struct mutex read_lock;
	wait_queue_head_t wait;
	u32 subscriptions[MI_DISP_MAX];
	u32 space;
	bool overflow;
};

/* This lock protects publication, clients, subscriptions and pending events.
 * Producers may be called with a panel lock held; they never take display_lock.
 */
static DEFINE_SPINLOCK(mi_disp_event_lock);
static struct mi_disp_feature *mi_disp_active;

static bool mi_disp_event_supported(u32 type)
{
	return type == MI_DISP_EVENT_POWER || type == MI_DISP_EVENT_BACKLIGHT ||
		type == MI_DISP_EVENT_FPS || type == MI_DISP_EVENT_BRIGHTNESS_CLONE;
}

static bool mi_disp_read_ready(struct mi_disp_client *client)
{
	unsigned long flags;
	bool ready;

	spin_lock_irqsave(&mi_disp_event_lock, flags);
	ready = !list_empty(&client->events) || client->overflow ||
		client->feature->dead;
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	return ready;
}

int mi_disp_feature_event_notify(struct dsi_display *display, u32 type, u32 value)
{
	struct mi_disp_feature *feature;
	struct mi_disp_client *client;
	struct mi_disp_pending_event *event;
	unsigned long flags;
	u32 id;
	int ret = 0;

	if (!display || type >= MI_DISP_EVENT_MAX)
		return -EINVAL;
	if (!mi_disp_event_supported(type))
		return -EOPNOTSUPP;
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	feature = mi_disp_active;
	if (!feature || feature->dead)
		goto out; /* No live subscribers exist before/after publication. */
	for (id = 0; id < MI_DISP_MAX; id++)
		if (feature->display[id] == display)
			break;
	if (id == MI_DISP_MAX)
		goto out;
	list_for_each_entry(client, &feature->clients, link) {
		if (!(client->subscriptions[id] & BIT(type)))
			continue;
		if (client->space < sizeof(event->event)) {
			client->overflow = true;
			ret = -ENOSPC;
			wake_up_interruptible(&client->wait);
			continue;
		}
		event = kzalloc(sizeof(*event), GFP_ATOMIC);
		if (!event) {
			client->overflow = true;
			ret = -ENOMEM;
			wake_up_interruptible(&client->wait);
			continue;
		}
		event->event.base.disp_id = id;
		event->event.base.type = type;
		event->event.base.length = sizeof(event->event);
		event->event.value = value;
		client->space -= sizeof(event->event);
		list_add_tail(&event->link, &client->events);
		wake_up_interruptible(&client->wait);
	}
out:
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	return ret;
}

static int mi_disp_open(struct inode *inode, struct file *file)
{
	struct mi_disp_feature *feature = container_of(inode->i_cdev,
			struct mi_disp_feature, cdev);
	struct mi_disp_client *client;
	unsigned long flags;
	int ret;

	/* cdev_device_add ties the embedded cdev's lifetime to this device. */
	get_device(&feature->dev);
	client = kzalloc(sizeof(*client), GFP_KERNEL);
	if (!client) {
		put_device(&feature->dev);
		return -ENOMEM;
	}
	client->feature = feature;
	client->space = MI_DISP_EVENT_SPACE;
	INIT_LIST_HEAD(&client->events);
	mutex_init(&client->read_lock);
	init_waitqueue_head(&client->wait);
	ret = stream_open(inode, file);
	if (ret)
		goto free;
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	if (feature->dead) {
		spin_unlock_irqrestore(&mi_disp_event_lock, flags);
		ret = -ENODEV;
		goto free;
	}
	list_add_tail(&client->link, &feature->clients);
	file->private_data = client;
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	return 0;
free:
	kfree(client);
	put_device(&feature->dev);
	return ret;
}

static int mi_disp_release(struct inode *inode, struct file *file)
{
	struct mi_disp_client *client = file->private_data;
	struct mi_disp_feature *feature = client->feature;
	struct mi_disp_pending_event *event, *next;
	unsigned long flags;

	spin_lock_irqsave(&mi_disp_event_lock, flags);
	list_del(&client->link);
	list_for_each_entry_safe(event, next, &client->events, link) {
		list_del(&event->link);
		kfree(event);
	}
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	file->private_data = NULL;
	kfree(client);
	put_device(&feature->dev);
	return 0;
}

static __poll_t mi_disp_poll(struct file *file, struct poll_table_struct *wait)
{
	struct mi_disp_client *client = file->private_data;
	unsigned long flags;
	__poll_t mask = 0;

	poll_wait(file, &client->wait, wait);
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	if (!list_empty(&client->events))
		mask |= EPOLLIN | EPOLLRDNORM;
	if (client->overflow)
		mask |= EPOLLERR;
	if (client->feature->dead)
		mask |= EPOLLHUP;
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	return mask;
}

static ssize_t mi_disp_read(struct file *file, char __user *buffer,
		size_t count, loff_t *offset)
{
	struct mi_disp_client *client = file->private_data;
	struct mi_disp_pending_event *event;
	unsigned long flags;
	ssize_t copied = 0;
	u32 length;
	bool complete;
	int ret;

	if (!count)
		return 0;
	ret = mutex_lock_interruptible(&client->read_lock);
	if (ret)
		return ret;
	while (copied < count) {
		spin_lock_irqsave(&mi_disp_event_lock, flags);
		if (list_empty(&client->events)) {
			if (copied) {
				spin_unlock_irqrestore(&mi_disp_event_lock, flags);
				break;
			}
			if (client->overflow) {
				client->overflow = false;
				copied = -EOVERFLOW;
			} else if (client->feature->dead) {
				copied = 0;
			} else if (file->f_flags & O_NONBLOCK) {
				copied = -EAGAIN;
			} else {
				spin_unlock_irqrestore(&mi_disp_event_lock, flags);
				mutex_unlock(&client->read_lock);
				ret = wait_event_interruptible(client->wait,
						mi_disp_read_ready(client));
				if (ret)
					return ret;
				ret = mutex_lock_interruptible(&client->read_lock);
				if (ret)
					return ret;
				continue;
			}
			spin_unlock_irqrestore(&mi_disp_event_lock, flags);
			break;
		}
		event = list_first_entry(&client->events,
				struct mi_disp_pending_event, link);
		length = min_t(size_t, sizeof(event->event) - event->offset,
				count - copied);
		spin_unlock_irqrestore(&mi_disp_event_lock, flags);
		/* Keep the event and its entire budget reserved while copying. Only
		 * this reader can mutate its offset; release waits for active file IO.
		 * A copy fault does not consume any of this event (stock semantics).
		 */
		if (copy_to_user(buffer + copied, (u8 *)&event->event + event->offset,
				length)) {
			if (!copied)
				copied = -EFAULT;
			break;
		}
		copied += length;
		spin_lock_irqsave(&mi_disp_event_lock, flags);
		event->offset += length;
		complete = event->offset == sizeof(event->event);
		if (complete) {
			list_del(&event->link);
			client->space += sizeof(event->event);
		}
		spin_unlock_irqrestore(&mi_disp_event_lock, flags);
		if (complete)
			kfree(event);
	}
	mutex_unlock(&client->read_lock);
	return copied;
}

static const unsigned int mi_disp_ioctl_commands[] = {
	MI_DISP_IOCTL_VERSION, MI_DISP_IOCTL_SET_FEATURE,
	MI_DISP_IOCTL_SET_DOZE_BRIGHTNESS, MI_DISP_IOCTL_GET_DOZE_BRIGHTNESS,
	MI_DISP_IOCTL_GET_PANEL_INFO, MI_DISP_IOCTL_GET_WP_INFO,
	MI_DISP_IOCTL_GET_FPS, MI_DISP_IOCTL_REGISTER_EVENT,
	MI_DISP_IOCTL_DEREGISTER_EVENT, MI_DISP_IOCTL_WRITE_DSI_CMD,
	MI_DISP_IOCTL_READ_DSI_CMD, MI_DISP_IOCTL_GET_BRIGHTNESS, 0,
	MI_DISP_IOCTL_GET_MANUFACTURER_INFO, MI_DISP_IOCTL_SET_LOCAL_HBM,
	MI_DISP_IOCTL_GET_FEATURE,
};

static long mi_disp_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct mi_disp_client *client = file->private_data;
	struct mi_disp_feature *feature = client->feature;
	union {
		struct disp_feature_req feature;
		struct disp_manufacturer_info_req manufacturer;
		struct disp_version version;
		struct disp_event_req event;
		struct disp_doze_brightness_req doze;
		struct disp_panel_info panel;
		struct disp_wp_info wp;
		struct disp_fps_info fps;
		struct disp_dsi_cmd_req dsi;
		struct disp_brightness_req brightness;
		struct disp_local_hbm_req lhbm;
	} data = {};
	struct disp_base *base = &data.feature.base;
	unsigned int nr = _IOC_NR(cmd), size = _IOC_SIZE(cmd);
	unsigned long flags;
	int ret;

	if (nr >= ARRAY_SIZE(mi_disp_ioctl_commands) || !cmd ||
			cmd != mi_disp_ioctl_commands[nr])
		return -ENOTTY;
	if (size > sizeof(data))
		return -E2BIG;
	/* Even the shipped _IOR requests contain input display selection. Copy
	 * the request, but never copy uninitialised stack bytes back to userspace.
	 */
	if (copy_from_user(&data, (void __user *)arg, size))
		return -EFAULT;
	if (base->disp_id >= MI_DISP_MAX || base->flag > MI_DISP_FLAG_NONBLOCK)
		return -EINVAL;
	ret = mutex_lock_interruptible(&feature->display_lock);
	if (ret)
		return ret;
	if (feature->dead || !feature->display[base->disp_id]) {
		ret = -ENODEV;
		goto out;
	}
	if (cmd == MI_DISP_IOCTL_VERSION) {
		data.version.version = MI_DISP_FEATURE_VERSION;
		ret = 0;
	} else if (cmd == MI_DISP_IOCTL_REGISTER_EVENT ||
			cmd == MI_DISP_IOCTL_DEREGISTER_EVENT) {
		if (data.event.type >= MI_DISP_EVENT_MAX) {
			ret = -EINVAL;
			goto out;
		}
		if (!mi_disp_event_supported(data.event.type)) {
			ret = -EOPNOTSUPP;
			goto out;
		}
		spin_lock_irqsave(&mi_disp_event_lock, flags);
		if (cmd == MI_DISP_IOCTL_REGISTER_EVENT)
			client->subscriptions[base->disp_id] |= BIT(data.event.type);
		else
			client->subscriptions[base->disp_id] &= ~BIT(data.event.type);
		spin_unlock_irqrestore(&mi_disp_event_lock, flags);
		ret = 0;
	} else {
		ret = mi_disp_ioctl_execute(feature->display[base->disp_id], cmd, &data);
	}
out:
	mutex_unlock(&feature->display_lock);
	if (!ret && (_IOC_DIR(cmd) & _IOC_READ) &&
			copy_to_user((void __user *)arg, &data, size))
		return -EFAULT;
	return ret;
}

static const struct file_operations mi_disp_fops = {
	.owner = THIS_MODULE,
	.open = mi_disp_open,
	.release = mi_disp_release,
	.read = mi_disp_read,
	.poll = mi_disp_poll,
	.unlocked_ioctl = mi_disp_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = compat_ptr_ioctl,
#endif
	.llseek = no_llseek,
};

char *mi_disp_feature_devnode(const struct device *dev, umode_t *mode)
{
	if (!dev->devt)
		return NULL;
	return kasprintf(GFP_KERNEL, "mi_display/%s", dev_name(dev));
}

static void mi_disp_feature_release(struct device *dev)
{
	struct mi_disp_feature *feature = container_of(dev,
			struct mi_disp_feature, dev);

	kfree(feature);
}

static void mi_disp_feature_stop(struct mi_disp_feature *feature)
{
	struct mi_disp_client *client;
	unsigned long flags;

	mutex_lock(&feature->display_lock);
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	feature->dead = true;
	memset(feature->display, 0, sizeof(feature->display));
	if (mi_disp_active == feature)
		mi_disp_active = NULL;
	list_for_each_entry(client, &feature->clients, link)
		wake_up_interruptible(&client->wait);
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	mutex_unlock(&feature->display_lock);
}

struct device *mi_disp_feature_create(struct class *class,
		struct dsi_display *display, unsigned int id)
{
	struct mi_disp_feature *feature;
	unsigned long flags;
	dev_t devt;
	int ret;

	if (!class || !display || id >= MI_DISP_MAX)
		return ERR_PTR(-EINVAL);
	feature = kzalloc(sizeof(*feature), GFP_KERNEL);
	if (!feature)
		return ERR_PTR(-ENOMEM);
	ret = alloc_chrdev_region(&devt, 0, 1, "mi_display");
	if (ret) {
		kfree(feature);
		return ERR_PTR(ret);
	}
	mutex_init(&feature->display_lock);
	INIT_LIST_HEAD(&feature->clients);
	feature->dead = true;
	device_initialize(&feature->dev);
	feature->dev.devt = devt;
	feature->dev.class = class;
	feature->dev.release = mi_disp_feature_release;
	ret = dev_set_name(&feature->dev, "disp_feature");
	if (ret)
		goto free;
	cdev_init(&feature->cdev, &mi_disp_fops);
	feature->cdev.owner = THIS_MODULE;
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	if (mi_disp_active) {
		spin_unlock_irqrestore(&mi_disp_event_lock, flags);
		ret = -EBUSY;
		goto free;
	}
	feature->display[id] = display;
	feature->dead = false;
	mi_disp_active = feature;
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	/* Publish a complete live endpoint before the device-add uevent. cdev may
	 * be opened even when device_add subsequently fails; retain those refs.
	 */
	ret = cdev_device_add(&feature->cdev, &feature->dev);
	if (ret) {
		mi_disp_feature_stop(feature);
		goto free;
	}
	return &feature->dev;
free:
	unregister_chrdev_region(devt, 1);
	put_device(&feature->dev);
	return ERR_PTR(ret);
}

int mi_disp_feature_attach(struct device *parent, struct dsi_display *display,
		unsigned int id)
{
	struct mi_disp_feature *feature;
	unsigned long flags;
	int ret = 0;

	if (!parent || !display || id >= MI_DISP_MAX)
		return -EINVAL;
	feature = container_of(parent, struct mi_disp_feature, dev);
	mutex_lock(&feature->display_lock);
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	if (feature->dead)
		ret = -ENODEV;
	else if (feature->display[id] && feature->display[id] != display)
		ret = -EBUSY;
	else
		feature->display[id] = display;
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	mutex_unlock(&feature->display_lock);
	return ret;
}

void mi_disp_feature_detach(struct device *parent, struct dsi_display *display)
{
	struct mi_disp_feature *feature;
	unsigned long flags;
	unsigned int id;

	if (!parent || !display)
		return;
	feature = container_of(parent, struct mi_disp_feature, dev);
	/* Drain hardware ioctls before the connector/panel can be released. */
	mutex_lock(&feature->display_lock);
	spin_lock_irqsave(&mi_disp_event_lock, flags);
	for (id = 0; id < MI_DISP_MAX; id++)
		if (feature->display[id] == display)
			feature->display[id] = NULL;
	spin_unlock_irqrestore(&mi_disp_event_lock, flags);
	mutex_unlock(&feature->display_lock);
}

void mi_disp_feature_destroy(struct device *parent)
{
	struct mi_disp_feature *feature;

	if (!parent)
		return;
	feature = container_of(parent, struct mi_disp_feature, dev);
	mi_disp_feature_stop(feature);
	cdev_device_del(&feature->cdev, &feature->dev);
	unregister_chrdev_region(feature->dev.devt, 1);
	/* Open files keep their old event device alive; reprobe cannot rebind them. */
	put_device(&feature->dev);
}
