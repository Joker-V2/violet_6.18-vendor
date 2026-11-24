// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2012-2019, The Linux Foundation. All rights reserved.
 */

#include <linux/dma-buf.h>
#include <linux/dma-direction.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/types.h>
#include "msm_vidc.h"
#include "msm_vidc_debug.h"
#include "msm_vidc_resources.h"

/*
 * Client buffers are dma-bufs (from the dma-buf heaps or gralloc); they are
 * mapped for the core through its context bank.  Driver-owned buffers are
 * plain DMA allocations on that same device.
 */

static int msm_smem_dma_range(struct sg_table *table, dma_addr_t *iova,
			      unsigned long *size)
{
	struct scatterlist *sg;
	dma_addr_t start, next;
	unsigned long len = 0;
	int i;

	if (!table->sgl || !table->nents)
		return -EINVAL;

	start = next = sg_dma_address(table->sgl);
	for_each_sgtable_dma_sg(table, sg, i) {
		if (sg_dma_address(sg) != next)
			return -EINVAL;
		next += sg_dma_len(sg);
		len += sg_dma_len(sg);
	}

	*iova = start;
	*size = len;
	return 0;
}

static int msm_dma_get_device_address(struct dma_buf *dbuf,
	dma_addr_t *iova, unsigned long *buffer_size,
	unsigned long flags, enum hal_buffer buffer_type,
	unsigned long session_type, struct msm_vidc_platform_resources *res,
	struct dma_mapping_info *mapping_info)
{
	struct dma_buf_attachment *attach;
	struct context_bank_info *cb;
	struct sg_table *table;
	int rc;

	cb = msm_smem_get_context_bank(session_type, flags & SMEM_SECURE,
				       res, buffer_type);
	if (!cb)
		return -EIO;

	if (dbuf->size < *buffer_size) {
		dprintk(VIDC_ERR, "Size mismatch: dmabuf %zu expected %lu\n",
			dbuf->size, *buffer_size);
		return -EINVAL;
	}

	attach = dma_buf_attach(dbuf, cb->dev);
	if (IS_ERR(attach)) {
		dprintk(VIDC_ERR, "Failed to attach dmabuf\n");
		return PTR_ERR(attach);
	}

	table = dma_buf_map_attachment_unlocked(attach, DMA_BIDIRECTIONAL);
	if (IS_ERR(table)) {
		rc = PTR_ERR(table);
		dprintk(VIDC_ERR, "Failed to map table\n");
		goto err_detach;
	}

	/* The firmware takes one address: the IOVA range must be contiguous */
	rc = msm_smem_dma_range(table, iova, buffer_size);
	if (rc) {
		dprintk(VIDC_ERR, "dmabuf mapped in %u pieces\n", table->nents);
		goto err_unmap;
	}

	mapping_info->dev = cb->dev;
	mapping_info->table = table;
	mapping_info->attach = attach;
	mapping_info->buf = dbuf;
	mapping_info->cb_info = cb;

	return 0;

err_unmap:
	dma_buf_unmap_attachment_unlocked(attach, table, DMA_BIDIRECTIONAL);
err_detach:
	dma_buf_detach(dbuf, attach);
	return rc;
}

static int msm_dma_put_device_address(struct dma_mapping_info *mapping_info)
{
	if (!mapping_info->table || !mapping_info->attach ||
	    !mapping_info->buf) {
		dprintk(VIDC_WARN, "Invalid mapping\n");
		return -EINVAL;
	}

	dma_buf_unmap_attachment_unlocked(mapping_info->attach,
					  mapping_info->table,
					  DMA_BIDIRECTIONAL);
	dma_buf_detach(mapping_info->buf, mapping_info->attach);
	memset(mapping_info, 0, sizeof(*mapping_info));

	return 0;
}

struct dma_buf *msm_smem_get_dma_buf(int fd)
{
	struct dma_buf *dma_buf;

	dma_buf = dma_buf_get(fd);
	if (IS_ERR(dma_buf)) {
		dprintk(VIDC_ERR, "Failed to get dma_buf for %d, error %ld\n",
			fd, PTR_ERR(dma_buf));
		return NULL;
	}

