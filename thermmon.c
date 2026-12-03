// SPDX-License-Identifier: GPL-2.0

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/string.h>

#define THERMMON_DEV_COUNT 1
#define THERMMON_FIRST_MINOR 0
#define THERMMON_NAME "thermmon"

static dev_t thermmon_dev;
static struct cdev thermmon_cdev;
static struct class *thermmon_class;

static ssize_t thermmon_read(struct file *f, char __user *buffer,
			     size_t buffer_size, loff_t *pos)
{
	const char *meas;
	size_t msg_len;

	meas = "25000\n";
	msg_len = strlen(meas);

	return simple_read_from_buffer(buffer, buffer_size, pos, meas, msg_len);
}

static const struct file_operations thermmon_fops = {
	.owner = THIS_MODULE,
	.read = thermmon_read,
};

static int __init thermmon_init(void)
{
	int res;
	struct device *dev;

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

static void __exit thermmon_exit(void)
{
	device_destroy(thermmon_class, thermmon_dev);
	class_destroy(thermmon_class);
	cdev_del(&thermmon_cdev);
	unregister_chrdev_region(thermmon_dev, THERMMON_DEV_COUNT);
	pr_info("unloaded\n");
}

module_init(thermmon_init);
module_exit(thermmon_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ofir");
MODULE_DESCRIPTION("Cabinet temperature monitor (DS18B20 over 1-Wire)");
