// SPDX-License-Identifier: GPL-2.0

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>

static dev_t thermmon_dev;
static struct cdev thermmon_cdev;
static struct class *thermmon_class;

static int __init thermmon_init(void)
{
	int alloc_res = alloc_chrdev_region(&thermmon_dev, 0, 1, "thermmon");

	if (alloc_res < 0) {
		/* error, kernel failed to assign device id */
		pr_err("Kernel allocation failed: %d\n", alloc_res);
		return alloc_res;
	}
	pr_info("loaded\n");
	return 0;
}


static void __exit thermmon_exit(void)
{
	unregister_chrdev_region(thermmon_dev, 1);
	pr_info("unloaded\n");
}

static ssize_t thermmon_read(struct file *f, char __user *buffer, size_t buffer_size, loff_t *pos)
{
	return 0;
}

static const struct file_operations thermmon_fops = {
	.owner = THIS_MODULE,
	.read = thermmon_read,
};


module_init(thermmon_init);
module_exit(thermmon_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ofir");
MODULE_DESCRIPTION("Cabinet temperature monitor (DS18B20 over 1-Wire)");
