// SPDX-License-Identifier: GPL-2.0
/*
 * TEE driver for goodix fingerprint sensor
 *
 * The sensor's SPI bus belongs to the TEE: this driver only powers the
 * sensor, resets it, and forwards its interrupt to the HAL over netlink.
 *
 * Copyright (C) 2016 Goodix
 * Copyright (C) 2021 XiaoMi, Inc.
 */

#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/regulator/consumer.h>
#include <linux/uaccess.h>
#include <net/netlink.h>
#include <net/sock.h>

#define WAKELOCK_HOLD_TIME	2000 /* in ms */
#define GF_DEV_NAME		"goodix_fp"
#define GF_INPUT_NAME		"uinput-goodix"
#define CHRD_DRIVER_NAME	"goodix_fp_spi"
#define CLASS_NAME		"goodix_fp"

#define NETLINK_TEST		25
#define MAX_MSGSIZE		32

#define GF_NET_EVENT_IRQ	1

enum gf_nav_event {
	GF_NAV_NONE = 0,
	GF_NAV_FINGER_UP,
	GF_NAV_FINGER_DOWN,
	GF_NAV_UP,
	GF_NAV_DOWN,
	GF_NAV_LEFT,
	GF_NAV_RIGHT,
	GF_NAV_CLICK,
	GF_NAV_HEAVY,
	GF_NAV_LONG_PRESS,
	GF_NAV_DOUBLE_CLICK,
};

enum gf_key_event {
	GF_KEY_NONE = 0,
	GF_KEY_HOME,
	GF_KEY_POWER,
	GF_KEY_MENU,
	GF_KEY_BACK,
	GF_KEY_CAMERA,
};

struct gf_key {
	enum gf_key_event key;
	uint32_t value;   /* key down = 1, key up = 0 */
};

struct gf_ioc_chip_info {
	unsigned char vendor_id;
	unsigned char mode;
	unsigned char operation;
	unsigned char reserved[5];
};

#define GF_IOC_MAGIC		'g'
#define GF_IOC_INIT		_IOR(GF_IOC_MAGIC, 0, uint8_t)
#define GF_IOC_EXIT		_IO(GF_IOC_MAGIC, 1)
#define GF_IOC_RESET		_IO(GF_IOC_MAGIC, 2)
#define GF_IOC_ENABLE_IRQ	_IO(GF_IOC_MAGIC, 3)
#define GF_IOC_DISABLE_IRQ	_IO(GF_IOC_MAGIC, 4)
#define GF_IOC_ENABLE_SPI_CLK	_IOW(GF_IOC_MAGIC, 5, uint32_t)
#define GF_IOC_DISABLE_SPI_CLK	_IO(GF_IOC_MAGIC, 6)
#define GF_IOC_ENABLE_POWER	_IO(GF_IOC_MAGIC, 7)
#define GF_IOC_DISABLE_POWER	_IO(GF_IOC_MAGIC, 8)
#define GF_IOC_INPUT_KEY_EVENT	_IOW(GF_IOC_MAGIC, 9, struct gf_key)
#define GF_IOC_ENTER_SLEEP_MODE	_IO(GF_IOC_MAGIC, 10)
#define GF_IOC_GET_FW_INFO	_IOR(GF_IOC_MAGIC, 11, uint8_t)
#define GF_IOC_REMOVE		_IO(GF_IOC_MAGIC, 12)
#define GF_IOC_CHIP_INFO	_IOW(GF_IOC_MAGIC, 13, struct gf_ioc_chip_info)
#define GF_IOC_NAV_EVENT	_IOW(GF_IOC_MAGIC, 14, enum gf_nav_event)

struct gf_dev {
	struct device *dev;
	struct cdev cdev;
	dev_t devt;
	struct class *class;
	struct input_dev *input;
	struct wakeup_source *ws;
	struct regulator *vdd;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *irq_gpio;
	struct mutex lock;
	unsigned int users;
	int irq;
	bool irq_enabled;
};

static const unsigned int gf_keys[] = {
	KEY_HOME, KEY_MENU, KEY_BACK, KEY_POWER, KEY_UP, KEY_DOWN, KEY_RIGHT,
	KEY_LEFT, KEY_CAMERA, KEY_F9, KEY_F19, KEY_ENTER, KEY_KPENTER,
	KEY_VOLUMEDOWN, KEY_VOLUMEUP, KEY_SEARCH, KEY_CHAT,
};

