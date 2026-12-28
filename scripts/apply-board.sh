#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BOARD_DIR="${ROOT_DIR}/board/ido-evb1106-v1"
SDK_DIR="${ROOT_DIR}/sdk/luckfox-pico"

if [ ! -d "${SDK_DIR}/sysdrv" ]; then
    echo "Error: SDK not found at ${SDK_DIR}. Run ./scripts/fetch-sdk.sh first." >&2
    exit 1
fi

echo "[apply-board] Installing IDO-EVB1106-V1 board files & Fedora host adapters into sdk/luckfox-pico..."

# 1. Cross-distro (Fedora-native) dependency check list
cp -av "${BOARD_DIR}/host/build-depend-tools.txt" "${SDK_DIR}/project/scripts/build-depend-tools.txt"

# 2. Apply Fedora host compatibility patches (idempotent)
if [ -d "${BOARD_DIR}/patches" ]; then
    for patch_file in "${BOARD_DIR}/patches/"*.patch; do
        [ -e "${patch_file}" ] || continue
        if patch -d "${SDK_DIR}" -p1 --dry-run -N -s < "${patch_file}" >/dev/null 2>&1; then
            echo "[apply-board] Applying patch: $(basename "${patch_file}")"
            patch -d "${SDK_DIR}" -p1 -N < "${patch_file}"
        elif patch -d "${SDK_DIR}" -p1 --dry-run -R -s < "${patch_file}" >/dev/null 2>&1; then
            echo "[apply-board] Patch already applied: $(basename "${patch_file}")"
        else
            echo "Error: patch $(basename "${patch_file}") failed to apply cleanly!" >&2
            exit 1
        fi
    done
fi

# 3. Kernel DTS/DTSI
cp -av "${BOARD_DIR}/dts/"*.dts* "${SDK_DIR}/sysdrv/source/kernel/arch/arm/boot/dts/"

# 4. Kernel defconfig fragment
cp -av "${BOARD_DIR}/kernel/"*.config "${SDK_DIR}/sysdrv/source/kernel/arch/arm/configs/"

# 5. Buildroot defconfigs
if compgen -G "${BOARD_DIR}/buildroot/*_defconfig" >/dev/null; then
    cp -av "${BOARD_DIR}/buildroot/"*_defconfig "${SDK_DIR}/sysdrv/tools/board/buildroot/"
    if [ -d "${SDK_DIR}/sysdrv/source/buildroot/buildroot-2023.02.6/configs" ]; then
        cp -av "${BOARD_DIR}/buildroot/"*_defconfig "${SDK_DIR}/sysdrv/source/buildroot/buildroot-2023.02.6/configs/"
    fi
fi

# 6. BoardConfigs
cp -av "${BOARD_DIR}/configs/"BoardConfig-*.mk "${SDK_DIR}/project/cfg/BoardConfig_IPC/"

# 7. Rootfs overlay
mkdir -p "${SDK_DIR}/project/cfg/BoardConfig_IPC/overlay"
rm -rf "${SDK_DIR}/project/cfg/BoardConfig_IPC/overlay/overlay-ido-evb1106-v1"
cp -a "${BOARD_DIR}/overlay/overlay-ido-evb1106-v1" "${SDK_DIR}/project/cfg/BoardConfig_IPC/overlay/"
chmod +x "${SDK_DIR}/project/cfg/BoardConfig_IPC/overlay/overlay-ido-evb1106-v1/etc/init.d/"* 2>/dev/null || true

echo "[apply-board] Done."
