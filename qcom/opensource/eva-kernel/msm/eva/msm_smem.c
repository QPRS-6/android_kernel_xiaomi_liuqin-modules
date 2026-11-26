// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2018-2021, The Linux Foundation. All rights reserved.
 */

#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/dma-direction.h>
#include <linux/dma-mapping.h>
#include <linux/iommu.h>
#include <linux/limits.h>
#include <soc/qcom/secure_buffer.h>
#include <linux/mem-buf.h>
#include <linux/overflow.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/qcom-dma-mapping.h>
#include "msm_cvp_core.h"
#include "msm_cvp_debug.h"
#include "msm_cvp_resources.h"
#include "cvp_core_hfi.h"
#include "msm_cvp_dsp.h"

static int msm_dma_get_device_address(struct dma_buf *dbuf, u32 align,
	dma_addr_t *iova, u32 flags, struct msm_cvp_platform_resources *res,
	struct cvp_dma_mapping_info *mapping_info)
{
	int rc, i;
	struct dma_buf_attachment *attach;
	struct sg_table *table;
	struct context_bank_info *cb;
	struct scatterlist *sg;
	u64 base = 0, end = 0, total = 0, cb_end;

	if (IS_ERR_OR_NULL(dbuf) || !dbuf->size || !res || !iova ||
	    !mapping_info || !is_power_of_2(align)) {
		dprintk(CVP_ERR, "Invalid params: %pK, %pK, %pK\n",
			dbuf, iova, mapping_info);
		return -EINVAL;
	}

	if (mapping_info->dev || mapping_info->domain || mapping_info->table ||
	    mapping_info->attach || mapping_info->buf || mapping_info->cb_info)
		return -EBUSY;
	if (!is_iommu_present(res))
		return -ENODEV;

	cb = msm_cvp_smem_get_context_bank(res, flags);
	if (IS_ERR_OR_NULL(cb) || IS_ERR_OR_NULL(cb->dev)) {
		dprintk(CVP_ERR, "%s: Failed to get context bank device\n",
			__func__);
		return -ENODEV;
	}

	attach = dma_buf_attach(dbuf, cb->dev);
	if (IS_ERR_OR_NULL(attach)) {
		rc = PTR_ERR(attach) ?: -ENOMEM;
		dev_err_ratelimited(cb->dev, "EVA DMA-BUF attach failed: size=%zu rc=%d\n", dbuf->size, rc);
		return rc;
	}

	/* Cache maintenance is performed explicitly for the accessed range. */
	/*
	 * Use the DMA API's actual mapped segment count. The legacy
	 * delayed-unmap cache reports the original count on cache hits.
	 */
	attach->dma_map_attrs |= DMA_ATTR_SKIP_CPU_SYNC;
	/* The 6.6 QCOM DMA protection hook implements the upstream cache hint. */
	if (res->sys_cache_present)
		attach->dma_map_attrs |= DMA_ATTR_SYS_CACHE;

	/* These callers do not hold the dma-buf reservation lock. */
	table = dma_buf_map_attachment_unlocked(attach, DMA_BIDIRECTIONAL);
	if (IS_ERR_OR_NULL(table)) {
		rc = PTR_ERR(table) ?: -ENOMEM;
		dev_err_ratelimited(cb->dev, "EVA DMA-BUF map failed: size=%zu rc=%d\n", dbuf->size, rc);
		goto mem_map_table_failed;
	}
	if (!table->sgl || !table->nents) {
		dev_err_ratelimited(cb->dev, "EVA DMA-BUF map returned no DMA segments\n");
		rc = -EINVAL;
		goto mem_map_sg_failed;
	}

	/* HFI has one 32-bit IOVA, not a physical address or an SG descriptor. */
	for_each_sg(table->sgl, sg, table->nents, i) {
		u64 addr = sg_dma_address(sg), len = sg_dma_len(sg);

		if (!len) {
			rc = -EINVAL;
			goto mem_map_sg_failed;
		}
		if (!total)
			base = addr;
		else if (addr != end) {
			dev_err_ratelimited(cb->dev,
				"EVA DMA segments not contiguous: segment=%d/%u size=%zu len=%llu gap=%lld\n",
				i, table->nents, dbuf->size, len, (s64)(addr - end));
			rc = -EINVAL;
			goto mem_map_sg_failed;
		}
		if (check_add_overflow(addr, len, &end) ||
		    check_add_overflow(total, len, &total)) {
			rc = -EOVERFLOW;
			goto mem_map_sg_failed;
		}
	}
	cb_end = (u64)cb->addr_range.start + cb->addr_range.size;
	if (!base || !IS_ALIGNED(base, align) || total < dbuf->size ||
	    dbuf->size > U32_MAX || !cb->addr_range.size ||
	    base < cb->addr_range.start || end > cb_end || end > (1ULL << 32)) {
		rc = -ERANGE;
		goto mem_map_sg_failed;
	}

