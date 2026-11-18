// SPDX-License-Identifier: GPL-2.0-only
/*
 * /dev/wlan for Android Wi-Fi HALs built for the qcacld driver.
 *
 * Those HALs write "ON" to /dev/wlan before using the Wi-Fi interface and
 * "OFF" after.  With ath10k the interface is registered as soon as the
 * firmware is up, so there is nothing to switch: accept the writes and
 * report the last state back.
 */

#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/uaccess.h>

static bool wlan_on;

static ssize_t wlan_state_read(struct file *file, char __user *buf,
			       size_t count, loff_t *ppos)
{
	const char *state = wlan_on ? "ON\n" : "OFF\n";

	return simple_read_from_buffer(buf, count, ppos, state, strlen(state));
}

static ssize_t wlan_state_write(struct file *file, const char __user *buf,
				size_t count, loff_t *ppos)
{
	char cmd[8] = {};

	if (copy_from_user(cmd, buf, min(count, sizeof(cmd) - 1)))
		return -EFAULT;

	if (!strncmp(cmd, "ON", 2))
		wlan_on = true;
	else if (!strncmp(cmd, "OFF", 3))
		wlan_on = false;
	else
		return -EINVAL;

	return count;
}

static const struct file_operations wlan_state_fops = {
	.owner = THIS_MODULE,
	.read = wlan_state_read,
	.write = wlan_state_write,
	.llseek = noop_llseek,
};

static struct miscdevice wlan_state_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "wlan",
	.fops = &wlan_state_fops,
};
module_misc_device(wlan_state_misc);

MODULE_DESCRIPTION("qcacld-style /dev/wlan switch for ath10k");
MODULE_LICENSE("GPL");
