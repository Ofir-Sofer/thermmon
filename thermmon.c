// SPDX-License-Identifier: GPL-2.0

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/string.h>
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/irqflags.h>

#define THERMMON_DEV_COUNT 1
#define THERMMON_FIRST_MINOR 0
#define THERMMON_NAME "thermmon"
#define THERMMON_CRC8_POLY_REFLECTED 0x8C
#define THERMMON_SKIP_ROM 0xCC
#define THERMMON_CONVERT_T 0x44
#define THERMMON_CONVERT_MS 750
#define THERMMON_READ_SCRATCHPAD 0xBE
#define THERMMON_SCRATCHPAD_SIZE 9

/* 1-Wire standard-speed slot timings in microseconds (Maxim AN126) */
#define THERMMON_T_A_US 6	/* write 1 / read: initial low pulse */
#define THERMMON_T_B_US 64	/* write 1: release time */
#define THERMMON_T_C_US 60	/* write 0: low time */
#define THERMMON_T_D_US 10	/* write 0: release time */
#define THERMMON_T_E_US 9	/* read: wait before sampling */
#define THERMMON_T_F_US 55	/* read: rest of the slot */
#define THERMMON_T_H_US 480	/* reset: low pulse */
#define THERMMON_T_I_US 70	/* reset: wait before sampling presence */
#define THERMMON_T_J_US 410	/* reset: rest of the slot */

/**
 * struct thermmon_comm_ops - bit-level access to the 1-Wire bus
 * @reset: Send a reset pulse and wait for the presence pulse. Returns 0 if
 *   a device answered, or a negative errno (for example -ENODEV) if not.
 * @write_bit: Write a single bit (0 or 1) to the bus. Returns 0 on success,
 *   or a negative errno.
 * @read_bit: Read a single bit from the bus. Returns the bit (0 or 1), or a
 *   negative errno on failure.
 *
 * Every callback receives the opaque @context pointer that belongs to the
 * implementation, for example the GPIO handle of the real bus, or the state of
 * a simulated sensor. Callers pass it back unchanged and never look inside it.
 *
 * All timing is handled inside the implementation, so callers only deal in
 * bits.
 */
struct thermmon_comm_ops {
	int (*reset)(void *context);
	int (*write_bit)(void *context, int bit);
	int (*read_bit)(void *context);
};

/**
 * enum thermmon_fake_stage - what the simulated sensor expects next
 * @THERMMON_FAKE_ROM_CMD: waiting for a ROM command (after a reset)
 * @THERMMON_FAKE_FUNC_CMD: waiting for a function command
 * @THERMMON_FAKE_SENDING: sending the scratchpad to the reader
 */
enum thermmon_fake_stage {
	THERMMON_FAKE_ROM_CMD,
	THERMMON_FAKE_FUNC_CMD,
	THERMMON_FAKE_SENDING,
};

/**
 * struct thermmon_fake - state of a simulated DS18B20
 * @scratchpad: the 9 bytes the sensor returns, the last one being the CRC
 * @stage: what the sensor expects next
 * @rx_byte: command byte being assembled from written bits (LSB first)
 * @rx_bits: number of bits of @rx_byte received so far
 * @tx_bit: index of the next scratchpad bit to send (0 to 71)
 */
struct thermmon_fake {
	u8 scratchpad[THERMMON_SCRATCHPAD_SIZE];
	enum thermmon_fake_stage stage;
	u8 rx_byte;
	int rx_bits;
	int tx_bit;
};

/**
 * struct thermmon_gpio - state of the real 1-Wire bus on a GPIO pin
 * @data: the open-drain GPIO line connected to the sensor's DATA wire
 */
struct thermmon_gpio {
	struct gpio_desc *data;
};

static dev_t thermmon_dev;
static struct cdev thermmon_cdev;
static struct class *thermmon_class;
static const struct thermmon_comm_ops *thermmon_ops;
static void *thermmon_ctx;
static struct thermmon_fake thermmon_fake_dev;
static DEFINE_MUTEX(thermmon_lock);