static struct sock *nl_sk;
static u32 nl_portid;

static void sendnlmsg(char message)
{
	struct sk_buff *skb;
	struct nlmsghdr *nlh;
	u32 portid = READ_ONCE(nl_portid);

	if (!nl_sk || !portid)
		return;

	skb = nlmsg_new(MAX_MSGSIZE, GFP_KERNEL);
	if (!skb)
		return;

	nlh = nlmsg_put(skb, 0, 0, 0, MAX_MSGSIZE, 0);
	if (!nlh) {
		kfree_skb(skb);
		return;
	}

	memset(nlmsg_data(nlh), 0, MAX_MSGSIZE);
	*(char *)nlmsg_data(nlh) = message;
	netlink_unicast(nl_sk, skb, portid, MSG_DONTWAIT);
}

static void nl_data_ready(struct sk_buff *skb)
{
	struct nlmsghdr *nlh;

	if (skb->len < NLMSG_HDRLEN)
		return;

	nlh = nlmsg_hdr(skb);
	WRITE_ONCE(nl_portid, nlh->nlmsg_pid);
}

static void gf_enable_irq(struct gf_dev *gf_dev)
{
	if (!gf_dev->irq_enabled) {
		enable_irq(gf_dev->irq);
		gf_dev->irq_enabled = true;
	}
}

static void gf_disable_irq(struct gf_dev *gf_dev)
{
	if (gf_dev->irq_enabled) {
		gf_dev->irq_enabled = false;
		disable_irq(gf_dev->irq);
	}
}

static void gf_hw_reset(struct gf_dev *gf_dev, unsigned int delay_ms)
{
	gpiod_set_value_cansleep(gf_dev->reset_gpio, 0);
	mdelay(3);
	gpiod_set_value_cansleep(gf_dev->reset_gpio, 1);
	mdelay(delay_ms);
}

static void gf_report_key(struct gf_dev *gf_dev, unsigned int code)
{
	input_report_key(gf_dev->input, code, 1);
	input_sync(gf_dev->input);
	input_report_key(gf_dev->input, code, 0);
	input_sync(gf_dev->input);
}

static void nav_event_input(struct gf_dev *gf_dev, enum gf_nav_event nav_event)
{
	static const unsigned int nav_keys[] = {
		[GF_NAV_UP] = KEY_UP,
		[GF_NAV_DOWN] = KEY_DOWN,
		[GF_NAV_LEFT] = KEY_LEFT,
		[GF_NAV_RIGHT] = KEY_RIGHT,
		[GF_NAV_CLICK] = KEY_VOLUMEDOWN,
		[GF_NAV_HEAVY] = KEY_CHAT,
		[GF_NAV_LONG_PRESS] = KEY_SEARCH,
		[GF_NAV_DOUBLE_CLICK] = KEY_VOLUMEUP,
	};

	if (nav_event < ARRAY_SIZE(nav_keys) && nav_keys[nav_event])
		gf_report_key(gf_dev, nav_keys[nav_event]);
}

static void gf_kernel_key_input(struct gf_dev *gf_dev, struct gf_key *gf_key)
{
	unsigned int key_input;

	if (gf_key->key == GF_KEY_HOME || gf_key->key == GF_KEY_POWER)
		key_input = KEY_KPENTER;
	else if (gf_key->key == GF_KEY_CAMERA)
		key_input = KEY_CAMERA;
	else
		key_input = gf_key->key;

	if ((gf_key->key == GF_KEY_POWER || gf_key->key == GF_KEY_CAMERA) &&
	    gf_key->value == 1)
		gf_report_key(gf_dev, key_input);

	if (gf_key->key == GF_KEY_HOME) {
		input_report_key(gf_dev->input, key_input, gf_key->value);
		input_sync(gf_dev->input);
	}
}

static irqreturn_t gf_irq(int irq, void *handle)
{
	struct gf_dev *gf_dev = handle;

	__pm_wakeup_event(gf_dev->ws, WAKELOCK_HOLD_TIME);
	sendnlmsg(GF_NET_EVENT_IRQ);

	return IRQ_HANDLED;
}