	return dma_buf;
}

void msm_smem_put_dma_buf(void *dma_buf)
{
	if (!dma_buf) {
		dprintk(VIDC_ERR, "%s: NULL dma_buf\n", __func__);
		return;
	}

	dma_buf_put((struct dma_buf *)dma_buf);
}

int msm_smem_map_dma_buf(struct msm_vidc_inst *inst, struct msm_smem *smem)
{
	unsigned long buffer_size;
	struct dma_buf *dbuf;
	dma_addr_t iova = 0;
	int rc;

	if (!inst || !smem) {
		dprintk(VIDC_ERR, "%s: Invalid params: %pK %pK\n",
			__func__, inst, smem);
		return -EINVAL;
	}

	if (smem->refcount) {
		smem->refcount++;
		return 0;
	}

	dbuf = msm_smem_get_dma_buf(smem->fd);
	if (!dbuf)
		return -EINVAL;

	/* Secure buffers need the content-protected context banks */
	smem->flags |= SMEM_CACHED;
	smem->dma_buf = dbuf;

	buffer_size = smem->size;
	rc = msm_dma_get_device_address(dbuf, &iova, &buffer_size,
			smem->flags, smem->buffer_type, inst->session_type,
			&inst->core->resources, &smem->mapping_info);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to get device address: %d\n", rc);
		goto err_put;
	}

	if (upper_32_bits(iova)) {
		dprintk(VIDC_ERR, "iova %pad above 32 bits\n", &iova);
		msm_dma_put_device_address(&smem->mapping_info);
		rc = -EINVAL;
		goto err_put;
	}

	smem->device_addr = (u32)iova + smem->offset;
	smem->refcount++;

	return 0;

err_put:
	msm_smem_put_dma_buf(dbuf);
	smem->dma_buf = NULL;
	return rc;
}

int msm_smem_unmap_dma_buf(struct msm_vidc_inst *inst, struct msm_smem *smem)
{
	int rc;

	if (!inst || !smem) {
		dprintk(VIDC_ERR, "%s: Invalid params: %pK %pK\n",
			__func__, inst, smem);
		return -EINVAL;
	}

	if (!smem->refcount) {
		dprintk(VIDC_WARN,
			"unmap called while refcount is zero already\n");
		return -EINVAL;
	}

	if (--smem->refcount)
		return 0;

	rc = msm_dma_put_device_address(&smem->mapping_info);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to put device address: %d\n", rc);
		return rc;
	}

	msm_smem_put_dma_buf(smem->dma_buf);
	smem->device_addr = 0x0;
	smem->dma_buf = NULL;

	return 0;
}

int msm_smem_alloc(size_t size, u32 align, u32 flags,
	enum hal_buffer buffer_type, int map_kernel,
	void *res, u32 session_type, struct msm_smem *smem)
{
	struct msm_vidc_platform_resources *vres = res;
	unsigned long attrs = map_kernel ? 0 : DMA_ATTR_NO_KERNEL_MAPPING;
	struct context_bank_info *cb;
	dma_addr_t iova;
	void *cpu_addr;

	if (!smem || !size || !vres) {
		dprintk(VIDC_ERR, "%s: invalid params\n", __func__);
		return -EINVAL;
	}

	if (flags & SMEM_SECURE) {
		dprintk(VIDC_ERR, "%s: secure memory is not supported\n",
			__func__);
		return -EOPNOTSUPP;
	}

	cb = msm_smem_get_context_bank(session_type, false, vres,
				       buffer_type);
	if (!cb)
		return -EIO;

	size = ALIGN(size, SZ_4K);
	cpu_addr = dma_alloc_attrs(cb->dev, size, &iova, GFP_KERNEL, attrs);
	if (!cpu_addr) {
		dprintk(VIDC_ERR, "Failed to allocate %zx bytes, flags %#x\n",
			size, flags);
		return -ENOMEM;
	}

	smem->flags = flags & ~SMEM_CACHED;
	smem->buffer_type = buffer_type;
	smem->offset = 0;
	smem->size = size;
	smem->dma_buf = NULL;
	smem->dma_handle = iova;
	smem->device_addr = (u32)iova;
	smem->kvaddr = map_kernel ? cpu_addr : NULL;
	smem->mapping_info.dev = cb->dev;
	smem->mapping_info.cpu_addr = cpu_addr;

	dprintk(VIDC_DBG,
		"%s: device_addr = %x, size = %d, kvaddr = %pK, buffer_type = %#x\n",
		__func__, smem->device_addr, smem->size, smem->kvaddr,
		smem->buffer_type);

	return 0;
}

