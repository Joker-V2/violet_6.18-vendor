/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Downstream subsystem notifications, on top of the remoteproc SSR
 * notifier. Upstream only sends the four power events.
 */
#ifndef __COMPAT_SUBSYSTEM_NOTIF_H
#define __COMPAT_SUBSYSTEM_NOTIF_H

#include <linux/notifier.h>
#include <linux/platform_device.h>
#include <linux/remoteproc/qcom_rproc.h>

enum subsys_notif_type {
	SUBSYS_BEFORE_SHUTDOWN = QCOM_SSR_BEFORE_SHUTDOWN,
	SUBSYS_AFTER_SHUTDOWN = QCOM_SSR_AFTER_SHUTDOWN,
	SUBSYS_BEFORE_POWERUP = QCOM_SSR_BEFORE_POWERUP,
	SUBSYS_AFTER_POWERUP = QCOM_SSR_AFTER_POWERUP,
	SUBSYS_RAMDUMP_NOTIFICATION = 0x100,
	SUBSYS_POWERUP_FAILURE,
	SUBSYS_PROXY_VOTE,
	SUBSYS_PROXY_UNVOTE,
	SUBSYS_SOC_RESET,
	SUBSYS_PREPARE_FOR_FATAL_SHUTDOWN,
	SUBSYS_BEFORE_DS_ENTRY,
	SUBSYS_AFTER_DS_ENTRY,
	SUBSYS_BEFORE_DS_EXIT,
	SUBSYS_AFTER_DS_EXIT,
	SUBSYS_NOTIF_TYPE_COUNT
};

/* What notifier callbacks get as data */
struct notif_data {
	bool crashed;
	int enable_ramdump;
	int enable_mini_ramdumps;
	bool no_auth;
	struct platform_device *pdev;
};

void *subsys_notif_register_notifier(const char *subsys_name,
				     struct notifier_block *nb);
int subsys_notif_unregister_notifier(void *subsys_handle,
				     struct notifier_block *nb);

#endif
