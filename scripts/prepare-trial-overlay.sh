#!/usr/bin/env bash
# Generate a separate trial-hardened Buildroot overlay staging directory for
# IDO-EVB1106-V1 (128MB SPI NAND) without mutating board/ or sdk/ directly.
#
# Default mode is dry-run. Pass --apply to write the staging directory.
# Never embeds plaintext passwords, weak hashes, or private keys.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
DEFAULT_BASE_SHADOW="${REPO_ROOT}/sdk/luckfox-pico/project/cfg/BoardConfig_IPC/overlay/overlay-luckfox-buildroot-shadow/etc/shadow"

OUT_DIR=""
APPLY=0
FORCE=0
LOCK_ROOT=0
SHADOW_HASH_FILE=""
BASE_SHADOW="${DEFAULT_BASE_SHADOW}"

usage() {
	cat <<'EOF'
Usage: prepare-trial-overlay.sh [options]

Generates a standalone trial-hardened rootfs overlay staging directory for
IDO-EVB1106-V1. Defaults to dry-run mode (prints planned actions only).

Options:
  --out <dir>               Target staging overlay directory (required with --apply).
                            Refuses paths inside board/ or sdk/.
  --apply                   Actually create and populate the staging directory.
  --force                   Allow writing into an existing non-empty --out directory.
  --shadow-hash-file <path> File containing a single pre-hashed root password field
                            ($5$, $6$, or $y$ crypt hash; no colons or whitespace).
  --lock-root               Lock root password login ('!') in staged etc/shadow
                            instead of prompting or reading --shadow-hash-file.
  --base-shadow <path>      Optional base etc/shadow file to preserve non-root entries.
                            Defaults to SDK overlay-luckfox-buildroot-shadow/etc/shadow
                            when present.
  -h, --help                Show this help and exit.

Security notes:
  - Does NOT modify board/ido-evb1106-v1/overlay/ or any BoardConfig-*.mk.
  - S50sshd is gated behind /userdata/.enable_debug_ssh (disabled by default).
  - Never pass plaintext passwords on the command line. Use --shadow-hash-file,
    --lock-root, or interactive stdin prompt when running --apply.
EOF
}

die() {
	printf 'Error: %s\n' "$*" >&2
	exit 1
}