int msm_smem_free(struct msm_smem *smem)
{
	void *cpu_addr;

	if (!smem) {
		dprintk(VIDC_ERR, "NULL smem passed\n");
		return -EINVAL;
	}

	if (!smem->mapping_info.dev)
		return 0;

	cpu_addr = smem->mapping_info.cpu_addr;
	dma_free_attrs(smem->mapping_info.dev, smem->size, cpu_addr,
		       smem->dma_handle,
		       smem->kvaddr ? 0 : DMA_ATTR_NO_KERNEL_MAPPING);

	smem->device_addr = 0x0;
	smem->dma_handle = 0;
	smem->kvaddr = NULL;
	memset(&smem->mapping_info, 0, sizeof(smem->mapping_info));

	return 0;
}

/* Driver-owned buffers are coherent; client dma-bufs sync through the exporter */
int msm_smem_cache_operations(struct dma_buf *dbuf,
	enum smem_cache_ops cache_op, unsigned long offset, unsigned long size)
{
	int rc;

	if (!dbuf) {
		dprintk(VIDC_ERR, "%s: Invalid params\n", __func__);
		return -EINVAL;
	}

	switch (cache_op) {
	case SMEM_CACHE_CLEAN:
	case SMEM_CACHE_CLEAN_INVALIDATE:
		rc = dma_buf_begin_cpu_access(dbuf, DMA_TO_DEVICE);
		if (rc)
			break;
		rc = dma_buf_end_cpu_access(dbuf, DMA_TO_DEVICE);
		break;
	case SMEM_CACHE_INVALIDATE:
		rc = dma_buf_begin_cpu_access(dbuf, DMA_FROM_DEVICE);
		if (rc)
			break;
		rc = dma_buf_end_cpu_access(dbuf, DMA_FROM_DEVICE);
		break;
	default:
		dprintk(VIDC_ERR, "%s: cache (%d) operation not supported\n",
			__func__, cache_op);
		rc = -EINVAL;
		break;
	}

	return rc;
}

struct context_bank_info *msm_smem_get_context_bank(u32 session_type,
	bool is_secure, struct msm_vidc_platform_resources *res,
	enum hal_buffer buffer_type)
{
	struct context_bank_info *cb = NULL, *match = NULL;

	/*
	 * HAL_BUFFER_INPUT is directly mapped to bitstream CB in DT
	 * as the buffer type structure was initially designed
	 * just for decoder. For Encoder, input should be mapped to
	 * yuvpixel CB. Persist is mapped to nonpixel CB.
	 * So swap the buffer types just in this local scope.
	 */
	if (is_secure && session_type == MSM_VIDC_ENCODER) {
		if (buffer_type == HAL_BUFFER_INPUT)
			buffer_type = HAL_BUFFER_OUTPUT;
		else if (buffer_type == HAL_BUFFER_OUTPUT)
			buffer_type = HAL_BUFFER_INPUT;
		else if (buffer_type == HAL_BUFFER_INTERNAL_PERSIST)
			buffer_type = HAL_BUFFER_INTERNAL_PERSIST_1;
	}

	list_for_each_entry(cb, &res->context_banks, list) {
		if (cb->is_secure == is_secure &&
				cb->buffer_type & buffer_type) {
			match = cb;
			break;
		}
	}
	if (!match)
		dprintk(VIDC_ERR,
			"%s: cb not found for buffer_type %x, is_secure %d\n",
			__func__, buffer_type, is_secure);

	return match;
}
