#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_DIR="${ROOT_DIR}/sdk/luckfox-pico"
TOOLCHAIN_BIN="${SDK_DIR}/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin"

usage() {
    cat <<EOF
Usage (Native Fedora Build):
  $0 <medium> [target...]

Mediums:
  emmc      Build for IDO-EVB1106-V1 eMMC variant (e.g. 8GB eMMC) [default]
  spi_nand  Build for IDO-EVB1106-V1 SPI NAND variant (e.g. 128MB/256MB NAND)
  sd        Build for IDO-EVB1106-V1 Micro-SD (TF card) boot

Targets (passed to SDK ./build.sh; default: all):
  all, uboot, kernel, rootfs, media, app, driver, firmware, updateimg, clean, info

Examples:
  $0 emmc                # Full build for eMMC on native Fedora
  $0 spi_nand            # Full build for SPI NAND
  $0 sd                  # Full build for TF card
  $0 emmc kernel         # Rebuild kernel + DTB only
  $0 emmc clean          # Clean build outputs
EOF
}

if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    usage
    exit 0
fi

# Ensure SDK exists
if [ ! -d "${SDK_DIR}/project" ]; then
    echo "Error: SDK not found at ${SDK_DIR}. Run ./scripts/fetch-sdk.sh first." >&2
    exit 1
fi

MEDIUM="${1:-emmc}"
if [ $# -gt 0 ]; then
    shift
fi
TARGETS=("$@")
if [ ${#TARGETS[@]} -eq 0 ]; then
    TARGETS=(all)
fi

case "${MEDIUM}" in
    emmc)
        BOARD_CFG="BoardConfig-EMMC-Buildroot-IDO_EVB1106_V1-IPC.mk"
        ;;
    spi_nand|nand)
        MEDIUM="spi_nand"
        BOARD_CFG="BoardConfig-SPI_NAND-Buildroot-IDO_EVB1106_V1-IPC.mk"
        ;;
    sd|sd_card)
        MEDIUM="sd"
        BOARD_CFG="BoardConfig-SD_CARD-Buildroot-IDO_EVB1106_V1-IPC.mk"
        ;;
    *)
        echo "Error: unknown medium '${MEDIUM}'" >&2
        usage
        exit 1
        ;;
esac

# Sync latest board files & Fedora host patches into SDK
"${ROOT_DIR}/scripts/apply-board.sh"

# Link .BoardConfig.mk non-interactively
ln -sf "project/cfg/BoardConfig_IPC/${BOARD_CFG}" "${SDK_DIR}/.BoardConfig.mk"

echo "[build] Native Fedora build"
echo "[build] Target medium: ${MEDIUM} (${BOARD_CFG})"
echo "[build] Build targets: ${TARGETS[*]}"

# Create clean PATH without spaces/host cross-pollination; keep SDK toolchain first
export PATH="${TOOLCHAIN_BIN}:${PATH}"

# Fedora 45 (GCC 16 + CMake 4 + wget2) host compatibility layer
export CMAKE_POLICY_VERSION_MINIMUM=3.5
WRAPPER_DIR="${ROOT_DIR}/board/ido-evb1106-v1/host/wrappers"
if [ -d "${WRAPPER_DIR}" ]; then
    export PATH="${WRAPPER_DIR}:${PATH}"
    export HOSTCC="${WRAPPER_DIR}/gcc"
fi

(
    cd "${SDK_DIR}"
    ./build.sh "${TARGETS[@]}"
)

# Copy resulting images to release/<medium>/ if present
if [ -d "${SDK_DIR}/output/image" ] && [ -n "$(ls -A "${SDK_DIR}/output/image" 2>/dev/null)" ]; then
    OUT_DIR="${ROOT_DIR}/release/${MEDIUM}"
    mkdir -p "${OUT_DIR}"
    rsync -a --delete "${SDK_DIR}/output/image/" "${OUT_DIR}/"
    echo "[build] Images copied to ${OUT_DIR}:"
    ls -lh "${OUT_DIR}"
fi
