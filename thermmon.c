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

    pr_info("thermmon:loaded\n");
    return 0;
}


static void __exit thermmon_exit(void) 
{
    pr_info("thermmon:unloaded\n");
}

module_init(thermmon_init);
module_exit(thermmon_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ofir");
MODULE_DESCRIPTION("Cabinet temperature monitor (DS18B20 over 1-Wire)");