while [[ $# -gt 0 ]]; do
	case "$1" in
		--out)
			[[ $# -ge 2 ]] || die "--out requires a directory argument"
			OUT_DIR="$2"
			shift 2
			;;
		--apply)
			APPLY=1
			shift
			;;
		--force)
			FORCE=1
			shift
			;;
		--lock-root)
			LOCK_ROOT=1
			shift
			;;
		--shadow-hash-file)
			[[ $# -ge 2 ]] || die "--shadow-hash-file requires a file path"
			SHADOW_HASH_FILE="$2"
			shift 2
			;;
		--base-shadow)
			[[ $# -ge 2 ]] || die "--base-shadow requires a file path"
			BASE_SHADOW="$2"
			shift 2
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			die "Unknown option: $1 (try --help)"
			;;
	esac
done

if [[ -n "${SHADOW_HASH_FILE}" && "${LOCK_ROOT}" -eq 1 ]]; then
	die "Cannot combine --shadow-hash-file and --lock-root"
fi

if [[ -z "${OUT_DIR}" ]]; then
	if [[ "${APPLY}" -eq 1 ]]; then
		die "--out <dir> is required with --apply"
	fi
	OUT_DIR="<unset: pass --out <dir>>"
fi

check_safe_out_dir() {
	local target="$1"
	local resolved board_dir sdk_dir
	resolved="$(realpath -m -- "${target}")"
	board_dir="$(realpath -m -- "${REPO_ROOT}/board")"
	sdk_dir="$(realpath -m -- "${REPO_ROOT}/sdk")"

	if [[ "${resolved}" == "/" || "${resolved}" == "${REPO_ROOT}" ]]; then
		die "Refusing unsafe --out path: ${resolved}"
	fi
	if [[ "${resolved}" == "${board_dir}" || "${resolved}" == "${board_dir}/"* ]]; then
		die "Refusing to write inside board/: ${resolved}"
	fi
	if [[ "${resolved}" == "${sdk_dir}" || "${resolved}" == "${sdk_dir}/"* ]]; then
		die "Refusing to write inside sdk/: ${resolved}"
	fi
	if [[ -e "${resolved}" && ! -d "${resolved}" ]]; then
		die "--out exists and is not a directory: ${resolved}"
	fi
	if [[ -d "${resolved}" && -n "$(ls -A -- "${resolved}")" && "${FORCE}" -ne 1 ]]; then
		die "--out directory is not empty: ${resolved} (pass --force to overwrite)"
	fi
}

validate_shadow_hash() {
	local hash="$1"
	[[ -n "${hash}" ]] || die "Shadow hash is empty"
	[[ "${hash}" != *:* ]] || die "Shadow hash must not contain ':'"
	[[ "${hash}" != *[[:space:]]* ]] || die "Shadow hash must not contain whitespace"
	# shellcheck disable=SC2016
	case "${hash}" in
		'$5$'*|'$6$'*|'$y$'*)
			;;
		*)
			die "Unsupported or weak hash format (expected \$5\$, \$6\$, or \$y\$ crypt hash)"
			;;
	esac
	if [[ "${#hash}" -lt 20 ]]; then
		die "Shadow hash looks unexpectedly short"
	fi
}

read_shadow_hash_file() {
	local file="$1"
	[[ -f "${file}" ]] || die "Shadow hash file not found: ${file}"
	local perms
	perms="$(stat -c '%a' -- "${file}" 2>/dev/null || true)"
	if [[ -n "${perms}" ]]; then
		local group_other="${perms: -2}"
		if [[ "${group_other}" != "00" ]]; then
			printf 'Warning: %s has mode %s; recommend chmod 0600\n' "${file}" "${perms}" >&2
		fi
	fi
	local line_count
	line_count="$(wc -l < "${file}" | tr -d '[:space:]')"
	# Allow 0 (no trailing newline) or 1 line only.
	if [[ "${line_count}" -gt 1 ]]; then
		die "Shadow hash file must contain a single line: ${file}"
	fi
	local raw
	raw="$(tr -d '\r\n' < "${file}")"
	validate_shadow_hash "${raw}"
	printf '%s' "${raw}"
}

prompt_root_hash() {
	command -v openssl >/dev/null 2>&1 || die "openssl is required for interactive password hashing (or pass --shadow-hash-file / --lock-root)"
	local p1 p2
	printf 'Enter trial root password (input hidden): ' >&2
	IFS= read -r -s p1
	printf '\nConfirm trial root password (input hidden): ' >&2
	IFS= read -r -s p2
	printf '\n' >&2
	[[ -n "${p1}" ]] || die "Empty password is not allowed"
	[[ "${p1}" == "${p2}" ]] || die "Passwords do not match"
	if [[ "${p1}" == "luckfox" ]]; then
		die "Refusing default upstream password 'luckfox' for trial overlay"
	fi
	local generated
	generated="$(printf '%s' "${p1}" | openssl passwd -6 -stdin)"
	unset p1 p2
	validate_shadow_hash "${generated}"
	printf '%s' "${generated}"
}

resolve_root_shadow_field() {
	if [[ -n "${SHADOW_HASH_FILE}" ]]; then
		read_shadow_hash_file "${SHADOW_HASH_FILE}"
	elif [[ "${LOCK_ROOT}" -eq 1 ]]; then
		printf '!'
	elif [[ -t 0 ]]; then
		prompt_root_hash
	else
		die "Non-interactive run requires --shadow-hash-file <path> or --lock-root"
	fi
}

render_s45_ro_mount_check() {
	cat <<'EOF'
#!/bin/sh
# Trial hardening helper: verify rootfs mount state and prepare writable
# /userdata config directories without risking writes into read-only rootfs.

USERDATA_MNT="/userdata"
CONFIG_DIR="${USERDATA_MNT}/config"
DEBUG_SSH_FLAG="${USERDATA_MNT}/.enable_debug_ssh"

is_mount_rw() {
	awk -v mnt="$1" '$2 == mnt { print $4 }' /proc/mounts 2>/dev/null \
		| head -n 1 | grep -qw "rw"
}

is_mounted() {
	awk -v mnt="$1" '$2 == mnt { found=1 } END { exit !found }' /proc/mounts 2>/dev/null
}

start() {
	if is_mount_rw "/"; then
		echo "[S45ro_mount_check] INFO: / is mounted rw (expected ro on SquashFS trial builds)"
	else
		echo "[S45ro_mount_check] OK: / is mounted read-only"
	fi

	if ! is_mounted "${USERDATA_MNT}"; then
		echo "[S45ro_mount_check] WARN: ${USERDATA_MNT} is not mounted; skipping config directory setup" >&2
		return 0
	fi

	if ! is_mount_rw "${USERDATA_MNT}"; then
		echo "[S45ro_mount_check] WARN: ${USERDATA_MNT} is mounted read-only; writable config unavailable" >&2
		return 0
	fi

	# Keep writable state isolated under /userdata/config/.
	# Stub dirs for future trial services (Wi-Fi credentials, BLE bonding, SSH debug keys):
	mkdir -p "${CONFIG_DIR}/wifi" "${CONFIG_DIR}/pairing" "${CONFIG_DIR}/ssh" 2>/dev/null || true
	chmod 0700 "${CONFIG_DIR}/wifi" "${CONFIG_DIR}/pairing" "${CONFIG_DIR}/ssh" 2>/dev/null || true

	if [ -f "${DEBUG_SSH_FLAG}" ]; then
		echo "[S45ro_mount_check] NOTICE: ${DEBUG_SSH_FLAG} present; S50sshd debug opt-in enabled"
	fi
}

stop() {
	:
}

case "$1" in
	start)   start ;;
	stop)    stop ;;
	restart|reload) stop; start ;;
	*)
		echo "Usage: $0 {start|stop|restart}"
		exit 1
		;;
