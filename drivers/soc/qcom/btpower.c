// SPDX-License-Identifier: GPL-2.0-only
/*
 * WCN3990 Bluetooth power switch for the Qualcomm vendor Bluetooth HAL.
 *
 * The HAL drives the Bluetooth core over a plain UART and only needs the
 * chip rails switched: it does that through BT_CMD_PWR_CTRL on /dev/btpower
 * and looks for a bluetooth rfkill switch before it starts.
 */

#include <linux/clk.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/rfkill.h>

#define BT_CMD_SLIM_TEST	0xbfac
#define BT_CMD_PWR_CTRL		0xbfad
#define BT_CMD_CHIPSET_VERS	0xbfae

static const char * const btpower_supplies[] = {
	"vdd-0.8-cx-mx",
	"vdd-1.8-xo",
	"vdd-1.3-rfa",
	"vdd-3.3-ch0",
};

struct btpower {
	struct device *dev;
	struct regulator_bulk_data supplies[ARRAY_SIZE(btpower_supplies)];
	struct clk *clk;
	struct rfkill *rfkill;
	struct miscdevice misc;
	struct mutex lock;
	bool on;
};

static void btpower_rails_off(struct btpower *bt, int count)
{
	while (count--)
		regulator_disable(bt->supplies[count].consumer);
}

static int btpower_set(struct btpower *bt, bool on)
{
	int i, ret = 0;

	mutex_lock(&bt->lock);

	if (bt->on == on)
		goto out;

	if (!on) {
		clk_disable_unprepare(bt->clk);
		btpower_rails_off(bt, ARRAY_SIZE(bt->supplies));
		goto done;
	}

	for (i = 0; i < ARRAY_SIZE(bt->supplies); i++) {
		ret = regulator_enable(bt->supplies[i].consumer);
		if (ret) {
			dev_err(bt->dev, "failed to enable %s: %d\n",
				bt->supplies[i].supply, ret);
			btpower_rails_off(bt, i);
			goto out;
		}
	}

	ret = clk_prepare_enable(bt->clk);
	if (ret) {
		btpower_rails_off(bt, ARRAY_SIZE(bt->supplies));
		goto out;
	}

done:
	bt->on = on;
	dev_info(bt->dev, "power %s\n", on ? "on" : "off");
out:
	mutex_unlock(&bt->lock);
	return ret;
}

static int btpower_rfkill_set_block(void *data, bool blocked)
{
	return btpower_set(data, !blocked);
}

static const struct rfkill_ops btpower_rfkill_ops = {
	.set_block = btpower_rfkill_set_block,
};

static long btpower_ioctl(struct file *file, unsigned int cmd,
			  unsigned long arg)
{
	struct btpower *bt = container_of(file->private_data,
					  struct btpower, misc);

	switch (cmd) {
	case BT_CMD_PWR_CTRL:
		if (arg > 1)
			return -EINVAL;
		return btpower_set(bt, arg);
	case BT_CMD_CHIPSET_VERS:
		dev_info(bt->dev, "chipset version 0x%lx\n", arg);
		return 0;
	case BT_CMD_SLIM_TEST:
		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_operations btpower_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = btpower_ioctl,
	.compat_ioctl = btpower_ioctl,
};

static int btpower_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct btpower *bt;
	int i, ret;

	bt = devm_kzalloc(dev, sizeof(*bt), GFP_KERNEL);
	if (!bt)
		return -ENOMEM;

	bt->dev = dev;
	mutex_init(&bt->lock);

	for (i = 0; i < ARRAY_SIZE(btpower_supplies); i++)
		bt->supplies[i].supply = btpower_supplies[i];

	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(bt->supplies),
				      bt->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get supplies\n");

	bt->clk = devm_clk_get_optional(dev, NULL);
	if (IS_ERR(bt->clk))
		return dev_err_probe(dev, PTR_ERR(bt->clk),
				     "failed to get clock\n");

	bt->rfkill = rfkill_alloc("bt_power", dev, RFKILL_TYPE_BLUETOOTH,
				  &btpower_rfkill_ops, bt);
	if (!bt->rfkill)
		return -ENOMEM;

	rfkill_init_sw_state(bt->rfkill, true);
	ret = rfkill_register(bt->rfkill);
	if (ret)
		goto err_rfkill;

	bt->misc.minor = MISC_DYNAMIC_MINOR;
	bt->misc.name = "btpower";
	bt->misc.fops = &btpower_fops;
	ret = misc_register(&bt->misc);
	if (ret)
		goto err_unregister;

	platform_set_drvdata(pdev, bt);
	return 0;

err_unregister:
	rfkill_unregister(bt->rfkill);
err_rfkill:
	rfkill_destroy(bt->rfkill);
	return ret;
}

static void btpower_remove(struct platform_device *pdev)
{
	struct btpower *bt = platform_get_drvdata(pdev);

	misc_deregister(&bt->misc);
	rfkill_unregister(bt->rfkill);
	rfkill_destroy(bt->rfkill);
	btpower_set(bt, false);
}

static const struct of_device_id btpower_of_match[] = {
	{ .compatible = "qcom,wcn3990-bt-power" },
	{ }
};
MODULE_DEVICE_TABLE(of, btpower_of_match);

static struct platform_driver btpower_driver = {
	.probe = btpower_probe,
	.remove = btpower_remove,
	.driver = {
		.name = "btpower",
		.of_match_table = btpower_of_match,
	},
};
module_platform_driver(btpower_driver);

MODULE_DESCRIPTION("WCN3990 Bluetooth power switch");
MODULE_LICENSE("GPL");