static int thermmon_read_byte(const struct thermmon_comm_ops *ops,
			      void *context)
{
	int i, bit, res = 0;

	for (i = 0; i < BITS_PER_BYTE; i++) {
		bit = ops->read_bit(context);
		if (bit < 0) {
			pr_err("read_bit failed: %d\n", bit);
			return bit;
		}
		res |= (bit << i);
	}
	return res;
}

static int thermmon_write_byte(const struct thermmon_comm_ops *ops,
			       void *context, int byte)
{
	int i, bit, ret;

	for (i = 0; i < BITS_PER_BYTE; i++) {
		bit = (byte >> i) & 1;
		ret = ops->write_bit(context, bit);
		if (ret < 0) {
			pr_err("write_bit failed: %d\n", ret);
			return ret;
		}
	}
	return 0;
}

static int thermmon_raw_to_mc(u8 low_byte, u8 high_byte)
{
	s16 combined;

	combined = (s16)((high_byte << 8) | low_byte);
	return combined * 125 / 2;
}

static u8 thermmon_crc8(const u8 *crc_data, size_t data_length)
{
	size_t i, j, lowest_bit;

	u8 reg = 0;

	for (i = 0; i < data_length; i++) {
		reg ^= crc_data[i];
		for (j = 0; j < BITS_PER_BYTE; j++) {
			lowest_bit = reg & 1;
			reg >>= 1;
			if (lowest_bit)
				reg ^= THERMMON_CRC8_POLY_REFLECTED;
		}
	}

	return reg;
}

static const u8 thermmon_fake_data[THERMMON_SCRATCHPAD_SIZE - 1] = {
	0x91, 0x01, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10,
};

static void thermmon_fake_init(struct thermmon_fake *fake)
{
	memcpy(fake->scratchpad, thermmon_fake_data, sizeof(thermmon_fake_data));
	fake->scratchpad[THERMMON_SCRATCHPAD_SIZE - 1] =
		thermmon_crc8(fake->scratchpad, THERMMON_SCRATCHPAD_SIZE - 1);
	fake->stage = THERMMON_FAKE_ROM_CMD;
	fake->rx_byte = 0;
	fake->rx_bits = 0;
	fake->tx_bit = 0;
}

static int thermmon_gpio_reset(void *context)
{
	struct thermmon_gpio *gpio = context;
	int presence;

	gpiod_set_value(gpio->data, 0);
	udelay(THERMMON_T_H_US);
	gpiod_set_value(gpio->data, 1);
	udelay(THERMMON_T_I_US);
	presence = gpiod_get_value(gpio->data);
	udelay(THERMMON_T_J_US);
	if (presence < 0) {
		pr_err("gpiod_get_value failed: %d\n", presence);
		return presence;
	}
	if (presence)
		return -ENODEV;
	return 0;
}

static int thermmon_gpio_write_bit(void *context, int bit)
{
	struct thermmon_gpio *gpio = context;
	unsigned long flags;

	local_irq_save(flags);
	gpiod_set_value(gpio->data, 0);
	if (bit) {
		udelay(THERMMON_T_A_US);
		gpiod_set_value(gpio->data, 1);
		udelay(THERMMON_T_B_US);
	} else {
		udelay(THERMMON_T_C_US);
		gpiod_set_value(gpio->data, 1);
		udelay(THERMMON_T_D_US);
	}
	local_irq_restore(flags);
	return 0;
}

static int thermmon_gpio_read_bit(void *context)
{
	struct thermmon_gpio *gpio = context;
	unsigned long flags;
	int val;

	local_irq_save(flags);
	gpiod_set_value(gpio->data, 0);
	udelay(THERMMON_T_A_US);
	gpiod_set_value(gpio->data, 1);
	udelay(THERMMON_T_E_US);
	val = gpiod_get_value(gpio->data);
	udelay(THERMMON_T_F_US);
	local_irq_restore(flags);
	return val;
}

static const struct thermmon_comm_ops thermmon_gpio_ops = {
	.reset = thermmon_gpio_reset,
	.write_bit = thermmon_gpio_write_bit,
	.read_bit = thermmon_gpio_read_bit,
};