esac

exit 0
EOF
}

render_s50_sshd() {
	cat <<'EOF'
#!/bin/sh
# Trial-hardened OpenSSH daemon wrapper for IDO-EVB1106-V1.
# Disabled by default; opt in via serial console by creating:
#   touch /userdata/.enable_debug_ssh && /etc/init.d/S50sshd start
[ -f /usr/bin/ssh-keygen ] || exit 0

DEBUG_FLAG="/userdata/.enable_debug_ssh"
PERSIST_KEY_DIR="/userdata/config/ssh"

umask 077

start() {
	if [ ! -f "${DEBUG_FLAG}" ]; then
		echo "sshd disabled (trial hardening: create ${DEBUG_FLAG} to enable debug SSH)"
		return 0
	fi

	mkdir -p /var/empty /var/lock
	chown root:root /var/empty/

	if [ -w /etc/ssh ] 2>/dev/null; then
		/usr/bin/ssh-keygen -A
		printf "Starting sshd: "
		/usr/sbin/sshd
	elif mkdir -p "${PERSIST_KEY_DIR}" 2>/dev/null && [ -w "${PERSIST_KEY_DIR}" ]; then
		# Read-only rootfs path: keep generated host keys on writable /userdata.
		for ktype in rsa ecdsa ed25519; do
			kpath="${PERSIST_KEY_DIR}/ssh_host_${ktype}_key"
			[ -f "${kpath}" ] || /usr/bin/ssh-keygen -q -t "${ktype}" -N "" -f "${kpath}"
		done
		printf "Starting sshd (ro rootfs keys in %s): " "${PERSIST_KEY_DIR}"
		/usr/sbin/sshd \
			-h "${PERSIST_KEY_DIR}/ssh_host_rsa_key" \
			-h "${PERSIST_KEY_DIR}/ssh_host_ecdsa_key" \
			-h "${PERSIST_KEY_DIR}/ssh_host_ed25519_key"
	else
		echo "sshd skipped: neither /etc/ssh nor ${PERSIST_KEY_DIR} is writable" >&2
		return 0
	fi

	touch /var/lock/sshd
	echo "OK"
}

stop() {
	printf "Stopping sshd: "
	killall sshd 2>/dev/null || true
	rm -f /var/lock/sshd
	echo "OK"
}

restart() {
	stop
	start
}

case "$1" in
	start)   start ;;
	stop)    stop ;;
	restart|reload) restart ;;
	*)
		echo "Usage: $0 {start|stop|restart}"
		exit 1
		;;
esac

exit $?
EOF
}