	*iova = base;
	mapping_info->dev = cb->dev;
	mapping_info->domain = cb->domain;
	mapping_info->table = table;
	mapping_info->attach = attach;
	mapping_info->buf = dbuf;
	mapping_info->cb_info = cb;
	return 0;
mem_map_sg_failed:
	dma_buf_unmap_attachment_unlocked(attach, table, DMA_BIDIRECTIONAL);
mem_map_table_failed:
	dma_buf_detach(dbuf, attach);
	return rc;
}

static int msm_dma_put_device_address(struct cvp_dma_mapping_info *mapping_info)
{
	int rc = 0;

	if (!mapping_info) {
		dprintk(CVP_WARN, "Invalid mapping_info\n");
		return -EINVAL;
	}

	if (IS_ERR_OR_NULL(mapping_info->dev) ||
	    IS_ERR_OR_NULL(mapping_info->table) ||
	    IS_ERR_OR_NULL(mapping_info->buf) ||
	    IS_ERR_OR_NULL(mapping_info->attach) ||
	    IS_ERR_OR_NULL(mapping_info->cb_info)) {
		dprintk(CVP_WARN, "Invalid params\n");
		return -EINVAL;
	}
	if (mapping_info->attach->dmabuf != mapping_info->buf ||
	    mapping_info->attach->dev != mapping_info->dev)
		return -EINVAL;

	dma_buf_unmap_attachment_unlocked(mapping_info->attach,
		mapping_info->table, DMA_BIDIRECTIONAL);
	dma_buf_detach(mapping_info->buf, mapping_info->attach);

	mapping_info->dev = NULL;
	mapping_info->domain = NULL;
	mapping_info->table = NULL;
	mapping_info->attach = NULL;
	mapping_info->buf = NULL;
	mapping_info->cb_info = NULL;


	return rc;
}

struct dma_buf *msm_cvp_smem_get_dma_buf(int fd)
{
	struct dma_buf *dma_buf;

	dma_buf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dma_buf)) {
		dprintk(CVP_ERR, "Failed to get dma_buf for %d, error %ld\n",
				fd, PTR_ERR(dma_buf));
		dma_buf = NULL;
	}

	return dma_buf;
}

void msm_cvp_smem_put_dma_buf(void *dma_buf)
{
	if (IS_ERR_OR_NULL(dma_buf)) {
		dprintk(CVP_ERR, "%s: NULL dma_buf\n", __func__);
		return;
	}

	dma_buf_put(dma_buf);
}

int msm_cvp_map_smem(struct msm_cvp_inst *inst,
			struct msm_cvp_smem *smem,
			const char *str)
{
	int *vmid_list = NULL;
	int *perms_list = NULL;
	int nelems = 0;
	int rc = 0;

	dma_addr_t iova = 0;
	int temp;
	u32 align = SZ_4K;
	struct dma_buf *dma_buf;

	if (!inst || !inst->core || !smem || IS_ERR_OR_NULL(smem->dma_buf)) {
		dprintk(CVP_ERR, "%s: Invalid params: %pK %pK\n",
				__func__, inst, smem);
		return -EINVAL;
	}

	dma_buf = smem->dma_buf;
	if (!dma_buf->size || dma_buf->size > U32_MAX)
		return -ERANGE;
	rc = mem_buf_dma_buf_copy_vmperm(dma_buf,
			&vmid_list, &perms_list, &nelems);
	if (rc) {
		dprintk(CVP_ERR, "%s fail to get vmid and perms %d\n",
			__func__, rc);
		return rc;
	}
	if (nelems <= 0 || !vmid_list || !perms_list) {
		rc = -EINVAL;
		goto exit;
	}

	for (temp = 0; temp < nelems; temp++) {
		if (vmid_list[temp] == VMID_CP_PIXEL)
			smem->flags |= (SMEM_SECURE | SMEM_PIXEL);
		else if (vmid_list[temp] == VMID_CP_NON_PIXEL)
			smem->flags |= (SMEM_SECURE | SMEM_NON_PIXEL);
		else if (vmid_list[temp] == VMID_CP_CAMERA)
			smem->flags |= (SMEM_SECURE | SMEM_CAMERA);
	}

	rc = msm_dma_get_device_address(dma_buf, align, &iova, smem->flags,
			&(inst->core->resources), &smem->mapping_info);
	if (rc) {
		dprintk(CVP_ERR, "Failed to get device address: %d\n", rc);
		goto exit;
	}
	smem->size = dma_buf->size;
	smem->device_addr = (u32)iova;

	print_smem(CVP_MEM, str, inst, smem);
exit:
	kfree(vmid_list);
	kfree(perms_list);
	return rc;
}

