/* SPDX-License-Identifier: GPL-2.0-only */
/* No MPM wakeup control in the upstream TLMM driver */
#ifndef __COMPAT_QCOM_PINCTRL_H
#define __COMPAT_QCOM_PINCTRL_H
#include <linux/types.h>

static inline int msm_gpio_mpm_wake_set(uint32_t gpio, bool enable)
{
	return 0;
}
#endif
