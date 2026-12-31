// SPDX-License-Identifier: GPL-2.0
/*
 * AW87339 audio amplifiers of the Qin 2 Pro.
 *
 * Two chips share i2c@71500000 and are fed by the SC2721 headphone output:
 * 0x59 drives the speaker, 0x58 drives the earpiece (and is also switched to
 * its speaker mode for BOARD_FUNC_SPK1).  Register values and sequencing are
 * those of the stock 4.4 kernel.
 */
#define pr_fmt(fmt) "aw87339: " fmt

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_device.h>

#include "qin-aw87339.h"

#define AW87339_REG_ID		0x00
#define AW87339_REG_SYSCTRL	0x01
#define AW87339_CHIP_ID		0x39
#define AW87339_I2C_RETRIES	5

enum aw87339_mode {
	AW87339_OFF,
	AW87339_SPEAKER,
	AW87339_RECEIVER,
};

struct aw87339 {
	struct i2c_client *client;
	struct gpio_desc *reset;
	enum aw87339_mode mode;
};

/* Registers 0x01..0x0a, then the final SYSCTRL value that starts the output. */
struct aw87339_profile {
	u8 regs[10];
	u8 enable;
};

static const struct aw87339_profile aw87339_profiles[] = {
	[AW87339_SPEAKER] = {
		{ 0x06, 0xa3, 0x06, 0x05, 0x10, 0x09, 0x52, 0x06, 0x08, 0x96 },
		0x0e,
	},
	[AW87339_RECEIVER] = {
		{ 0x02, 0xab, 0x06, 0x05, 0x00, 0x0f, 0x52, 0x09, 0x08, 0x97 },
		0x0a,
	},
};

static struct aw87339 *aw87339_amps[2];
static DEFINE_MUTEX(aw87339_lock);

static int aw87339_write(struct aw87339 *aw, u8 reg, u8 val)
{
	int i, ret;

	for (i = 0; i < AW87339_I2C_RETRIES; i++) {
		ret = i2c_smbus_write_byte_data(aw->client, reg, val);
		if (!ret)
			return 0;
		usleep_range(1000, 2000);
	}
	dev_err(&aw->client->dev, "write reg 0x%02x failed: %d\n", reg, ret);
	return ret;
}

static void aw87339_hw_reset(struct aw87339 *aw)
{
	gpiod_set_value_cansleep(aw->reset, 0);
	usleep_range(2000, 3000);
	gpiod_set_value_cansleep(aw->reset, 1);
	usleep_range(2000, 3000);
}

static void aw87339_hw_off(struct aw87339 *aw)
{
	gpiod_set_value_cansleep(aw->reset, 0);
	usleep_range(2000, 3000);
}

static int aw87339_set_mode(struct aw87339 *aw, enum aw87339_mode mode)
{
	const struct aw87339_profile *p = &aw87339_profiles[mode];
	int i, ret = 0;

	if (aw->mode == mode)
		return 0;

	if (mode == AW87339_OFF) {
		ret = aw87339_write(aw, AW87339_REG_SYSCTRL, 0);
		aw87339_hw_off(aw);
		aw->mode = AW87339_OFF;
		return ret;
	}

	aw87339_hw_reset(aw);
	for (i = 0; i < ARRAY_SIZE(p->regs) && !ret; i++)
		ret = aw87339_write(aw, AW87339_REG_SYSCTRL + i, p->regs[i]);
	if (!ret)
		ret = aw87339_write(aw, AW87339_REG_SYSCTRL, p->enable);
	if (ret) {
		aw87339_hw_off(aw);
		mode = AW87339_OFF;
	}
	aw->mode = mode;
	return ret;
}

