# SPDX-License-Identifier: GPL-2.0-only
ccflags-y += -I$(srctree)/drivers/media/platform/msm/vidc/
# Cross-file helpers are declared in headers the definitions do not include
ccflags-y += -Wno-missing-prototypes
# HFI packets end in one-element arrays that are written past by design;
# keep FORTIFY_SOURCE and UBSAN from treating them as fixed size
ccflags-y += -fstrict-flex-arrays=0 -Wno-array-bounds

msm-vidc-objs := msm_v4l2_vidc.o \
		msm_v4l2_private.o \
		msm_vidc_platform.o \
		msm_vidc_common.o \
		msm_vidc.o \
		msm_vdec.o \
		msm_venc.o \
		msm_cvp.o \
		msm_smem.o \
		msm_vidc_debug.o \
		msm_vidc_res_parse.o \
		venus_hfi.o \
		hfi_response_handler.o \
		hfi_packetization.o \
		vidc_hfi.o \
		msm_vidc_clocks.o \
		msm_vidc_bus_ar50.o

obj-$(CONFIG_MSM_VIDC_V4L2) := msm-vidc.o