render_manifest() {
	local root_mode="$1"
	cat <<EOF
IDO-EVB1106-V1 Trial-Hardened Overlay Staging Directory
=======================================================

Generated by: scripts/prepare-trial-overlay.sh
Do NOT copy these files over board/ido-evb1106-v1/overlay/ for normal dev builds
(it would lock out default development SSH access on kunrv).

Included files:
  etc/init.d/S45ro_mount_check  (0755) - Checks / ro/rw state and prepares /userdata/config/*
  etc/init.d/S50sshd            (0755) - Disables sshd unless /userdata/.enable_debug_ssh exists
  etc/shadow                    (0600) - Root password mode: ${root_mode}

Usage in a separate trial BoardConfig (outside default dev BoardConfig):
  Append this staging directory AFTER overlay-ido-evb1106-v1 in RK_POST_OVERLAY
  (or point BR2_ROOTFS_OVERLAY to it in a trial build script).

Debug SSH opt-in on a physical board (via UART2_M1 serial console):
  touch /userdata/.enable_debug_ssh
  /etc/init.d/S50sshd start

To disable again:
  /etc/init.d/S50sshd stop
  rm -f /userdata/.enable_debug_ssh
EOF
}

write_shadow_file() {
	local dst="$1"
	local root_field="$2"
	local tmp_file
	tmp_file="$(mktemp)"
	trap 'rm -f "${tmp_file}"' RETURN

	if [[ -f "${BASE_SHADOW}" ]]; then
		awk -F: -v OFS=: -v rhash="${root_field}" '
			$1 == "root" { $2 = rhash; found = 1; print; next }
			{ print }
			END { if (!found) print "root:" rhash ":19664::::::" }
		' "${BASE_SHADOW}" > "${tmp_file}"
	else
		cat > "${tmp_file}" <<EOF
root:${root_field}:19664::::::
daemon:*:19664::::::
bin:*:19664::::::
sys:*:19664::::::
sync:*:19664::::::
mail:*:19664::::::
www-data:*:19664::::::
operator:*:19664::::::
nobody:*:19664::::::
EOF
	fi

	install -m 0600 -- "${tmp_file}" "${dst}"
}

shadow_mode_desc() {
	if [[ -n "${SHADOW_HASH_FILE}" ]]; then
		printf 'hash from --shadow-hash-file (%s)' "${SHADOW_HASH_FILE}"
	elif [[ "${LOCK_ROOT}" -eq 1 ]]; then
		printf 'locked (!)'
	elif [[ -t 0 ]]; then
		printf 'interactive runtime prompt (openssl passwd -6)'
	else
		printf 'UNSET (non-interactive --apply requires --shadow-hash-file or --lock-root)'
	fi
}

if [[ "${APPLY}" -ne 1 ]]; then
	printf '[DRY-RUN] prepare-trial-overlay.sh (no files written; pass --apply to generate)\n'
	printf '  Target dir: %s\n' "${OUT_DIR}"
	if [[ -f "${BASE_SHADOW}" ]]; then
		printf '  Base shadow: %s\n' "${BASE_SHADOW}"
	else
		printf '  Base shadow: <minimal built-in system account list; SDK shadow not found>\n'
	fi
	printf '  Planned files:\n'
	printf '    - etc/init.d/S45ro_mount_check (0755): verify / mount mode, init /userdata/config/*\n'
	printf '    - etc/init.d/S50sshd           (0755): gate sshd on /userdata/.enable_debug_ssh\n'
	printf '    - etc/shadow                   (0600): root=%s\n' "$(shadow_mode_desc)"
	printf '    - README.trial-overlay.txt     (0644): staging overlay usage & opt-in notes\n'
	if [[ "${OUT_DIR}" != "<unset: pass --out <dir>>" ]]; then
		check_safe_out_dir "${OUT_DIR}"
	fi
	if [[ -n "${SHADOW_HASH_FILE}" ]]; then
		read_shadow_hash_file "${SHADOW_HASH_FILE}" >/dev/null
		printf '  Validated --shadow-hash-file format OK.\n'
	fi
	exit 0
fi

check_safe_out_dir "${OUT_DIR}"
ROOT_FIELD="$(resolve_root_shadow_field)"
ROOT_MODE="$(shadow_mode_desc)"

mkdir -p -- "${OUT_DIR}" "${OUT_DIR}/etc" "${OUT_DIR}/etc/init.d"
chmod 0755 -- "${OUT_DIR}" "${OUT_DIR}/etc" "${OUT_DIR}/etc/init.d"

render_s45_ro_mount_check > "${OUT_DIR}/etc/init.d/S45ro_mount_check"
chmod 0755 -- "${OUT_DIR}/etc/init.d/S45ro_mount_check"

render_s50_sshd > "${OUT_DIR}/etc/init.d/S50sshd"
chmod 0755 -- "${OUT_DIR}/etc/init.d/S50sshd"

(
	umask 077
	write_shadow_file "${OUT_DIR}/etc/shadow" "${ROOT_FIELD}"
)
unset ROOT_FIELD

render_manifest "${ROOT_MODE}" > "${OUT_DIR}/README.trial-overlay.txt"
chmod 0644 -- "${OUT_DIR}/README.trial-overlay.txt"

sh -n "${OUT_DIR}/etc/init.d/S45ro_mount_check"
sh -n "${OUT_DIR}/etc/init.d/S50sshd"

printf 'Generated trial overlay staging directory: %s\n' "${OUT_DIR}"
printf '  - %s/etc/init.d/S45ro_mount_check (0755)\n' "${OUT_DIR}"
printf '  - %s/etc/init.d/S50sshd (0755)\n' "${OUT_DIR}"
printf '  - %s/etc/shadow (0600, root=%s)\n' "${OUT_DIR}" "${ROOT_MODE}"
printf '  - %s/README.trial-overlay.txt (0644)\n' "${OUT_DIR}"
