/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _CAM_GPIO_H_
#define _CAM_GPIO_H_

/* struct gpio of the legacy GPIO API, which 6.x dropped */
struct cam_gpio {
	unsigned int gpio;
	unsigned long flags;
	const char *label;
};

#endif /* _CAM_GPIO_H_ */
