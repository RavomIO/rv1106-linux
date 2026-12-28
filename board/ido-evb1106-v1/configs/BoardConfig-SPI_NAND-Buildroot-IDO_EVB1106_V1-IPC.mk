#!/bin/bash

#################################################
# Board Config: Industio IDO-EVB1106-V1 (SPI NAND)
#################################################
export LF_ORIGIN_BOARD_CONFIG=BoardConfig-SPI_NAND-Buildroot-IDO_EVB1106_V1-IPC.mk
export RK_CHIP=rv1106
export RK_APP_TYPE=RKIPC_RV1106
export RK_BOOTARGS_CMA_SIZE="66M"
export RK_KERNEL_DTS=rv1106-ido-evb1106-v1-spi-nand.dts

#################################################
# BOOT_MEDIUM (SPI NAND 128MB: IDO-EVB1106-V1-D256N128-C)
#################################################
export RK_BOOT_MEDIUM=spi_nand
export RK_UBOOT_DEFCONFIG_FRAGMENT="rk-sfc.config"
export RK_PARTITION_CMD_IN_ENV="256K(env),1M@256K(idblock),1M(uboot),8M(boot),32M(rootfs),56M(oem),8M(userdata)"
export RK_PARTITION_FS_TYPE_CFG=rootfs@IGNORE@ubifs,oem@/oem@ubifs,userdata@/userdata@ubifs
export RK_UBIFS_COMP=lzo

#################################################
# TARGET_ROOTFS
#################################################
export LF_TARGET_ROOTFS=buildroot
export RK_BUILDROOT_DEFCONFIG=ido_evb1106_nand_defconfig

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
export RK_POST_OVERLAY="overlay-luckfox-buildroot-shadow overlay-luckfox-buildroot-nand overlay-ido-evb1106-v1"
