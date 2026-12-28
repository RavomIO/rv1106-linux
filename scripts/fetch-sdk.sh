#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_DIR="${ROOT_DIR}/sdk/luckfox-pico"
SDK_REPO="${LUCKFOX_SDK_REPO:-https://github.com/LuckfoxTECH/luckfox-pico.git}"
SDK_BRANCH="${LUCKFOX_SDK_BRANCH:-main}"

mkdir -p "${ROOT_DIR}/sdk"

if [ -d "${SDK_DIR}/.git" ]; then
    echo "[fetch-sdk] SDK already exists at ${SDK_DIR}"
    exit 0
fi

echo "[fetch-sdk] Cloning ${SDK_REPO} (${SDK_BRANCH}) into ${SDK_DIR}..."
command git clone --depth 1 --branch "${SDK_BRANCH}" "${SDK_REPO}" "${SDK_DIR}"
