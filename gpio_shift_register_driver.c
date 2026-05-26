#include <linux/module.h>
#include <linux/fs.h>
#include <linux/of.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/slab.h>

#define MAX_USER_INPUT 8

static dev_t dev_nr;
static struct cdev my_cdev;
static struct class *my_class = NULL;
static struct device *device_node;
static struct gpio_desc *MOSI, *SCK, *CS;

static DEFINE_MUTEX(state_mutex);

static int send_byte(u8 val)
{
    int i;
    gpiod_set_value(CS, 1);
    for (i = 7; i >= 0; i--) {
        int bit = (val >> i) & 1;

        if (bit == 1) {
            gpiod_set_value(MOSI, 1);
        } else {
            gpiod_set_value(MOSI, 0);
        }
        gpiod_set_value(SCK, 1);
        gpiod_set_value(SCK, 0);
    }
    gpiod_set_value(CS, 0);
    return 0;
}

static ssize_t write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    char *kbuf;
    u8 val;
    ssize_t retval = count;

    if (count == 0) return 0;
    if (count >= MAX_USER_INPUT) return -EINVAL;

    kbuf = memdup_user_nul(buf, count);
    if (IS_ERR(kbuf)) return PTR_ERR(kbuf);

    if (count > 0 && kbuf[count - 1] == '\n')
        kbuf[count - 1] = '\0';


    if (kstrtou8(kbuf, 0, &val) < 0) {
        pr_err("shift_register_driver: Invalid input. Send a number 0-255.\n");
        retval = -EINVAL;
        goto cleanup;
    }

    mutex_lock(&state_mutex);

    if (send_byte(val) < 0) {
    retval = -EIO;
    }

    mutex_unlock(&state_mutex);

cleanup:
    kfree(kbuf);
    return retval;
}

static const struct file_operations fops = {
    .owner = THIS_MODULE,
    .write = write
};

static int probe(struct platform_device *pdev)
{
    struct device *dev = &pdev->dev;
    int status = 0;

    MOSI = devm_gpiod_get(dev, "mosi", GPIOD_OUT_LOW);
    if (IS_ERR(MOSI)) {
		dev_err(dev, "err MOSI\n");
		return PTR_ERR(MOSI);
	}
    SCK = devm_gpiod_get(dev, "sck", GPIOD_OUT_LOW);
    if (IS_ERR(SCK)) {
		dev_err(dev, "err SCK\n");
		return PTR_ERR(SCK);
	}
    CS = devm_gpiod_get(dev, "cs", GPIOD_OUT_HIGH);
    if (IS_ERR(CS)) {
		dev_err(dev, "err CS\n");
		return PTR_ERR(CS);
	}

    status = alloc_chrdev_region(&dev_nr, 0, 1, "shift_register_driver");
    if (status) {
        pr_err("shift_register_driver - Error reserving device number\n");
        return status;
    }

    cdev_init(&my_cdev, &fops);
    my_cdev.owner = THIS_MODULE;

    status = cdev_add(&my_cdev, dev_nr, 1);
    if (status) goto free_devnr;

    my_class = class_create(THIS_MODULE, "shift_register_driver");
    if (IS_ERR(my_class)) {
        status = -ENOMEM;
        goto delete_cdev;
    }

    device_node = device_create(my_class, dev, dev_nr, NULL, "shift_register_driver");
    if (IS_ERR(device_node)) {
        status = PTR_ERR(device_node);
        goto delete_class;
    }

    dev_info(dev, "Driver loaded successfully (Major %d)\n", MAJOR(dev_nr));

    return 0;

delete_class:
    class_destroy(my_class);
delete_cdev:
    cdev_del(&my_cdev);
free_devnr:
    unregister_chrdev_region(dev_nr, 1);
    return status;
}

static int remove(struct platform_device *pdev)
{
    mutex_lock(&state_mutex);
    send_byte(0x00);
    mutex_unlock(&state_mutex);

    device_destroy(my_class, dev_nr);
    class_destroy(my_class);
    cdev_del(&my_cdev);
    unregister_chrdev_region(dev_nr, 1);
    
    return 0;
}

static const struct of_device_id shift_register_driver_matches[] = {
    { .compatible = "juliusINC,sn595_gpio_driver", },
    {},
};
MODULE_DEVICE_TABLE(of, shift_register_driver_matches);

static struct platform_driver shift_register_driver = {
    .driver = {
        .name = "shift_register_driver",
        .of_match_table = shift_register_driver_matches,
    },
    .probe = probe,
    .remove = remove,
};

module_platform_driver(shift_register_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Julius");
MODULE_DESCRIPTION("SPI driver for shift register");