/* SPDX-License-Identifier: GPL-2.0-only */
/* No IPC logging buffers: IPA and GSI log to the kernel log only */
#ifndef __COMPAT_IPC_LOGGING_H
#define __COMPAT_IPC_LOGGING_H
static inline void *ipc_log_context_create(int max_num_pages,
					   const char *modname, uint32_t feature)
{
	return NULL;
}

static inline int ipc_log_context_destroy(void *ctxt)
{
	return 0;
}

static inline __printf(2, 3) int ipc_log_string(void *ilctxt,
						const char *fmt, ...)
{
	return -EINVAL;
}
#endif
