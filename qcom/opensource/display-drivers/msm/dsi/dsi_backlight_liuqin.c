// SPDX-License-Identifier: GPL-2.0-only
/* Original liuqin external KTZ8866 protocol, hosted in msm_drm as on stock.
 * Display regulators retain LCD bias ownership. Probe never toggles the bias
 * or HW_EN GPIOs and never substitutes another board's chip configuration.
 */
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>

#include "dsi_panel.h"
#include "dsi_backlight_liuqin.h"
#include "dsi_backlight_liuqin_lut.h"

#define LIUQIN_BL_DEVICE_ID 0x01
#define LIUQIN_BL_LSB 0x04
#define LIUQIN_BL_MSB 0x05
#define LIUQIN_BL_ENABLE 0x08
#define LIUQIN_BL_ON 0x7f
#define LIUQIN_BL_OFF 0x1f
#define LIUQIN_BL_ENABLE_BIT 0x40

struct liuqin_backlight {
	struct i2c_client *client;
	bool applied_valid;
	u32 applied_level;
	u16 applied_raw;
};

/* The live M81 tree has exactly one controller. Dual KTZ on M80 is not this
 * device and is deliberately not selected from a generic name or first probe.
 */
static DEFINE_MUTEX(liuqin_bl_lock);
static struct liuqin_backlight *liuqin_bl;

bool liuqin_backlight_supported(struct dsi_panel *panel)
{
	u64 id;

	if (!panel || panel->bl_config.type != DSI_BACKLIGHT_EXTERNAL ||
	    !panel->utils.read_u64)
		return false;
	if (panel->utils.read_u64(panel->utils.data, "mi,panel-id", &id))
		return false;
	return id == 0x004d383150420200ULL || id == 0x004d383150360200ULL;
}

int liuqin_backlight_ready(struct dsi_panel *panel)
{
	int ret;

	if (!liuqin_backlight_supported(panel))
		return -EOPNOTSUPP;
	mutex_lock(&liuqin_bl_lock);
	ret = liuqin_bl ? 0 : -EPROBE_DEFER;
	mutex_unlock(&liuqin_bl_lock);
	return ret;
}

static int liuqin_bl_read(struct liuqin_backlight *bl, u8 *enable, u16 *raw)
{
	int control, lsb, msb;

	control = i2c_smbus_read_byte_data(bl->client, LIUQIN_BL_ENABLE);
	if (control < 0)
		return control;
	lsb = i2c_smbus_read_byte_data(bl->client, LIUQIN_BL_LSB);
	if (lsb < 0)
		return lsb;
	msb = i2c_smbus_read_byte_data(bl->client, LIUQIN_BL_MSB);
	if (msb < 0)
		return msb;
	*enable = control;
	*raw = (msb << 3) | (lsb & 7);
	return 0;
}

static int liuqin_bl_program(struct liuqin_backlight *bl, u16 raw)
{
	u8 old_enable;
	u16 old_raw;
	int ret, cleanup;
	bool enable_changed = false;

	ret = liuqin_bl_read(bl, &old_enable, &old_raw);
	if (ret)
		return ret;
	/* Original M81 enable/disable bytes and zero-level discharge delay.
	 * Brightness is not published until all required SMBus writes finish.
	 */
	if (!raw || !(old_enable & LIUQIN_BL_ENABLE_BIT)) {
		/* An errored SMBus completion can still have reached the chip. */
		enable_changed = true;
		ret = i2c_smbus_write_byte_data(bl->client, LIUQIN_BL_ENABLE,
					       raw ? LIUQIN_BL_ON : LIUQIN_BL_OFF);
		if (ret < 0) {
			cleanup = i2c_smbus_write_byte_data(bl->client,
						LIUQIN_BL_ENABLE, LIUQIN_BL_OFF);
			if (cleanup < 0)
				dev_err(&bl->client->dev,
					"KTZ8866 uncertain enable safe-off failed: %d\n", cleanup);
			usleep_range(10000, 10010);
			return ret;
		}
		if (!raw)
			usleep_range(10000, 10010);
	}
	ret = i2c_smbus_write_byte_data(bl->client, LIUQIN_BL_LSB, raw & 7);
	if (ret < 0)
		goto rollback;
	ret = i2c_smbus_write_byte_data(bl->client, LIUQIN_BL_MSB, raw >> 3);
	if (ret < 0)
		goto rollback;
	return 0;

rollback:
	/* Finite restoration of the old brightness pair. An initial enable is
	 * turned back off on error; a zero request stays off even if BRT fails.
	 * Cleanup failures are reported, never accepted as applied brightness.
	 */
	cleanup = i2c_smbus_write_byte_data(bl->client, LIUQIN_BL_LSB, old_raw & 7);
	if (cleanup < 0)
		dev_err(&bl->client->dev, "KTZ8866 LSB rollback failed: %d\n", cleanup);
	cleanup = i2c_smbus_write_byte_data(bl->client, LIUQIN_BL_MSB, old_raw >> 3);
	if (cleanup < 0)
		dev_err(&bl->client->dev, "KTZ8866 MSB rollback failed: %d\n", cleanup);
	if (raw && enable_changed) {
		cleanup = i2c_smbus_write_byte_data(bl->client, LIUQIN_BL_ENABLE, LIUQIN_BL_OFF);
		if (cleanup < 0)
			dev_err(&bl->client->dev, "KTZ8866 disable rollback failed: %d\n", cleanup);
	}
	return ret;
}