int qin_aw87339_set_speaker(int amp, bool on)
{
	int ret = -ENODEV;

	if (amp < 0 || amp >= ARRAY_SIZE(aw87339_amps))
		return -EINVAL;

	mutex_lock(&aw87339_lock);
	if (aw87339_amps[amp]) {
		/* A late speaker-off must not mute the earpiece. */
		if (!on && aw87339_amps[amp]->mode == AW87339_RECEIVER)
			ret = 0;
		else
			ret = aw87339_set_mode(aw87339_amps[amp],
					       on ? AW87339_SPEAKER : AW87339_OFF);
	}
	mutex_unlock(&aw87339_lock);
	return ret;
}

int qin_aw87339_set_receiver(bool on)
{
	struct aw87339 *aw;
	int ret = -ENODEV;

	mutex_lock(&aw87339_lock);
	aw = aw87339_amps[QIN_AW87339_L];
	if (aw) {
		/* Speaker mode wins: a late earpiece-off must not mute it. */
		if (!on && aw->mode == AW87339_SPEAKER)
			ret = 0;
		else
			ret = aw87339_set_mode(aw, on ? AW87339_RECEIVER :
					       AW87339_OFF);
	}
	mutex_unlock(&aw87339_lock);
	return ret;
}

static int aw87339_probe(struct i2c_client *client,
			 const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct aw87339 *aw;
	int amp, ret;

	if (dev->of_node)
		amp = (long)of_device_get_match_data(dev);
	else
		amp = id->driver_data;

	aw = devm_kzalloc(dev, sizeof(*aw), GFP_KERNEL);
	if (!aw)
		return -ENOMEM;
	aw->client = client;

	aw->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(aw->reset))
		return PTR_ERR(aw->reset);

	aw87339_hw_reset(aw);
	ret = i2c_smbus_read_byte_data(client, AW87339_REG_ID);
	aw87339_hw_off(aw);
	if (ret != AW87339_CHIP_ID) {
		dev_err(dev, "unexpected chip id: %d\n", ret);
		return ret < 0 ? ret : -ENODEV;
	}

	i2c_set_clientdata(client, aw);
	mutex_lock(&aw87339_lock);
	aw87339_amps[amp] = aw;
	mutex_unlock(&aw87339_lock);
	dev_info(dev, "amp %d ready\n", amp);
	return 0;
}

static int aw87339_remove(struct i2c_client *client)
{
	struct aw87339 *aw = i2c_get_clientdata(client);
	int i;

	mutex_lock(&aw87339_lock);
	aw87339_set_mode(aw, AW87339_OFF);
	for (i = 0; i < ARRAY_SIZE(aw87339_amps); i++)
		if (aw87339_amps[i] == aw)
			aw87339_amps[i] = NULL;
	mutex_unlock(&aw87339_lock);
	return 0;
}

static void aw87339_shutdown(struct i2c_client *client)
{
	struct aw87339 *aw = i2c_get_clientdata(client);

	mutex_lock(&aw87339_lock);
	aw87339_set_mode(aw, AW87339_OFF);
	mutex_unlock(&aw87339_lock);
}

static const struct i2c_device_id aw87339_id[] = {
	{ "aw87339_pa", QIN_AW87339_R },
	{ "aw87339_rcv", QIN_AW87339_L },
	{ }
};
MODULE_DEVICE_TABLE(i2c, aw87339_id);

static const struct of_device_id aw87339_of_match[] = {
	{ .compatible = "awinic,aw87339_pa",
	  .data = (void *)QIN_AW87339_R },
	{ .compatible = "awinic,aw87339_pa_receiver",
	  .data = (void *)QIN_AW87339_L },
	{ }
};
MODULE_DEVICE_TABLE(of, aw87339_of_match);

static struct i2c_driver aw87339_driver = {
	.driver = {
		.name = "qin-aw87339",
		.of_match_table = aw87339_of_match,
	},
	.probe = aw87339_probe,
	.remove = aw87339_remove,
	.shutdown = aw87339_shutdown,
	.id_table = aw87339_id,
};
#ifndef QIN_AW87339_TEST
module_i2c_driver(aw87339_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Qin 2 Pro AW87339 audio amplifier driver");
#endif
