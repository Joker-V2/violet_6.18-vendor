// SPDX-License-Identifier: GPL-2.0-only
/*
 * Spectra camera as one module: register the drivers in the order their
 * initcalls ran when they were built into the kernel.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>

#define CAM_DRV(init_fn, exit_fn) { #init_fn, init_fn, exit_fn }

int cam_req_mgr_init(void);
void cam_req_mgr_exit(void);
int cam_sync_init(void);
void cam_sync_exit(void);
int cam_smmu_init_module(void);
void cam_smmu_exit_module(void);
int cam_cpas_dev_init_module(void);
void cam_cpas_dev_exit_module(void);
int cam_cdm_intf_init_module(void);
void cam_cdm_intf_exit_module(void);
int cam_hw_cdm_init_module(void);
void cam_hw_cdm_exit_module(void);
int cam_csid_ppi170_init_module(void);
void cam_csid_ppi170_exit_module(void);
int cam_ife_csid17x_init_module(void);
void cam_ife_csid17x_exit_module(void);
int cam_ife_csid_lite_init_module(void);
void cam_ife_csid_lite_exit_module(void);
int cam_vfe_init_module(void);
void cam_vfe_exit_module(void);
int cam_isp_dev_init_module(void);
void cam_isp_dev_exit_module(void);
int cam_res_mgr_init(void);
void cam_res_mgr_exit(void);
int cam_cci_init_module(void);
void cam_cci_exit_module(void);
int cam_csiphy_init_module(void);
void cam_csiphy_exit_module(void);
int cam_actuator_driver_init(void);
void cam_actuator_driver_exit(void);
int cam_sensor_driver_init(void);
void cam_sensor_driver_exit(void);
int cam_flash_init_module(void);
void cam_flash_exit_module(void);
int cam_eeprom_driver_init(void);
void cam_eeprom_driver_exit(void);
int cam_a5_init_module(void);
void cam_a5_exit_module(void);
int cam_ipe_init_module(void);
void cam_ipe_exit_module(void);
int cam_bps_init_module(void);
void cam_bps_exit_module(void);
int cam_icp_init_module(void);
void cam_icp_exit_module(void);
int cam_jpeg_enc_init_module(void);
void cam_jpeg_enc_exit_module(void);
int cam_jpeg_dma_init_module(void);
void cam_jpeg_dma_exit_module(void);
int cam_jpeg_dev_init_module(void);
void cam_jpeg_dev_exit_module(void);
int cam_fd_hw_init_module(void);
void cam_fd_hw_exit_module(void);
int cam_fd_dev_init_module(void);
void cam_fd_dev_exit_module(void);
int cam_lrme_hw_init_module(void);
void cam_lrme_hw_exit_module(void);
int cam_lrme_dev_init_module(void);
void cam_lrme_dev_exit_module(void);
int cam_req_mgr_late_init(void);

struct cam_drv {
	const char *name;
	int (*init)(void);
	void (*exit)(void);
};

static const struct cam_drv cam_drvs[] = {
	CAM_DRV(cam_req_mgr_init, cam_req_mgr_exit),
	CAM_DRV(cam_sync_init, cam_sync_exit),
	CAM_DRV(cam_smmu_init_module, cam_smmu_exit_module),
	CAM_DRV(cam_cpas_dev_init_module, cam_cpas_dev_exit_module),
	CAM_DRV(cam_cdm_intf_init_module, cam_cdm_intf_exit_module),
	CAM_DRV(cam_hw_cdm_init_module, cam_hw_cdm_exit_module),
	CAM_DRV(cam_csid_ppi170_init_module, cam_csid_ppi170_exit_module),
	CAM_DRV(cam_ife_csid17x_init_module, cam_ife_csid17x_exit_module),
	CAM_DRV(cam_ife_csid_lite_init_module, cam_ife_csid_lite_exit_module),
	CAM_DRV(cam_vfe_init_module, cam_vfe_exit_module),
	CAM_DRV(cam_isp_dev_init_module, cam_isp_dev_exit_module),
	CAM_DRV(cam_res_mgr_init, cam_res_mgr_exit),
	CAM_DRV(cam_cci_init_module, cam_cci_exit_module),
	CAM_DRV(cam_csiphy_init_module, cam_csiphy_exit_module),
	CAM_DRV(cam_actuator_driver_init, cam_actuator_driver_exit),
	CAM_DRV(cam_sensor_driver_init, cam_sensor_driver_exit),
	CAM_DRV(cam_flash_init_module, cam_flash_exit_module),
	CAM_DRV(cam_eeprom_driver_init, cam_eeprom_driver_exit),
	CAM_DRV(cam_a5_init_module, cam_a5_exit_module),
	CAM_DRV(cam_ipe_init_module, cam_ipe_exit_module),
	CAM_DRV(cam_bps_init_module, cam_bps_exit_module),
	CAM_DRV(cam_icp_init_module, cam_icp_exit_module),
	CAM_DRV(cam_jpeg_enc_init_module, cam_jpeg_enc_exit_module),
	CAM_DRV(cam_jpeg_dma_init_module, cam_jpeg_dma_exit_module),
	CAM_DRV(cam_jpeg_dev_init_module, cam_jpeg_dev_exit_module),
	CAM_DRV(cam_fd_hw_init_module, cam_fd_hw_exit_module),
	CAM_DRV(cam_fd_dev_init_module, cam_fd_dev_exit_module),
	CAM_DRV(cam_lrme_hw_init_module, cam_lrme_hw_exit_module),
	CAM_DRV(cam_lrme_dev_init_module, cam_lrme_dev_exit_module),
	/* late_initcall()s */
	CAM_DRV(cam_req_mgr_late_init, NULL),
};

static void cam_drvs_exit(int count)
{
	while (count--)
		if (cam_drvs[count].exit)
			cam_drvs[count].exit();
}

static int __init camera_init(void)
{
	int i, rc;

	for (i = 0; i < ARRAY_SIZE(cam_drvs); i++) {
		rc = cam_drvs[i].init();
		if (rc) {
			pr_err("camera: %s failed: %d\n", cam_drvs[i].name, rc);
			cam_drvs_exit(i);
			return rc;
		}
	}

	return 0;
}

static void __exit camera_exit(void)
{
	cam_drvs_exit(ARRAY_SIZE(cam_drvs));
}

module_init(camera_init);
module_exit(camera_exit);

MODULE_DESCRIPTION("Qualcomm Spectra camera");
MODULE_LICENSE("GPL v2");
MODULE_IMPORT_NS("DMA_BUF");