int msm_cvp_unmap_smem(struct msm_cvp_inst *inst,
		struct msm_cvp_smem *smem,
		const char *str)
{
	int rc = 0;

	if (!smem) {
		dprintk(CVP_ERR, "%s: Invalid params: %pK\n", __func__, smem);
		rc = -EINVAL;
		goto exit;
	}

	print_smem(CVP_MEM, str, inst, smem);
	rc = msm_dma_put_device_address(&smem->mapping_info);
	if (rc) {
		dprintk(CVP_ERR, "Failed to put device address: %d\n", rc);
		goto exit;
	}

	smem->device_addr = 0x0;

exit:
	return rc;
}

static int free_dma_mem(struct msm_cvp_smem *mem);

static int alloc_dma_mem(size_t size, u32 align, int map_kernel,
	struct msm_cvp_platform_resources *res, struct msm_cvp_smem *mem)
{
	dma_addr_t iova = 0;
	int rc, cleanup_rc;
	struct dma_buf *dbuf = NULL;
	struct dma_heap *heap = NULL;
	struct mem_buf_lend_kernel_arg arg = { 0 };
	int vmids[1];
	int perms[1];

	if (!res || !mem || !size) {
		dprintk(CVP_ERR, "%s: Invalid params\n", __func__);
		return -EINVAL;
	}
	if (mem->dma_buf || mem->kvaddr || mem->vmap_acquired ||
	    mem->cpu_access_started || mem->lent ||
	    iosys_map_is_set(&mem->dmabuf_map) || mem->mapping_info.dev ||
	    mem->mapping_info.domain || mem->mapping_info.table ||
	    mem->mapping_info.attach || mem->mapping_info.buf ||
	    mem->mapping_info.cb_info)
		return -EBUSY;
	if (size > U32_MAX - (SZ_4K - 1) || align > U32_MAX - (SZ_4K - 1))
		return -EOVERFLOW;

	align = ALIGN(align ?: 1, SZ_4K);
	size = ALIGN(size, SZ_4K);
	if (!is_power_of_2(align))
		return -EINVAL;
	if (!is_iommu_present(res))
		return -ENODEV;
	/* Never substitute HLOS memory for an invalid secure allocation request. */
	if (!!(mem->flags & SMEM_SECURE) !=
	    !!(mem->flags & (SMEM_PIXEL | SMEM_NON_PIXEL)) ||
	    (mem->flags & (SMEM_PIXEL | SMEM_NON_PIXEL)) ==
	    (SMEM_PIXEL | SMEM_NON_PIXEL) || (mem->flags & SMEM_CAMERA))
		return -EINVAL;
	if (map_kernel && (mem->flags & SMEM_SECURE))
		return -EPERM;

	heap = dma_heap_find("qcom,system");
	if (IS_ERR_OR_NULL(heap))
		return PTR_ERR(heap) ?: -ENODEV;

	dbuf = dma_heap_buffer_alloc(heap, size, O_RDWR | O_CLOEXEC, 0);
	dma_heap_put(heap);
	if (IS_ERR_OR_NULL(dbuf)) {
		rc = PTR_ERR(dbuf) ?: -ENOMEM;
		dprintk(CVP_ERR, "Failed to allocate %zx bytes: %d\n", size, rc);
		return rc;
	}
	mem->dma_buf = dbuf;
	if (dbuf->size < size || dbuf->size > U32_MAX) {
		rc = -ERANGE;
		goto fail;
	}
	mem->size = dbuf->size;

	perms[0] = PERM_READ | PERM_WRITE;
	arg.nr_acl_entries = 1;
	arg.vmids = vmids;
	arg.perms = perms;

	rc = 0;
	if (mem->flags & SMEM_NON_PIXEL) {
		vmids[0] = VMID_CP_NON_PIXEL;
		rc = mem_buf_lend(dbuf, &arg);
	} else if (mem->flags & SMEM_PIXEL) {
		vmids[0] = VMID_CP_PIXEL;
		rc = mem_buf_lend(dbuf, &arg);
	}

