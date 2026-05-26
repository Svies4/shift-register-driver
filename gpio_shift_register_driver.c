#include <linux/module.h>
#include <linux/spi/spi.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#define MAX_USER_INPUT 8

static dev_t dev_nr;
static struct cdev my_cdev;
static struct class *my_class = NULL;
static struct device *device_node;
static struct spi_device *spi_client;

static DEFINE_MUTEX(state_mutex);
static u8 current_state = 0x00;

static int send_byte(u8 val)
{
    int ret;
    
    if (!spi_client) return -ENODEV;

    ret = spi_write(spi_client, &val, 1);
    if (ret < 0) {
        pr_err("shift_register_driver: Failed to send SPI data (err: %d)\n", ret);
        return ret;
    }
    
    current_state = val;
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

static int probe(struct spi_device *spi)
{
    struct device *dev = &spi->dev;
    int status = 0;

    spi->bits_per_word = 8;
    status = spi_setup(spi);

    if (status) {
        pr_err("shift_register_driver - Failed to setup SPI\n");
        return status;
    }

    spi_client = spi;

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
    spi_client = NULL;
    unregister_chrdev_region(dev_nr, 1);
    return status;
}

static int remove(struct spi_device *spi)
{
    mutex_lock(&state_mutex);
    send_byte(0x00);
    spi_client = NULL;
    mutex_unlock(&state_mutex);

    device_destroy(my_class, dev_nr);
    class_destroy(my_class);
    cdev_del(&my_cdev);
    unregister_chrdev_region(dev_nr, 1);
    
    return 0;
}

static const struct of_device_id shift_register_driver_matches[] = {
    { .compatible = "juliusINC,shift_register_driver", },
    {},
};
MODULE_DEVICE_TABLE(of, shift_register_driver_matches);

static const struct spi_device_id shift_register_driver_id[] = {
    { "shift_register_driver", 0 },
    {}
};
MODULE_DEVICE_TABLE(spi, shift_register_driver_id);

static struct spi_driver shift_register_driver = {
    .driver = {
        .name = "shift_register_driver",
        .of_match_table = shift_register_driver_matches,
    },
    .probe = probe,
    .remove = remove,
    .id_table = shift_register_driver_id,
};

module_spi_driver(shift_register_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Julius");
MODULE_DESCRIPTION("SPI driver for shift register");