static long gf_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	struct gf_dev *gf_dev = filp->private_data;
	void __user *uarg = (void __user *)arg;
	u8 netlink_route = NETLINK_TEST;
	enum gf_nav_event nav_event;
	struct gf_ioc_chip_info info;
	struct gf_key gf_key;
	int ret = 0;

	if (_IOC_TYPE(cmd) != GF_IOC_MAGIC)
		return -ENODEV;

	mutex_lock(&gf_dev->lock);
	switch (cmd) {
	case GF_IOC_INIT:
		if (copy_to_user(uarg, &netlink_route, sizeof(netlink_route)))
			ret = -EFAULT;
		break;
	case GF_IOC_DISABLE_IRQ:
		gf_disable_irq(gf_dev);
		break;
	case GF_IOC_ENABLE_IRQ:
		gf_enable_irq(gf_dev);
		break;
	case GF_IOC_RESET:
		gf_hw_reset(gf_dev, 3);
		break;
	case GF_IOC_INPUT_KEY_EVENT:
		if (copy_from_user(&gf_key, uarg, sizeof(gf_key)))
			ret = -EFAULT;
		else
			gf_kernel_key_input(gf_dev, &gf_key);
		break;
	case GF_IOC_NAV_EVENT:
		if (copy_from_user(&nav_event, uarg, sizeof(nav_event)))
			ret = -EFAULT;
		else
			nav_event_input(gf_dev, nav_event);
		break;
	case GF_IOC_CHIP_INFO:
		if (copy_from_user(&info, uarg, sizeof(info)))
			ret = -EFAULT;
		break;
	case GF_IOC_EXIT:
	case GF_IOC_ENABLE_SPI_CLK:
	case GF_IOC_DISABLE_SPI_CLK:
	case GF_IOC_ENABLE_POWER:
	case GF_IOC_DISABLE_POWER:
	case GF_IOC_ENTER_SLEEP_MODE:
	case GF_IOC_GET_FW_INFO:
	case GF_IOC_REMOVE:
		break;
	default:
		dev_warn(gf_dev->dev, "unsupported cmd 0x%x\n", cmd);
		break;
	}
	mutex_unlock(&gf_dev->lock);

	return ret;
}

#ifdef CONFIG_COMPAT
static long gf_compat_ioctl(struct file *filp, unsigned int cmd,
			    unsigned long arg)
{
	return gf_ioctl(filp, cmd, (unsigned long)compat_ptr(arg));
}
#endif

static int gf_open(struct inode *inode, struct file *filp)
{
	struct gf_dev *gf_dev = container_of(inode->i_cdev, struct gf_dev, cdev);
	int ret = 0;

	mutex_lock(&gf_dev->lock);
	if (!gf_dev->users) {
		ret = request_threaded_irq(gf_dev->irq, NULL, gf_irq,
					   IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					   "gf", gf_dev);
		if (ret) {
			dev_err(gf_dev->dev, "failed to request IRQ %d\n",
				gf_dev->irq);
			goto out;
		}
		enable_irq_wake(gf_dev->irq);
		gf_dev->irq_enabled = true;
	}
	gf_dev->users++;
	filp->private_data = gf_dev;
	stream_open(inode, filp);
out:
	mutex_unlock(&gf_dev->lock);
	return ret;
}

static int gf_release(struct inode *inode, struct file *filp)
{
	struct gf_dev *gf_dev = filp->private_data;

	mutex_lock(&gf_dev->lock);
	if (!--gf_dev->users) {
		gf_disable_irq(gf_dev);
		disable_irq_wake(gf_dev->irq);
		free_irq(gf_dev->irq, gf_dev);
	}
	mutex_unlock(&gf_dev->lock);

	return 0;
}

static const struct file_operations gf_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = gf_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = gf_compat_ioctl,
#endif
	.open = gf_open,
	.release = gf_release,
};

/* Violet ships with either sensor; the bootloader says which. */
static bool fpsensor_is_fpc(void)
{
	const char *bootargs;

	return !of_property_read_string(of_chosen, "bootargs", &bootargs) &&
	       strstr(bootargs, "androidboot.fpsensor=fpc");
}

