// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2012-2019, The Linux Foundation. All rights reserved.
 */

#include <linux/dma-mapping.h>
#include <linux/interconnect.h>
#include <linux/iommu.h>
#include <linux/of.h>
#include <linux/pm_domain.h>
#include <linux/pm_opp.h>
#include <linux/slab.h>
#include "msm_vidc_debug.h"
#include "msm_vidc_resources.h"
#include "msm_vidc_res_parse.h"

/*
 * The core is described by the upstream "qcom,*-venus" binding: its clocks,
 * power domains and interconnect paths are looked up by those names.
 */
static const struct {
	const char *name;
	bool has_scaling;
} vidc_clocks[] = {
	{ "core", true },
	{ "iface", false },
	{ "bus", false },
	{ "vcodec0_core", true },
	{ "vcodec0_bus", false },
};

static const struct {
	const char *name;
	bool has_hw_power_collapse;
} vidc_gdscs[] = {
	{ "venus", false },
	{ "vcodec0", true },
};

static const struct {
	const char *name;
	unsigned int range[2];
	bool is_ddr;
} vidc_buses[] = {
	{ "cpu-cfg", { 1000, 1000 }, false },
	/* Venus data plus its ARM9 firmware traffic, in kBps */
	{ "video-mem", { 1000, 2128000 }, true },
};

/* Non-secure IOVA window and CP ranges the firmware is told about */
#define VIDC_NS_IOVA_START		0x70800000
#define VIDC_NS_IOVA_SIZE		0x6f800000
#define VIDC_CP_NONPIXEL_START		0x01000000
#define VIDC_CP_NONPIXEL_SIZE		0x24800000

static const u32 vidc_allowed_clocks[] = {
	133330000, 240000000, 300000000, 380000000, 410000000,
};

/* Everything is device managed */
void msm_vidc_free_platform_resources(
			struct msm_vidc_platform_resources *res)
{
}

static int find_key_value(struct msm_vidc_platform_data *platform_data,
	const char *key)
{
	int i = 0;
	struct msm_vidc_common_data *common_data = platform_data->common_data;
	int size = platform_data->common_data_length;

	for (i = 0; i < size; i++) {
		if (!strcmp(common_data[i].key, key))
			return common_data[i].value;
	}
	return 0;
}


int read_platform_resources_from_drv_data(
		struct msm_vidc_core *core)
{
	struct msm_vidc_platform_data *platform_data;
	struct msm_vidc_platform_resources *res;
	int rc = 0;

	if (!core || !core->platform_data) {
		dprintk(VIDC_ERR, "%s Invalid data\n", __func__);
		return -ENOENT;
	}
	platform_data = core->platform_data;
	res = &core->resources;

	res->codec_data_count = platform_data->codec_data_length;
	res->codec_data = platform_data->codec_data;

	res->sku_version = platform_data->sku_version;

	res->fw_name = "venus.mdt";

	dprintk(VIDC_DBG, "Firmware filename: %s\n", res->fw_name);

	res->max_load = find_key_value(platform_data,
			"qcom,max-hw-load");

	res->max_hq_mbs_per_frame = find_key_value(platform_data,
			"qcom,max-hq-mbs-per-frame");

	res->max_hq_mbs_per_sec = find_key_value(platform_data,
			"qcom,max-hq-mbs-per-sec");

	res->sw_power_collapsible = find_key_value(platform_data,
			"qcom,sw-power-collapse");

	res->never_unload_fw =  find_key_value(platform_data,
			"qcom,never-unload-fw");

	res->debug_timeout = find_key_value(platform_data,
			"qcom,debug-timeout");

	res->pm_qos_latency_us = find_key_value(platform_data,
			"qcom,pm-qos-latency-us");

	res->max_secure_inst_count = find_key_value(platform_data,
			"qcom,max-secure-instances");

	res->slave_side_cp = find_key_value(platform_data,
			"qcom,slave-side-cp");
	res->thermal_mitigable = find_key_value(platform_data,
			"qcom,enable-thermal-mitigation");
	res->msm_vidc_pwr_collapse_delay = find_key_value(platform_data,
			"qcom,power-collapse-delay");
	res->msm_vidc_firmware_unload_delay = find_key_value(platform_data,
			"qcom,fw-unload-delay");
	res->msm_vidc_hw_rsp_timeout = find_key_value(platform_data,
			"qcom,hw-resp-timeout");
	res->domain_cvp = find_key_value(platform_data,
			"qcom,domain-cvp");
	res->non_fatal_pagefaults = find_key_value(platform_data,
			"qcom,domain-attr-non-fatal-faults");
	res->cache_pagetables = find_key_value(platform_data,
			"qcom,domain-attr-cache-pagetables");
	res->decode_batching = find_key_value(platform_data,
			"qcom,decode-batching");
	res->dcvs = find_key_value(platform_data,
			"qcom,dcvs");
	res->fw_cycles = find_key_value(platform_data,
			"qcom,fw-cycles");
	res->fw_vpp_cycles = find_key_value(platform_data,
			"qcom,fw-vpp-cycles");

