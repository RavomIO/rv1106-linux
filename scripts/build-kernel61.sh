#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_DIR="${ROOT_DIR}/sdk/luckfox-pico"
KERNEL_DIR="${ROOT_DIR}/sdk/kernel-6.1"
OUT_DIR="${ROOT_DIR}/sdk/objs_kernel-6.1"
BOARD_DIR="${ROOT_DIR}/board/ido-evb1106-v1"
CROSS_COMPILE="${SDK_DIR}/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-"
WRAPPER_DIR="${BOARD_DIR}/host/wrappers"

usage() {
    cat <<EOF
Usage:
  $0 [configure|build|rknpu|modules_install|bootimg|all]

Targets (isolated from sdk/luckfox-pico 5.10 build):
  configure        Sync DTS/config fragment and merge rv1106 6.1 defconfigs
  build            Build zImage, all three DTBs, and kernel modules (default: all)
  rknpu            Refresh modules and stage rknpu.ko without rebuilding boot.img
  modules_install  Install modules into sdk/objs_kernel-6.1/modules_out
  bootimg          Package isolated SPI NAND FIT boot.img into release/spi_nand-k61/
  all              configure + build + bootimg
EOF
}

ACTION="${1:-all}"
case "${ACTION}" in
    -h|--help)
        usage
        exit 0
        ;;
    configure|build|rknpu|modules_install|bootimg|all)
        ;;
    *)
        echo "Error: unknown action '${ACTION}'" >&2
        usage
        exit 1
        ;;
esac

KERNEL61_SHA="${KERNEL61_SHA:-77168c8d5ab82399f65a80e9f807b50ba37cf483}"
if [ ! -d "${KERNEL_DIR}" ]; then
    echo "Error: ${KERNEL_DIR} not found." >&2
    echo "Fetch verified commit (${KERNEL61_SHA}, Linux 6.1.172) with:" >&2
    echo "  mkdir -p sdk/kernel-6.1 && git -C sdk/kernel-6.1 init && git -C sdk/kernel-6.1 remote add origin https://github.com/rockchip-linux/kernel.git && git -C sdk/kernel-6.1 fetch --depth 1 origin ${KERNEL61_SHA} && git -C sdk/kernel-6.1 checkout --detach FETCH_HEAD" >&2
    exit 1
fi

if [ ! -x "${CROSS_COMPILE}gcc" ]; then
    echo "Error: toolchain not found at ${CROSS_COMPILE}gcc" >&2
    exit 1
fi

apply_kernel61_patches() {
    local file
    for file in "${BOARD_DIR}/patches/kernel61/"*.patch; do
        [ -f "$file" ] || continue
        if git -C "$KERNEL_DIR" apply --reverse --check "$file" 2>/dev/null; then
            continue
        fi
        echo "[build-kernel61] Applying ${file##*/}"
        git -C "$KERNEL_DIR" apply --check "$file"
        git -C "$KERNEL_DIR" apply "$file"
    done
}

stage_rknpu() {
    local dest="$ROOT_DIR/release/spi_nand-k61"
    mkdir -p "$dest"
    "${CROSS_COMPILE}strip" --strip-debug -o "$dest/rknpu.ko" "$OUT_DIR/drivers/rknpu/rknpu.ko"
    ls -lh "$dest/rknpu.ko"
}

sync_board_files() {
    cp -av "${BOARD_DIR}/dts/"*.dts* "${KERNEL_DIR}/arch/arm/boot/dts/"
    cp -av "${BOARD_DIR}/kernel/"*.config "${KERNEL_DIR}/arch/arm/configs/"
}

make_k() {
    ARCH=arm CROSS_COMPILE="${CROSS_COMPILE}" HOSTCC="${WRAPPER_DIR}/gcc" \
        make O="${OUT_DIR}" -C "${KERNEL_DIR}" "$@"
}

case "$ACTION" in
    configure|build|rknpu|all) apply_kernel61_patches ;;
esac

if [ "$ACTION" = rknpu ]; then
    if [ ! -s "$OUT_DIR/Module.symvers" ] || ! grep -qx 'CONFIG_ROCKCHIP_RKNPU=m' "$OUT_DIR/.config"; then
        echo "Prepare the matching kernel with ./scripts/build-kernel61.sh all first." >&2
        exit 1
    fi
    # A single .ko target truncates Module.symvers for the other board modules.
    make_k -j"$(nproc)" modules
    stage_rknpu
fi

if [ "${ACTION}" = "configure" ] || [ "${ACTION}" = "all" ]; then
    sync_board_files
    mkdir -p "${OUT_DIR}"
    make_k rv1106_defconfig rv1106-evb.config rv1106-nand.config rv1106-ido-evb1106.config rv1106-ido-evb1106-k61.config
fi

if [ "${ACTION}" = "build" ] || [ "${ACTION}" = "all" ]; then
    make_k -j"$(nproc)" \
        zImage modules \
        rv1106-ido-evb1106-v1-spi-nand.dtb \
        rv1106-ido-evb1106-v1-emmc.dtb \
        rv1106-ido-evb1106-v1-sd.dtb
    stage_rknpu
    echo "[build-kernel61] Artifacts:"
    ls -lh "${OUT_DIR}/arch/arm/boot/zImage" \
           "${OUT_DIR}/arch/arm/boot/dts/"rv1106-ido-evb1106-v1-*.dtb
fi

if [ "${ACTION}" = "modules_install" ]; then
    MOD_OUT="${OUT_DIR}/modules_out"
    rm -rf "${MOD_OUT}"
    mkdir -p "${MOD_OUT}"
    make_k INSTALL_MOD_PATH="${MOD_OUT}" INSTALL_MOD_STRIP=1 modules_install
    echo "[build-kernel61] Modules installed to ${MOD_OUT}"
fi

if [ "${ACTION}" = "bootimg" ] || [ "${ACTION}" = "all" ]; then
    MKIMAGE="${SDK_DIR}/sysdrv/out/bin/pc/mkimage"
    RES_TOOL="${OUT_DIR}/scripts/resource_tool"
    ITS_SRC="${SDK_DIR}/sysdrv/source/objs_kernel/out/boot.its"
    ZIMAGE="${OUT_DIR}/arch/arm/boot/zImage"
    DTB="${OUT_DIR}/arch/arm/boot/dts/rv1106-ido-evb1106-v1-spi-nand.dtb"
    STAGE_DIR="${OUT_DIR}/bootimg_stage"
    REL_DIR="${ROOT_DIR}/release/spi_nand-k61"

    for f in "${MKIMAGE}" "${RES_TOOL}" "${ITS_SRC}" "${ZIMAGE}" "${DTB}"; do
        if [ ! -e "${f}" ]; then
            echo "Error: missing required input ${f}" >&2
            exit 1
        fi
    done

    rm -rf "${STAGE_DIR}"
    mkdir -p "${STAGE_DIR}" "${REL_DIR}"
    cp -f "${ITS_SRC}" "${STAGE_DIR}/boot.its"
    cp -f "${ZIMAGE}" "${STAGE_DIR}/kernel"
    cp -f "${DTB}" "${STAGE_DIR}/fdt"
    "${RES_TOOL}" --pack --root="${KERNEL_DIR}" --image="${STAGE_DIR}/resource" "${DTB}"
    (
        cd "${STAGE_DIR}"
        "${MKIMAGE}" -f boot.its -E -p 0x800 "${REL_DIR}/boot.img"
    )
    echo "[build-kernel61] Packaged ${REL_DIR}/boot.img:"
    ls -lh "${REL_DIR}/boot.img"
fi
