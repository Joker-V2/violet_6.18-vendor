/* SPDX-License-Identifier: GPL-2.0-only */
/* Message packet of the downstream AOSS QMP mailbox */
#ifndef __COMPAT_MAILBOX_QMP_H
#define __COMPAT_MAILBOX_QMP_H

#include <linux/mailbox_client.h>
#include <linux/types.h>

struct qmp_pkt {
	u32 size;
	void *data;
};

#endif