	res->csc_coeff_data = &platform_data->csc_data;

	res->vpu_ver = platform_data->vpu_ver;

	res->ubwc_config = platform_data->ubwc_config;
	res->ubwc_config_length = platform_data->ubwc_config_length;

	return rc;

}


static int msm_vidc_load_clocks(struct msm_vidc_platform_resources *res)
{
	struct device *dev = &res->pdev->dev;
	struct clock_set *clocks = &res->clock_set;
	u32 i;

	clocks->clock_tbl = devm_kcalloc(dev, ARRAY_SIZE(vidc_clocks),
					 sizeof(*clocks->clock_tbl), GFP_KERNEL);
	if (!clocks->clock_tbl)
		return -ENOMEM;

	for (i = 0; i < ARRAY_SIZE(vidc_clocks); i++) {
		clocks->clock_tbl[i].name = vidc_clocks[i].name;
		clocks->clock_tbl[i].has_scaling = vidc_clocks[i].has_scaling;
	}
	clocks->count = ARRAY_SIZE(vidc_clocks);

	res->allowed_clks_tbl = devm_kcalloc(dev,
			ARRAY_SIZE(vidc_allowed_clocks),
			sizeof(*res->allowed_clks_tbl), GFP_KERNEL);
	if (!res->allowed_clks_tbl)
		return -ENOMEM;

	/* Kept in descending order, as the clock scaling code expects */
	for (i = 0; i < ARRAY_SIZE(vidc_allowed_clocks); i++)
		res->allowed_clks_tbl[i].clock_rate =
			vidc_allowed_clocks[ARRAY_SIZE(vidc_allowed_clocks) - 1 - i];
	res->allowed_clks_tbl_size = ARRAY_SIZE(vidc_allowed_clocks);

	return 0;
}

static const char * const vidc_gdsc_names[] = { "venus", "vcodec0" };
static const char * const vidc_opp_pd_names[] = { "cx" };

static int msm_vidc_load_gdscs(struct msm_vidc_platform_resources *res)
{
	struct device *dev = &res->pdev->dev;
	struct regulator_set *gdscs = &res->regulator_set;
	struct dev_pm_domain_attach_data gdsc_data = {
		.pd_names = vidc_gdsc_names,
		.num_pd_names = ARRAY_SIZE(vidc_gdsc_names),
		.pd_flags = PD_FLAG_NO_DEV_LINK,
	};
	struct dev_pm_domain_attach_data opp_pd_data = {
		.pd_names = vidc_opp_pd_names,
		.num_pd_names = ARRAY_SIZE(vidc_opp_pd_names),
		.pd_flags = PD_FLAG_DEV_LINK_ON | PD_FLAG_REQUIRED_OPP,
	};
	struct dev_pm_domain_list *gdsc_list, *opp_pd_list;
	u32 i;
	int rc;

	rc = devm_pm_domain_attach_list(dev, &gdsc_data, &gdsc_list);
	if (rc < 0)
		return rc;

	/* CX follows the core clock through the OPP table */
	rc = devm_pm_domain_attach_list(dev, &opp_pd_data, &opp_pd_list);
	if (rc < 0)
		return rc;

	rc = devm_pm_opp_set_clkname(dev, "core");
	if (rc)
		return rc;

	rc = devm_pm_opp_of_add_table(dev);
	if (rc)
		return rc;

	gdscs->regulator_tbl = devm_kcalloc(dev, ARRAY_SIZE(vidc_gdscs),
				sizeof(*gdscs->regulator_tbl), GFP_KERNEL);
	if (!gdscs->regulator_tbl)
		return -ENOMEM;

	for (i = 0; i < ARRAY_SIZE(vidc_gdscs); i++) {
		struct regulator_info *rinfo = &gdscs->regulator_tbl[i];

		rinfo->name = vidc_gdscs[i].name;
		rinfo->has_hw_power_collapse =
			vidc_gdscs[i].has_hw_power_collapse;
		rinfo->pd_dev = gdsc_list->pd_devs[i];
	}
	gdscs->count = ARRAY_SIZE(vidc_gdscs);

	return 0;
}

