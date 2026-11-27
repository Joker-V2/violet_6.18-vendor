/* SPDX-License-Identifier: GPL-2.0-only */
/* violet has no FSA4480 USB-C audio switch */
#ifndef __COMPAT_FSA4480_I2C_H
#define __COMPAT_FSA4480_I2C_H
#include <linux/errno.h>
#include <linux/notifier.h>
#include <linux/of.h>

enum fsa_function {
	FSA_MIC_GND_SWAP,
	FSA_USBC_ORIENTATION_CC1,
	FSA_USBC_ORIENTATION_CC2,
	FSA_USBC_DISPLAYPORT_DISCONNECTED,
	FSA_EVENT_MAX,
};

static inline int fsa4480_switch_event(struct device_node *node,
				       enum fsa_function event)
{
	return -EINVAL;
}

static inline int fsa4480_reg_notifier(struct notifier_block *nb,
				       struct device_node *node)
{
	return -EINVAL;
}

static inline int fsa4480_unreg_notifier(struct notifier_block *nb,
					 struct device_node *node)
{
	return -EINVAL;
}
#endif