	if (rc) {
		dprintk(CVP_ERR, "Failed to lend dmabuf %d, vmid %d\n",
			rc, vmids[0]);
		goto fail;
	}
	mem->lent = !!(mem->flags & SMEM_SECURE);

	rc = msm_dma_get_device_address(dbuf, align, &iova, mem->flags,
			res, &mem->mapping_info);
	if (rc) {
		dprintk(CVP_ERR, "Failed to get device address: %d\n",
			rc);
		goto fail;
	}
	mem->device_addr = (u32)iova;

	if (map_kernel) {
		rc = dma_buf_begin_cpu_access(dbuf, DMA_BIDIRECTIONAL);
		if (rc)
			goto fail;
		mem->cpu_access_started = true;
		rc = dma_buf_vmap_unlocked(dbuf, &mem->dmabuf_map);
		if (rc)
			goto fail;
		mem->vmap_acquired = true;
		if (mem->dmabuf_map.is_iomem ||
		    iosys_map_is_null(&mem->dmabuf_map) ||
		    IS_ERR(mem->dmabuf_map.vaddr)) {
			rc = -EOPNOTSUPP;
			goto fail;
		}
		mem->kvaddr = mem->dmabuf_map.vaddr;
	}

	dprintk(CVP_MEM,
		"%s: dma_buf=%pK,iova=%x,size=%u,kvaddr=%pK,flags=%#x\n",
		__func__, mem->dma_buf, mem->device_addr, mem->size,
		mem->kvaddr, mem->flags);
	return rc;

fail:
	cleanup_rc = free_dma_mem(mem);
	if (cleanup_rc) {
		/* The caller must retain mem and retry free; ownership is still real. */
		dprintk(CVP_ERR, "Allocation failed %d; cleanup pending %d\n",
			rc, cleanup_rc);
		return cleanup_rc;
	}
	return rc;
}

static int free_dma_mem(struct msm_cvp_smem *mem)
{
	int rc;

	if (!mem || IS_ERR(mem->dma_buf))
		return -EINVAL;
	if (!mem->dma_buf)
		return 0;
	dprintk(CVP_MEM,
		"%s: dma_buf = %pK, device_addr = %x, size = %d, kvaddr = %pK\n",
		__func__, mem->dma_buf, mem->device_addr, mem->size, mem->kvaddr);

	if (mem->vmap_acquired) {
		/* A broken exporter's successful NULL vmap would BUG in vunmap. */
		if (iosys_map_is_null(&mem->dmabuf_map))
			return -EINVAL;
		dma_buf_vunmap_unlocked(mem->dma_buf, &mem->dmabuf_map);
		iosys_map_clear(&mem->dmabuf_map);
		mem->vmap_acquired = false;
		mem->kvaddr = NULL;
	}
	if (mem->cpu_access_started) {
		rc = dma_buf_end_cpu_access(mem->dma_buf, DMA_BIDIRECTIONAL);
		if (rc)
			return rc;
		mem->cpu_access_started = false;
	}
	if (mem->mapping_info.attach || mem->mapping_info.table ||
	    mem->mapping_info.buf || mem->mapping_info.dev ||
	    mem->mapping_info.domain || mem->mapping_info.cb_info) {
		rc = msm_dma_put_device_address(&mem->mapping_info);
		if (rc)
			return rc;
		mem->device_addr = 0;
	}
	if (mem->lent) {
		rc = mem_buf_reclaim(mem->dma_buf);
		if (rc)
			return rc;
		mem->lent = false;
	}
	dma_buf_put(mem->dma_buf);
	mem->dma_buf = NULL;
	mem->size = 0;
	mem->device_addr = 0;

	return 0;
}

int msm_cvp_smem_alloc(size_t size, u32 align, int map_kernel,
		void *res, struct msm_cvp_smem *smem)
{
	int rc = 0;

	if (!smem || !size) {
		dprintk(CVP_ERR, "%s: NULL smem or %d size\n",
			__func__, (u32)size);
		return -EINVAL;
	}

	rc = alloc_dma_mem(size, align, map_kernel,
		(struct msm_cvp_platform_resources *)res, smem);

	return rc;
}

int msm_cvp_smem_free(struct msm_cvp_smem *smem)
{
	int rc = 0;

	if (!smem) {
		dprintk(CVP_ERR, "NULL smem passed\n");
		return -EINVAL;
	}
	rc = free_dma_mem(smem);

	return rc;
};

int msm_cvp_smem_cache_operations(struct dma_buf *dbuf,
	enum smem_cache_ops cache_op, unsigned long offset, unsigned long size)
{
	enum dma_data_direction direction;
	int rc;

