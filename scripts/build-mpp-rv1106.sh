#!/usr/bin/env bash
# Cross-compile open-source rockchip-linux/mpp for RV1106 (ARM uClibc, /dev/mpp_service + CMA)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MPP_DIR="${ROOT_DIR}/sdk/mpp"
MPP_REPO="${MPP_REPO:-https://github.com/rockchip-linux/mpp.git}"
MPP_SHA="${MPP_SHA:-9b56348cc61393c84662e6d6dd78feae67773a36}"
BUILD_DIR="${MPP_DIR}/build_rv1106"
PATCH="${ROOT_DIR}/board/ido-evb1106-v1/patches/mpp/0001-mpp-rv1106-vepu540c-cma.patch"
TOOLCHAIN="${ROOT_DIR}/sdk/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-"
OUT_DIR="${ROOT_DIR}/release/mpp-rv1106-k61"

if [ ! -d "${MPP_DIR}" ]; then
    echo "Fetching ${MPP_REPO} @ ${MPP_SHA} into ${MPP_DIR}..."
    mkdir -p "${MPP_DIR}"
    git -C "${MPP_DIR}" init
    git -C "${MPP_DIR}" remote add origin "${MPP_REPO}"
    git -C "${MPP_DIR}" fetch --depth 1 origin "${MPP_SHA}"
    git -C "${MPP_DIR}" checkout --detach FETCH_HEAD
fi

if ! /usr/bin/git -C "${MPP_DIR}" apply --reverse --check "${PATCH}" 2>/dev/null; then
    echo "[build-mpp] Applying $(basename "${PATCH}")"
    /usr/bin/git -C "${MPP_DIR}" apply --check "${PATCH}"
    /usr/bin/git -C "${MPP_DIR}" apply "${PATCH}"
fi

mkdir -p "${BUILD_DIR}" "${OUT_DIR}"
cd "${BUILD_DIR}"
CMAKE_POLICY_VERSION_MINIMUM=3.5 cmake \
    -DCMAKE_TOOLCHAIN_FILE=../build/linux/arm/arm.linux.cross.cmake \
    -DTOOLCHAIN="${TOOLCHAIN}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TEST=ON \
    ..
make -j"$(nproc)" rockchip_mpp mpi_enc_test

"${TOOLCHAIN}strip" --strip-all -o "${OUT_DIR}/librockchip_mpp.so.0" mpp/librockchip_mpp.so.0
"${TOOLCHAIN}strip" --strip-all -o "${OUT_DIR}/mpi_enc_test" test/mpi_enc_test
ln -sf librockchip_mpp.so.0 "${OUT_DIR}/librockchip_mpp.so.1"
ln -sf librockchip_mpp.so.1 "${OUT_DIR}/librockchip_mpp.so"

ls -lh "${OUT_DIR}/"
