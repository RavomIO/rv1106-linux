#!/bin/bash

#################################################
# Board Config: Industio IDO-EVB1106-V1 (eMMC)
#################################################
export LF_ORIGIN_BOARD_CONFIG=BoardConfig-EMMC-Buildroot-IDO_EVB1106_V1-IPC.mk
export RK_CHIP=rv1106
export RK_APP_TYPE=RKIPC_RV1106
export RK_BOOTARGS_CMA_SIZE="66M"
export RK_KERNEL_DTS=rv1106-ido-evb1106-v1-emmc.dts

#################################################
# BOOT_MEDIUM (eMMC 8GB/16GB)
#################################################
export RK_BOOT_MEDIUM=emmc
export RK_UBOOT_DEFCONFIG_FRAGMENT="rk-emmc.config"
export RK_PARTITION_CMD_IN_ENV="32K(env),512K@32K(idblock),256K(uboot),32M(boot),512M(oem),256M(userdata),-(rootfs)"
export RK_PARTITION_FS_TYPE_CFG=rootfs@IGNORE@ext4,userdata@/userdata@ext4,oem@/oem@ext4

#################################################
# TARGET_ROOTFS
#################################################
export LF_TARGET_ROOTFS=buildroot
export RK_BUILDROOT_DEFCONFIG=luckfox_pico_defconfig

#################################################
# Defconfig & Toolchain
#################################################
export RK_ARCH=arm
export RK_TOOLCHAIN_CROSS=arm-rockchip830-linux-uclibcgnueabihf
export RK_MISC=wipe_all-misc.img
export RK_UBOOT_DEFCONFIG=luckfox_rv1106_uboot_defconfig
export RK_KERNEL_DEFCONFIG=luckfox_rv1106_linux_defconfig
export RK_KERNEL_DEFCONFIG_FRAGMENT="rv1106-ido-evb1106.config"

# Default camera IQ files: GC2093 (IDO-EVB1106-V1 default) + SC3336
export RK_CAMERA_SENSOR_IQFILES="gc2093_SIDA209300461_60IRC_F20.json sc3336_CMK-OT2119-PC1_30IRC-F16.json"

export RK_BUILD_APP_TO_OEM_PARTITION=y
export RK_ENABLE_ROCKCHIP_TEST=y

#################################################
# PRE and POST
#################################################
export RK_PRE_BUILD_OEM_SCRIPT=luckfox-buildroot-oem-pre.sh
export RK_PRE_BUILD_USERDATA_SCRIPT=luckfox-userdata-pre.sh
export RK_POST_OVERLAY="overlay-luckfox-config overlay-luckfox-buildroot-shadow overlay-ido-evb1106-v1"