	if (IS_ERR_OR_NULL(dbuf) || !dbuf->ops) {
		dprintk(CVP_ERR, "%s: Invalid params\n", __func__);
		return -EINVAL;
	}
	if (offset > dbuf->size || size > dbuf->size - offset ||
	    offset > UINT_MAX || size > UINT_MAX)
		return -ERANGE;

	switch (cache_op) {
	case SMEM_CACHE_CLEAN:
		direction = DMA_TO_DEVICE;
		break;
	case SMEM_CACHE_CLEAN_INVALIDATE:
		direction = DMA_BIDIRECTIONAL;
		break;
	case SMEM_CACHE_INVALIDATE:
		direction = DMA_FROM_DEVICE;
		break;
	default:
		dprintk(CVP_ERR, "%s: cache (%d) operation not supported\n",
			__func__, cache_op);
		return -EINVAL;
	}
	if (!size)
		return 0;
	/* The partial API does no CMO when an exporter lacks its callbacks. */
	if (dbuf->ops->begin_cpu_access_partial && dbuf->ops->end_cpu_access_partial) {
		rc = dma_buf_begin_cpu_access_partial(dbuf, direction, offset, size);
		if (rc)
			return rc;
		return dma_buf_end_cpu_access_partial(dbuf, direction, offset, size);
	}
	rc = dma_buf_begin_cpu_access(dbuf, direction);
	if (rc)
		return rc;

	return dma_buf_end_cpu_access(dbuf, direction);
}

struct context_bank_info *msm_cvp_smem_get_context_bank(
	struct msm_cvp_platform_resources *res,
	unsigned int flags)
{
	struct context_bank_info *cb = NULL, *match = NULL;
	char *search_str;
	char *non_secure_cb = "cvp_hlos";
	char *secure_nonpixel_cb = "cvp_sec_nonpixel";
	char *secure_pixel_cb = "cvp_sec_pixel";
	bool is_secure = (flags & SMEM_SECURE) ? true : false;

	if (flags & SMEM_PIXEL)
		search_str = secure_pixel_cb;
	else if (flags & SMEM_NON_PIXEL)
		search_str = secure_nonpixel_cb;
	else if (flags & SMEM_CAMERA)
		search_str = secure_pixel_cb;
	else
		search_str = non_secure_cb;

	list_for_each_entry(cb, &res->context_banks, list) {
		if (cb->is_secure == is_secure &&
			!strcmp(search_str, cb->name)) {
			match = cb;
			break;
		}
	}

	if (!match)
		dprintk(CVP_ERR,
			"%s: cb not found for flags %x, is_secure %d\n",
			__func__, flags, is_secure);

	return match;
}

int msm_cvp_map_ipcc_regs(u32 *iova)
{
	struct context_bank_info *cb;
	struct msm_cvp_core *core;
	struct cvp_hfi_device *hfi_ops;
	struct iris_hfi_device *dev = NULL;
	phys_addr_t paddr;
	dma_addr_t mapped;
	u32 size;

	if (!iova || !cvp_driver || list_empty(&cvp_driver->cores))
		return -EINVAL;
	core = list_first_entry(&cvp_driver->cores, struct msm_cvp_core, list);
	if (core) {
		hfi_ops = core->device;
		if (hfi_ops)
			dev = hfi_ops->hfi_device_data;
	}

	if (!dev || !dev->res)
		return -EINVAL;

	paddr = dev->res->ipcc_reg_base;
	size = dev->res->ipcc_reg_size;

	if (!paddr || !size)
		return -EINVAL;

	cb = msm_cvp_smem_get_context_bank(dev->res, 0);
	if (IS_ERR_OR_NULL(cb) || IS_ERR_OR_NULL(cb->dev)) {
		dprintk(CVP_ERR, "%s: fail to get context bank\n", __func__);
		return -EINVAL;
	}
	mapped = dma_map_resource(cb->dev, paddr, size, DMA_BIDIRECTIONAL, 0);
	if (dma_mapping_error(cb->dev, mapped)) {
		dprintk(CVP_WARN, "%s: fail to map IPCC regs\n", __func__);
		return -EFAULT;
	}
	if (!mapped || (u64)mapped > U32_MAX ||
	    size - 1 > U32_MAX - (u64)mapped) {
		dma_unmap_resource(cb->dev, mapped, size, DMA_BIDIRECTIONAL, 0);
		return -ERANGE;
	}
	*iova = mapped;
	return 0;
}