int liuqin_backlight_set(struct dsi_panel *panel, u32 level)
{
	int raw, ret;

	if (!liuqin_backlight_supported(panel))
		return -EOPNOTSUPP;
	if (level && !panel->panel_initialized)
		return -EHOSTDOWN;
	raw = liuqin_bl_raw(level);
	if (raw < 0)
		return raw;
	mutex_lock(&liuqin_bl_lock);
	if (!liuqin_bl) {
		ret = -ENODEV;
		goto out;
	}
	liuqin_bl->applied_valid = false;
	ret = liuqin_bl_program(liuqin_bl, raw);
	if (!ret) {
		liuqin_bl->applied_level = level;
		liuqin_bl->applied_raw = raw;
		liuqin_bl->applied_valid = true;
	}
out:
	mutex_unlock(&liuqin_bl_lock);
	return ret;
}

int liuqin_backlight_get(struct dsi_panel *panel)
{
	u8 enable;
	u16 raw;
	int ret;

	if (!liuqin_backlight_supported(panel))
		return -EOPNOTSUPP;
	mutex_lock(&liuqin_bl_lock);
	if (!liuqin_bl) {
		ret = -ENODEV;
		goto out;
	}
	ret = liuqin_bl_read(liuqin_bl, &enable, &raw);
	if (ret)
		goto out;
	if (!(enable & LIUQIN_BL_ENABLE_BIT) || !raw)
		ret = 0;
	else if (liuqin_bl->applied_valid && raw == liuqin_bl->applied_raw)
		ret = liuqin_bl->applied_level;
	else
		ret = liuqin_bl_level_from_raw(raw);
out:
	mutex_unlock(&liuqin_bl_lock);
	return ret;
}

static int liuqin_bl_probe(struct i2c_client *client)
{
	struct liuqin_backlight *bl;
	int id;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_SMBUS_BYTE_DATA))
		return -EOPNOTSUPP;
	bl = devm_kzalloc(&client->dev, sizeof(*bl), GFP_KERNEL);
	if (!bl)
		return -ENOMEM;
	bl->client = client;
	/* Original probe reads only device ID; leave Bootloader chip and bias
	 * setup intact, with no fabricated ID on a failed read.
	 */
	id = i2c_smbus_read_byte_data(client, LIUQIN_BL_DEVICE_ID);
	if (id < 0)
		return dev_err_probe(&client->dev, id, "KTZ8866 device ID read failed\n");
	mutex_lock(&liuqin_bl_lock);
	if (liuqin_bl) {
		mutex_unlock(&liuqin_bl_lock);
		return -EBUSY;
	}
	i2c_set_clientdata(client, bl);
	liuqin_bl = bl;
	mutex_unlock(&liuqin_bl_lock);
	dev_info(&client->dev, "liuqin KTZ8866 controller bound, ID=%02x\n", id);
	return 0;
}

static void liuqin_bl_remove(struct i2c_client *client)
{
	struct liuqin_backlight *bl = i2c_get_clientdata(client);
	int ret;

	mutex_lock(&liuqin_bl_lock);
	if (liuqin_bl == bl) {
		ret = liuqin_bl_program(bl, 0);
		if (ret)
			dev_err(&client->dev, "KTZ8866 shutdown failed: %d\n", ret);
		liuqin_bl = NULL;
	}
	mutex_unlock(&liuqin_bl_lock);
}

static const struct of_device_id liuqin_bl_match[] = {
	{ .compatible = "ktz,ktz8866" },
	{},
};
MODULE_DEVICE_TABLE(of, liuqin_bl_match);

static struct i2c_driver liuqin_bl_driver = {
	.driver = {
		.name = "liuqin-ktz8866",
		.of_match_table = liuqin_bl_match,
		.suppress_bind_attrs = true,
	},
	.probe = liuqin_bl_probe,
	.remove = liuqin_bl_remove,
};

int liuqin_backlight_register(void)
{
	return i2c_add_driver(&liuqin_bl_driver);
}

void liuqin_backlight_unregister(void)
{
	i2c_del_driver(&liuqin_bl_driver);
}