static int thermmon_fake_reset(void *context)
{
	struct thermmon_fake *fake = context;

	fake->stage = THERMMON_FAKE_ROM_CMD;
	fake->rx_byte = 0;
	fake->rx_bits = 0;
	fake->tx_bit = 0;
	return 0;
}

static int thermmon_fake_write_bit(void *context, int bit)
{
	struct thermmon_fake *fake = context;
	u8 cmd;

	fake->rx_byte |= (bit & 1) << fake->rx_bits;
	fake->rx_bits++;
	if (fake->rx_bits < BITS_PER_BYTE)
		return 0;

	cmd = fake->rx_byte;
	fake->rx_byte = 0;
	fake->rx_bits = 0;

	switch (fake->stage) {
	case THERMMON_FAKE_ROM_CMD:
		if (cmd != THERMMON_SKIP_ROM)
			return -EINVAL;
		fake->stage = THERMMON_FAKE_FUNC_CMD;
		return 0;
	case THERMMON_FAKE_FUNC_CMD:
		if (cmd == THERMMON_CONVERT_T)
			return 0;
		if (cmd != THERMMON_READ_SCRATCHPAD)
			return -EINVAL;
		fake->stage = THERMMON_FAKE_SENDING;
		fake->tx_bit = 0;
		return 0;
	case THERMMON_FAKE_SENDING:
		break;
	}
	return -EINVAL;
}

static int thermmon_fake_read_bit(void *context)
{
	struct thermmon_fake *fake = context;
	u8 byte;
	int bit;

	if (fake->stage != THERMMON_FAKE_SENDING)
		return -EIO;
	if (fake->tx_bit >= THERMMON_SCRATCHPAD_SIZE * BITS_PER_BYTE)
		return -EIO;

	byte = fake->scratchpad[fake->tx_bit / BITS_PER_BYTE];
	bit = (byte >> (fake->tx_bit % BITS_PER_BYTE)) & 1;
	fake->tx_bit++;
	return bit;
}

static const struct thermmon_comm_ops thermmon_fake_ops = {
	.reset = thermmon_fake_reset,
	.write_bit = thermmon_fake_write_bit,
	.read_bit = thermmon_fake_read_bit,
};

static int thermmon_read_temp_mc(const struct thermmon_comm_ops *ops,
				 void *context, int *meas)
{
	int ret_val, i;
	u8 scratchpad[THERMMON_SCRATCHPAD_SIZE];

	ret_val = ops->reset(context);
	if (ret_val != 0) {
		pr_err("reset failed:%d\n", ret_val);
		return ret_val;
	}
	ret_val = thermmon_write_byte(ops, context, THERMMON_SKIP_ROM);
	if (ret_val != 0) {
		pr_err("skip rom write failed:%d\n", ret_val);
		return ret_val;
	}
	ret_val = thermmon_write_byte(ops, context, THERMMON_CONVERT_T);
	if (ret_val != 0) {
		pr_err("convert t write failed:%d\n", ret_val);
		return ret_val;
	}
	msleep(THERMMON_CONVERT_MS);
	ret_val = ops->reset(context);
	if (ret_val != 0) {
		pr_err("reset before read failed:%d\n", ret_val);
		return ret_val;
	}
	ret_val = thermmon_write_byte(ops, context, THERMMON_SKIP_ROM);
	if (ret_val != 0) {
		pr_err("skip rom write before read failed:%d\n", ret_val);
		return ret_val;
	}
	ret_val = thermmon_write_byte(ops, context, THERMMON_READ_SCRATCHPAD);
	if (ret_val != 0) {
		pr_err("read scratchpad write failed:%d\n", ret_val);
		return ret_val;
	}

	for (i = 0; i < THERMMON_SCRATCHPAD_SIZE; i++) {
		ret_val = thermmon_read_byte(ops, context);
		if (ret_val < 0) {
			pr_err("thermmon_read_byte failed:%d\n", ret_val);
			return ret_val;
		}
		scratchpad[i] = ret_val;
	}
	if (thermmon_crc8(scratchpad, THERMMON_SCRATCHPAD_SIZE) != 0) {
		pr_err("scratchpad CRC mismatch\n");
		return -EIO;
	}
	*meas = thermmon_raw_to_mc(scratchpad[0], scratchpad[1]);
	return 0;
}