static int gf_probe(struct platform_device *pdev)
{
	struct netlink_kernel_cfg netlink_cfg = {
		.input = nl_data_ready,
	};
	struct device *dev = &pdev->dev;
	struct gf_dev *gf_dev;
	struct device *cdev;
	int i, ret;

	if (fpsensor_is_fpc())
		return -ENODEV;

	gf_dev = devm_kzalloc(dev, sizeof(*gf_dev), GFP_KERNEL);
	if (!gf_dev)
		return -ENOMEM;

	gf_dev->dev = dev;
	mutex_init(&gf_dev->lock);
	platform_set_drvdata(pdev, gf_dev);

	gf_dev->vdd = devm_regulator_get(dev, "vdd");
	if (IS_ERR(gf_dev->vdd))
		return dev_err_probe(dev, PTR_ERR(gf_dev->vdd),
				     "failed to get vdd\n");

	gf_dev->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(gf_dev->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(gf_dev->reset_gpio),
				     "failed to get reset gpio\n");

	gf_dev->irq_gpio = devm_gpiod_get(dev, "irq", GPIOD_IN);
	if (IS_ERR(gf_dev->irq_gpio))
		return dev_err_probe(dev, PTR_ERR(gf_dev->irq_gpio),
				     "failed to get irq gpio\n");

	gf_dev->irq = gpiod_to_irq(gf_dev->irq_gpio);
	if (gf_dev->irq < 0)
		return gf_dev->irq;

	ret = regulator_enable(gf_dev->vdd);
	if (ret)
		return dev_err_probe(dev, ret, "failed to enable vdd\n");

	gf_dev->input = devm_input_allocate_device(dev);
	if (!gf_dev->input) {
		ret = -ENOMEM;
		goto err_vdd;
	}

	gf_dev->input->name = GF_INPUT_NAME;
	for (i = 0; i < ARRAY_SIZE(gf_keys); i++)
		input_set_capability(gf_dev->input, EV_KEY, gf_keys[i]);

	ret = input_register_device(gf_dev->input);
	if (ret)
		goto err_vdd;

	gf_dev->ws = wakeup_source_register(dev, "fp_ws");
	if (!gf_dev->ws) {
		ret = -ENOMEM;
		goto err_vdd;
	}

	nl_sk = netlink_kernel_create(&init_net, NETLINK_TEST, &netlink_cfg);
	if (!nl_sk) {
		ret = -ENOMEM;
		goto err_ws;
	}

	ret = alloc_chrdev_region(&gf_dev->devt, 0, 1, CHRD_DRIVER_NAME);
	if (ret)
		goto err_nl;

	cdev_init(&gf_dev->cdev, &gf_fops);
	ret = cdev_add(&gf_dev->cdev, gf_dev->devt, 1);
	if (ret)
		goto err_region;

	gf_dev->class = class_create(CLASS_NAME);
	if (IS_ERR(gf_dev->class)) {
		ret = PTR_ERR(gf_dev->class);
		goto err_cdev;
	}

	cdev = device_create(gf_dev->class, dev, gf_dev->devt, gf_dev,
			     GF_DEV_NAME);
	if (IS_ERR(cdev)) {
		ret = PTR_ERR(cdev);
		goto err_class;
	}

	dev_info(dev, "goodix fingerprint sensor ready\n");
	return 0;

err_class:
	class_destroy(gf_dev->class);
err_cdev:
	cdev_del(&gf_dev->cdev);
err_region:
	unregister_chrdev_region(gf_dev->devt, 1);
err_nl:
	netlink_kernel_release(nl_sk);
	nl_sk = NULL;
err_ws:
	wakeup_source_unregister(gf_dev->ws);
err_vdd:
	regulator_disable(gf_dev->vdd);
	return ret;
}

static void gf_remove(struct platform_device *pdev)
{
	struct gf_dev *gf_dev = platform_get_drvdata(pdev);

	device_destroy(gf_dev->class, gf_dev->devt);
	class_destroy(gf_dev->class);
	cdev_del(&gf_dev->cdev);
	unregister_chrdev_region(gf_dev->devt, 1);
	netlink_kernel_release(nl_sk);
	nl_sk = NULL;
	wakeup_source_unregister(gf_dev->ws);
	regulator_disable(gf_dev->vdd);
}

static const struct of_device_id gx_match_table[] = {
	{ .compatible = "goodix,fingerprint" },
	{},
};
MODULE_DEVICE_TABLE(of, gx_match_table);

static struct platform_driver gf_driver = {
	.driver = {
		.name = GF_DEV_NAME,
		.of_match_table = gx_match_table,
	},
	.probe = gf_probe,
	.remove = gf_remove,
};
module_platform_driver(gf_driver);

MODULE_AUTHOR("Jiangtao Yi, <yijiangtao@goodix.com>");
MODULE_AUTHOR("Jandy Gou, <gouqingsong@goodix.com>");
MODULE_DESCRIPTION("goodix fingerprint sensor device driver");
MODULE_LICENSE("GPL");
