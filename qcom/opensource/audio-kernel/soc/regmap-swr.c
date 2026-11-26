// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2015-2017, The Linux Foundation. All rights reserved.
 */

#include <linux/device.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/regmap.h>
#include <linux/module.h>
#include <linux/init.h>
#include <asm/unaligned.h>
#include <soc/soundwire.h>

/* All shipped SWR codecs use native 16-bit addresses and 8-bit values. */
#define SWR_REG_BYTES 2
#define SWR_VAL_BYTES 1
#define SWR_PAIR_BYTES (SWR_REG_BYTES + SWR_VAL_BYTES)

static bool regmap_swr_config_supported(const struct regmap_config *config)
{
	return config && config->reg_bits == 16 && config->val_bits == 8 &&
		!config->pad_bits && (config->reg_stride == 0 || config->reg_stride == 1) &&
		(config->reg_format_endian == REGMAP_ENDIAN_DEFAULT ||
		 config->reg_format_endian == REGMAP_ENDIAN_NATIVE) &&
		(config->val_format_endian == REGMAP_ENDIAN_DEFAULT ||
		 config->val_format_endian == REGMAP_ENDIAN_NATIVE);
}

static int regmap_swr_gather_write(void *context,
				const void *reg, size_t reg_size,
				const void *val, size_t val_len)
{
	struct device *dev = context;
	struct swr_device *swr = to_swr_device(dev);
	int i, ret = 0;
	u16 reg_addr = 0;
	u8 *value;

	if (swr == NULL) {
		dev_err(dev, "%s: swr device is NULL\n", __func__);
		return -EINVAL;
	}
	if (reg_size != SWR_REG_BYTES || !val_len) {
		dev_err(dev, "%s: reg size %zd bytes not supported\n",
			__func__, reg_size);
		return -EINVAL;
	}
	reg_addr = get_unaligned((const u16 *)reg);
	if (val_len - 1 > U16_MAX - reg_addr)
		return -EOVERFLOW;
	for (i = 0; i < val_len; i++) {
		value = (u8 *)val + i;
		ret = swr_write(swr, swr->dev_num, (reg_addr + i), value);
		if (ret < 0) {
			dev_err(dev, "%s: write reg 0x%x failed, err %d\n",
				__func__, (reg_addr + i), ret);
			break;
		}
	}
	return ret;
}

static int regmap_swr_raw_multi_reg_write(void *context, const void *data,
					  size_t count)
{
	struct device *dev = context;
	struct swr_device *swr = to_swr_device(dev);
	size_t num_regs;
	int i = 0;
	int ret = 0;
	u16 *reg;
	u8 *val;
	u8 *buf;

	if (swr == NULL) {
		dev_err(dev, "%s: swr device is NULL\n", __func__);
		return -EINVAL;
	}

	if (!count || count % SWR_PAIR_BYTES) {
		dev_err(dev, "%s: incomplete register/value pair\n", __func__);
		return -EINVAL;
	}
	num_regs = count / SWR_PAIR_BYTES;

	reg = kcalloc(num_regs, sizeof(u16), GFP_KERNEL);
	if (!reg)
		return -ENOMEM;

	val = kcalloc(num_regs, sizeof(u8), GFP_KERNEL);
	if (!val) {
		ret = -ENOMEM;
		goto mem_fail;
	}

	buf = (u8 *)data;
	for (i = 0; i < num_regs; i++) {
		reg[i] = get_unaligned((const u16 *)buf);
		buf += SWR_REG_BYTES;
		val[i] = *buf;
		buf += SWR_VAL_BYTES;
	}
	ret = swr_bulk_write(swr, swr->dev_num, reg, val, num_regs);
	if (ret)
		dev_err(dev, "%s: multi reg write failed\n", __func__);

	kfree(val);
mem_fail:
	kfree(reg);
	return ret;
}

static int regmap_swr_write(void *context, const void *data, size_t count)
{
	if (count < SWR_PAIR_BYTES)
		return -EINVAL;

	if (count > SWR_PAIR_BYTES)
		return regmap_swr_raw_multi_reg_write(context, data, count);
	else
		return regmap_swr_gather_write(context, data, SWR_REG_BYTES,
					       data + SWR_REG_BYTES,
					       count - SWR_REG_BYTES);
}

static int regmap_swr_read(void *context,
			const void *reg, size_t reg_size,
			void *val, size_t val_size)
{
	struct device *dev = context;
	struct swr_device *swr = to_swr_device(dev);
	int ret = 0;
	u16 reg_addr = 0;

	if (swr == NULL) {
		dev_err(dev, "%s: swr is NULL\n", __func__);
		return -EINVAL;
	}
	if (reg_size != SWR_REG_BYTES || !val_size) {
		dev_err(dev, "%s: register size %zd bytes not supported\n",
			__func__, reg_size);
		return -EINVAL;
	}
	reg_addr = get_unaligned((const u16 *)reg);
	if (val_size - 1 > U16_MAX - reg_addr)
		return -EOVERFLOW;
	ret = swr_read(swr, swr->dev_num, reg_addr, val, val_size);
	if (ret < 0)
		dev_err(dev, "%s: codec reg 0x%x read failed %d\n",
			__func__, reg_addr, ret);
	return ret;
}

static struct regmap_bus regmap_swr = {
	.write = regmap_swr_write,
	.gather_write = regmap_swr_gather_write,
	.read = regmap_swr_read,
	.reg_format_endian_default = REGMAP_ENDIAN_NATIVE,
	.val_format_endian_default = REGMAP_ENDIAN_NATIVE,
};

struct regmap *__regmap_init_swr(struct swr_device *swr,
				 const struct regmap_config *config,
				 struct lock_class_key *lock_key,
				 const char *lock_name)
{
	if (!regmap_swr_config_supported(config))
		return ERR_PTR(-EOPNOTSUPP);
	return __regmap_init(&swr->dev, &regmap_swr, &swr->dev, config,
			   lock_key, lock_name);
}
EXPORT_SYMBOL(__regmap_init_swr);

struct regmap *__devm_regmap_init_swr(struct swr_device *swr,
				      const struct regmap_config *config,
				      struct lock_class_key *lock_key,
				      const char *lock_name)
{
	if (!regmap_swr_config_supported(config))
		return ERR_PTR(-EOPNOTSUPP);
	return __devm_regmap_init(&swr->dev, &regmap_swr, &swr->dev, config,
				lock_key, lock_name);
}
EXPORT_SYMBOL(__devm_regmap_init_swr);

MODULE_LICENSE("GPL v2");