static ssize_t thermmon_read(struct file *f, char __user *buffer,
			     size_t buffer_size, loff_t *pos)
{
	int msg_len, temp_mc, ret_val;
	char buf[16];

	if (*pos > 0)
		return 0;
	if (!thermmon_ops)
		return -ENODEV;
	ret_val = mutex_lock_interruptible(&thermmon_lock);
	if (ret_val)
		return ret_val;
	ret_val = thermmon_read_temp_mc(thermmon_ops, thermmon_ctx, &temp_mc);
	mutex_unlock(&thermmon_lock);
	if (ret_val != 0) {
		pr_err("thermmon_read_temp_mc failed:%d\n", ret_val);
		return ret_val;
	}
	msg_len = scnprintf(buf, sizeof(buf), "%d\n", temp_mc);

	return simple_read_from_buffer(buffer, buffer_size, pos, buf, msg_len);
}

static const struct file_operations thermmon_fops = {
	.owner = THIS_MODULE,
	.read = thermmon_read,
};

static int thermmon_probe(struct platform_device *pdev)
{
	struct gpio_desc *data;
	int res;
	struct thermmon_gpio *gpio;
	struct device *dev;

	data = devm_gpiod_get(&pdev->dev, "data", GPIOD_OUT_HIGH_OPEN_DRAIN);
	if (IS_ERR(data)) {
		res = PTR_ERR(data);
		pr_err("devm_gpiod_get failed: %d\n", res);
		return res;
	}
	pr_info("pin received\n");
	gpio = devm_kzalloc(&pdev->dev, sizeof(*gpio), GFP_KERNEL);
	if (!gpio)
		return -ENOMEM;
	gpio->data = data;
	thermmon_ops = &thermmon_gpio_ops;
	thermmon_ctx = gpio;
	res = alloc_chrdev_region(&thermmon_dev, THERMMON_FIRST_MINOR,
				  THERMMON_DEV_COUNT, THERMMON_NAME);
	if (res < 0) {
		pr_err("alloc_chrdev_region failed: %d\n", res);
		return res;
	}

	cdev_init(&thermmon_cdev, &thermmon_fops);
	res = cdev_add(&thermmon_cdev, thermmon_dev, THERMMON_DEV_COUNT);
	if (res < 0) {
		pr_err("cdev_add failed: %d\n", res);
		goto err_unregister_region;
	}

	thermmon_class = class_create(THERMMON_NAME);
	if (IS_ERR(thermmon_class)) {
		res = PTR_ERR(thermmon_class);
		pr_err("class_create failed: %d\n", res);
		goto err_cdev_del;
	}

	dev = device_create(thermmon_class, NULL, thermmon_dev,
			    NULL, THERMMON_NAME);
	if (IS_ERR(dev)) {
		res = PTR_ERR(dev);
		pr_err("device_create failed: %d\n", res);
		goto err_class_destroy;
	}

	pr_info("loaded\n");
	return 0;

err_class_destroy:
	class_destroy(thermmon_class);
err_cdev_del:
	cdev_del(&thermmon_cdev);
err_unregister_region:
	unregister_chrdev_region(thermmon_dev, THERMMON_DEV_COUNT);
	return res;
}

static void thermmon_remove(struct platform_device *pdev)
{
	device_destroy(thermmon_class, thermmon_dev);
	class_destroy(thermmon_class);
	cdev_del(&thermmon_cdev);
	unregister_chrdev_region(thermmon_dev, THERMMON_DEV_COUNT);
	pr_info("unloaded\n");
}

static const struct of_device_id thermmon_of_match[] = {
	{ .compatible = "ofir,thermmon" },
	{ }
};
MODULE_DEVICE_TABLE(of, thermmon_of_match);

static struct platform_driver thermmon_driver = {
	.probe = thermmon_probe,
	.remove = thermmon_remove,
	.driver = {
		.name = THERMMON_NAME,
		.of_match_table = thermmon_of_match,
	},
};
module_platform_driver(thermmon_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ofir");
MODULE_DESCRIPTION("Cabinet temperature monitor (DS18B20 over 1-Wire)");
