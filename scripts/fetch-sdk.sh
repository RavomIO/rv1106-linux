#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_DIR="${ROOT_DIR}/sdk/luckfox-pico"
SDK_REPO="${LUCKFOX_SDK_REPO:-https://github.com/LuckfoxTECH/luckfox-pico.git}"
SDK_SHA="${LUCKFOX_SDK_SHA:-9765a709db7dc0732a53f1665e0c0f0074764ec7}"
SDK_BRANCH="${LUCKFOX_SDK_BRANCH:-}"

mkdir -p "${ROOT_DIR}/sdk"

if [ -d "${SDK_DIR}/.git" ]; then
    echo "[fetch-sdk] SDK already exists at ${SDK_DIR}"
    exit 0
fi

if [ -n "${SDK_BRANCH}" ]; then
    echo "[fetch-sdk] Cloning ${SDK_REPO} (branch ${SDK_BRANCH}) into ${SDK_DIR}..."
    command git clone --depth 1 --branch "${SDK_BRANCH}" "${SDK_REPO}" "${SDK_DIR}"
else
    echo "[fetch-sdk] Fetching ${SDK_REPO} @ ${SDK_SHA} into ${SDK_DIR}..."
    mkdir -p "${SDK_DIR}"
    command git -C "${SDK_DIR}" init
    command git -C "${SDK_DIR}" remote add origin "${SDK_REPO}"
    command git -C "${SDK_DIR}" fetch --depth 1 origin "${SDK_SHA}"
    command git -C "${SDK_DIR}" checkout --detach FETCH_HEAD
fi
