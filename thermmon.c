// SPDX-License-Identifier: GPL-2.0

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>

#define THERMMON_DEV_COUNT 1
#define THERMMON_FIRST_MINOR 0
#define THERMMON_NAME "thermmon"

static dev_t thermmon_dev;
static struct cdev thermmon_cdev;
static struct class *thermmon_class;

static ssize_t thermmon_read(struct file *f, char __user *buffer,
			     size_t buffer_size, loff_t *pos)
{
	return 0;
}

static const struct file_operations thermmon_fops = {
	.owner = THIS_MODULE,
	.read = thermmon_read,
};

static int __init thermmon_init(void)
{
	int alloc_res, add_res;

	alloc_res = alloc_chrdev_region(&thermmon_dev, THERMMON_FIRST_MINOR,
					THERMMON_DEV_COUNT, THERMMON_NAME);
	if (alloc_res < 0) {
		pr_err("alloc_chrdev_region failed: %d\n", alloc_res);
		return alloc_res;
	}

	cdev_init(&thermmon_cdev, &thermmon_fops);
	add_res = cdev_add(&thermmon_cdev, thermmon_dev, THERMMON_DEV_COUNT);
	if (add_res < 0) {
		pr_err("cdev_add failed: %d\n", add_res);
		unregister_chrdev_region(thermmon_dev, THERMMON_DEV_COUNT);
		return add_res;
	}

	pr_info("loaded\n");
	return 0;
}

static void __exit thermmon_exit(void)
{
	cdev_del(&thermmon_cdev);
	unregister_chrdev_region(thermmon_dev, THERMMON_DEV_COUNT);
	pr_info("unloaded\n");
}

module_init(thermmon_init);
module_exit(thermmon_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ofir");
MODULE_DESCRIPTION("Cabinet temperature monitor (DS18B20 over 1-Wire)");
