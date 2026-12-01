# msm_6.18-vendor

The Qualcomm drivers of the Redmi Note 7 Pro (violet, SM6150) for the 6.18
kernel in [msm_6.18](https://github.com/Joker-V2/msm_6.18), built out of tree
as modules. The kernel itself stays an ACK kernel with the device tree, the
violet defconfig and the fixes it needs.

| Driver | Path | Module |
| --- | --- | --- |
| SDE display | `techpack/display` | `msm_drm.ko` |
| Adreno GPU | `drivers/gpu/msm` | `msm_kgsl.ko` |
| Video codec | `drivers/media/platform/msm/vidc` | `msm-vidc.ko` |
| Audio (APR/Q6, Bolero, WCD937x, TAS2563) | `techpack/audio` | `*_dlkm.ko` |
| FastRPC | `drivers/char/adsprpc` | `frpc-adsprpc.ko` |
| DSP loader, modem and Wi-Fi/BT switches | `drivers/soc/qcom` | `cdsp-loader.ko`, `subsys-compat.ko`, `rmtfs-uio.ko`, `wlan-state.ko`, `btpower.ko` |
| QSEECOM, TEE shared memory bridge, `/dev/ion` | `drivers/misc/qseecom`, `drivers/firmware/qcom`, `drivers/dma-buf/heaps` | `qseecom.ko`, `qtee_shmbridge.ko`, `msm_legacy_ion.ko` |
| Charger, fuel gauge, PMIC revision | `drivers/power/supply/qcom`, `drivers/platform/msm` | `qpnp-smb5-main.ko`, `qcom-qpnp-qg.ko`, `pmic-voter.ko`, `battery-profile-loader.ko`, `qpnp-revid.ko` |
| Vibrator | `drivers/leds` | `leds-qpnp-vibrator-ldo.ko` |
| Fingerprint (FPC, Goodix) | `drivers/misc` | `fpc1020_tee.ko`, `goodix_fp.ko` |

Their options are in `configs/violet.config`, not in the kernel `.config`.
Kbuild gets them as make variables and the C code as a generated autoconf
header (`scripts/gen-autoconf.sh`). The kernel's `CONFIG_VIOLET_VENDOR_MODULES`
builds in the helpers they select.

## Build

Against a kernel configured and built with `O=`:

    make KERNEL_SRC=../msm_6.18 KERNEL_OUT=../out VENDOR_OUT=../vendor-out \
         ARCH=arm64 LLVM=1 -j$(nproc) modules

`modules_install` installs them under `INSTALL_MOD_PATH`. First-stage init
loads all of them from the boot ramdisk.

A ROM build syncs this repo next to the kernel and lists it in
`TARGET_KERNEL_EXT_MODULES`; kernel.mk then runs this Makefile with
`KERNEL_SRC` and `O`. `android/vendor-uapi/include` holds the msm-4.14 UAPI
the Qualcomm HALs build against: pass it to the kernel's `headers_install` as
`VENDOR_UAPI`.

The branches follow msm_6.18's: `6.18` goes with `6.18`, `6.18-dbg` with
`6.18-dbg`.