static int msm_vidc_load_buses(struct msm_vidc_platform_resources *res)
{
	struct device *dev = &res->pdev->dev;
	struct bus_set *buses = &res->bus_set;
	u32 i;

	buses->bus_tbl = devm_kcalloc(dev, ARRAY_SIZE(vidc_buses),
				      sizeof(*buses->bus_tbl), GFP_KERNEL);
	if (!buses->bus_tbl)
		return -ENOMEM;

	for (i = 0; i < ARRAY_SIZE(vidc_buses); i++) {
		struct bus_info *bus = &buses->bus_tbl[i];

		bus->name = vidc_buses[i].name;
		bus->range[0] = vidc_buses[i].range[0];
		bus->range[1] = vidc_buses[i].range[1];
		bus->is_ddr = vidc_buses[i].is_ddr;
		bus->path = devm_of_icc_get(dev, bus->name);
		if (IS_ERR(bus->path)) {
			int rc = PTR_ERR(bus->path);

			bus->path = NULL;
			buses->count = i;
			return rc;
		}
	}
	buses->count = ARRAY_SIZE(vidc_buses);

	return 0;
}

/* May run in hard IRQ context, depending on the SMMU implementation */
static int msm_vidc_smmu_fault_handler(struct iommu_domain *domain,
		struct device *dev, unsigned long iova, int flags, void *token)
{
	struct msm_vidc_core *core = token;

	if (core->smmu_fault_handled && core->resources.non_fatal_pagefaults) {
		dprintk_ratelimit(VIDC_ERR,
				  "%s: non-fatal pagefault address: %lx\n",
				  __func__, iova);
		return 0;
	}

	dprintk(VIDC_ERR, "%s - faulting address: %lx flags %#x\n",
		__func__, iova, flags);
	core->smmu_fault_handled = true;

	/* Let the SMMU driver print FAR/FSR/SID as well */
	return -ENOSYS;
}

/* The core device sits behind the non-secure context bank itself */
static int msm_vidc_setup_context_bank(struct msm_vidc_platform_resources *res)
{
	struct device *dev = &res->pdev->dev;
	struct msm_vidc_core *core =
		container_of(res, struct msm_vidc_core, resources);
	struct iommu_domain *domain;
	struct context_bank_info *cb;
	int rc;

	if (!device_iommu_mapped(dev))
		return -EPROBE_DEFER;

	domain = iommu_get_domain_for_dev(dev);
	if (!domain)
		return -ENODEV;

	/* The firmware cannot reach anything from 0xe0000000 up */
	rc = dma_set_mask_and_coherent(dev, (u64)VIDC_NS_IOVA_START +
				       VIDC_NS_IOVA_SIZE - 1);
	if (rc)
		return rc;

	/* Let the IOMMU merge scattered buffers into one IOVA range */
	dma_set_max_seg_size(dev, UINT_MAX);

	cb = devm_kzalloc(dev, sizeof(*cb), GFP_KERNEL);
	if (!cb)
		return -ENOMEM;

	cb->name = "venus_ns";
	cb->buffer_type = 0xfff;
	cb->addr_range.start = VIDC_NS_IOVA_START;
	cb->addr_range.size = VIDC_NS_IOVA_SIZE;
	cb->dev = dev;
	list_add_tail(&cb->list, &res->context_banks);

	iommu_set_fault_handler(domain, msm_vidc_smmu_fault_handler, core);

	res->cp_nonpixel_start = VIDC_CP_NONPIXEL_START;
	res->cp_nonpixel_size = VIDC_CP_NONPIXEL_SIZE;

	return 0;
}

int read_platform_resources_from_dt(
		struct msm_vidc_platform_resources *res)
{
	struct platform_device *pdev = res->pdev;
	struct resource *kres;
	int irq, rc;

	INIT_LIST_HEAD(&res->context_banks);

	kres = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!kres)
		return -ENODEV;
	res->register_base = kres->start;
	res->register_size = resource_size(kres);

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	res->irq = irq;

	rc = msm_vidc_setup_context_bank(res);
	if (rc)
		return rc;

	rc = msm_vidc_load_clocks(res);
	if (rc)
		return rc;

	rc = msm_vidc_load_gdscs(res);
	if (rc)
		return dev_err_probe(&pdev->dev, rc, "failed to attach GDSCs\n");

	rc = msm_vidc_load_buses(res);
	if (rc)
		return dev_err_probe(&pdev->dev, rc, "failed to get buses\n");

	return 0;
}

