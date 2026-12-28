#!/usr/bin/env bash
set -euo pipefail

ADB_BIN="${ADB:-adb}"
ADB_TARGET="${ADB_TARGET:-192.168.6.110:5555}"
REMOTE_DIR="${REMOTE_DIR:-/tmp}"

usage() {
    cat <<EOF
Usage:
  $0 <app_dir> [binary_name] [-- args...]

Build an ARM application with make, push it to the RV1106 target over ADB,
execute it on the board, and propagate the remote exit code.

Arguments:
  app_dir       Path to application directory containing a Makefile
  binary_name   Optional executable name inside app_dir (default: basename of app_dir)
  -- args...    Optional arguments forwarded to the binary on the board

Environment:
  ADB_TARGET    Target ADB address (default: 192.168.6.110:5555)
  REMOTE_DIR    Remote directory on target (default: /tmp)
  ADB           Path to adb executable (default: adb)

Examples:
  $0 apps/board-probe
  $0 apps/board-probe board-probe -- --version
  ADB_TARGET=192.168.6.110:5555 $0 apps/board-probe -- --help
EOF
}

if [ $# -eq 0 ] || [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    usage
    exit 0
fi

APP_DIR="$1"
shift

BINARY_NAME=""
APP_ARGS=()

if [ $# -gt 0 ]; then
    if [ "$1" = "--" ]; then
        shift
        APP_ARGS=("$@")
    else
        BINARY_NAME="$1"
        shift
        if [ $# -gt 0 ]; then
            if [ "$1" = "--" ]; then
                shift
                APP_ARGS=("$@")
            else
                echo "Error: unexpected argument '$1' (use '--' before runtime args)" >&2
                usage >&2
                exit 2
            fi
        fi
    fi
fi

if [ ! -d "${APP_DIR}" ]; then
    echo "Error: app directory not found: ${APP_DIR}" >&2
    exit 1
fi

APP_DIR_ABS="$(cd "${APP_DIR}" && pwd)"
if [ -z "${BINARY_NAME}" ]; then
    BINARY_NAME="$(basename "${APP_DIR_ABS}")"
fi

if ! command -v "${ADB_BIN}" >/dev/null 2>&1; then
    echo "Error: adb not found ('${ADB_BIN}'). Install android-tools or set ADB." >&2
    exit 1
fi

echo "[deploy-run] Building ${APP_DIR}..."
make -C "${APP_DIR_ABS}"

LOCAL_BIN="${APP_DIR_ABS}/${BINARY_NAME}"
if [ ! -f "${LOCAL_BIN}" ]; then
    echo "Error: built binary not found: ${LOCAL_BIN}" >&2
    exit 1
fi

echo "[deploy-run] Connecting to ${ADB_TARGET}..."
"${ADB_BIN}" connect "${ADB_TARGET}"

PING_OUT="$("${ADB_BIN}" -s "${ADB_TARGET}" shell "echo __ADB_OK__" 2>/dev/null | tr -d '\r\n' || true)"
if [ "${PING_OUT}" != "__ADB_OK__" ]; then
    echo "Error: ADB target ${ADB_TARGET} is not reachable." >&2
    exit 1
fi

REMOTE_BIN="${REMOTE_DIR%/}/${BINARY_NAME}"
REMOTE_RC="${REMOTE_DIR%/}/.deploy-run-rc-${BINARY_NAME}-$$"

echo "[deploy-run] Pushing ${LOCAL_BIN} -> ${REMOTE_BIN}..."
"${ADB_BIN}" -s "${ADB_TARGET}" push "${LOCAL_BIN}" "${REMOTE_BIN}"

shell_quote() {
    printf "'%s'" "$(printf '%s' "$1" | sed "s/'/'\\\\''/g")"
}

REMOTE_CMD="$(shell_quote "${REMOTE_BIN}")"
for arg in "${APP_ARGS[@]}"; do
    REMOTE_CMD="${REMOTE_CMD} $(shell_quote "${arg}")"
done

echo "[deploy-run] Running on ${ADB_TARGET}: ${REMOTE_BIN}${APP_ARGS:+ ${APP_ARGS[*]}}"
set +e
"${ADB_BIN}" -s "${ADB_TARGET}" shell \
    "chmod +x $(shell_quote "${REMOTE_BIN}"); rc=\$?; if [ \$rc -eq 0 ]; then ${REMOTE_CMD}; rc=\$?; fi; printf '%d\n' \$rc > $(shell_quote "${REMOTE_RC}")"
ADB_SHELL_RC=$?
set -e

REMOTE_EXIT="$("${ADB_BIN}" -s "${ADB_TARGET}" shell \
    "cat $(shell_quote "${REMOTE_RC}") 2>/dev/null; rm -f $(shell_quote "${REMOTE_RC}")" 2>/dev/null | tr -d '\r\n' || true)"

if [[ "${REMOTE_EXIT}" =~ ^[0-9]+$ ]]; then
    exit "${REMOTE_EXIT}"
fi

if [ "${ADB_SHELL_RC}" -ne 0 ]; then
    exit "${ADB_SHELL_RC}"
fi

echo "Error: failed to read remote exit code from ${ADB_TARGET}" >&2
exit 1
