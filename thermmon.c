#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>

static dev_t dev_id;
static struct cdev my_cdev;
static struct class *dev_class;

static int __init thermmon_init(void) 
{
    int alloc_res = alloc_chrdev_region(&dev_id, 0, 1, "thermmon");
    if (alloc_res < 0) {
        // error, kernel failed to asign device id
        pr_err("thermmon:Kernel allocation failed: %d\n", alloc_res);
        return alloc_res;
    }
    pr_info("thermmon:loaded\n");
    return 0;
}


static void __exit thermmon_exit(void) 
{
    unregister_chrdev_region(dev_id, 1);
    pr_info("thermmon:unloaded\n");
}

module_init(thermmon_init);
module_exit(thermmon_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ofir");
MODULE_DESCRIPTION("Cabinet temperature monitor (DS18B20 over 1-Wire)");