#!/usr/bin/env python3
"""Deploy Linux 6.1 kernel modules, helpers, RKNN 2.3.2 runtime, and init scripts to IDO-EVB1106-V1.

Preserves factory Linux 5.10 paths, verifies module vermagic and shell syntax before
atomic installation, writes backups to output/k61-backups/, and avoids putting large
binaries on the nearly full /oem partition.
"""
import argparse
from datetime import datetime
from pathlib import Path
import re
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MOD_OUT = ROOT / "sdk/objs_kernel-6.1/modules_out/lib/modules"
WS73_OUT = ROOT / "sdk/ws73v100-wifi/output/bin"
RKNN_232 = ROOT / "sdk/rknn-2.3.2/librknnmrt.so"
OVERLAY = ROOT / "board/ido-evb1106-v1/overlay/overlay-ido-evb1106-v1"
LOADER = "/oem/usr/ko/insmod_ko.sh"
WIFI_INIT = "/etc/init.d/S60wifi_init"
MIC_INIT = "/etc/init.d/S60micinit"
RTC_INIT = "/etc/init.d/S99rtcinit"
V4L_ID_DST = "/lib/udev/v4l_id"
SNTP_DST = "/usr/sbin/sntp-sync"
ACODEC_DST = "/usr/sbin/acodec-init"
ROBOT_CHK_DST = "/usr/bin/robot-check"
RKNN_CHK_DST = "/usr/bin/rknn-check"
RKNN_LIB_DST = "/opt/rknn-2.3.2/lib/librknnmrt.so"
RKNN_ENV_DST = "/etc/profile.d/rknn232.sh"

RKNN_ENV_SCRIPT = """# Isolated RKNN Runtime 2.3.2 location (does not replace factory /oem/usr/lib/librknnmrt.so)
export RKNN_RUNTIME_DIR=/opt/rknn-2.3.2/lib
"""

K61_BLOCK_BEGIN = "# BEGIN IDO-K61-MANAGED\n"
K61_BLOCK_END = "# END IDO-K61-MANAGED\n"
K61_LOADER_BLOCK = (
    K61_BLOCK_BEGIN
    + """_krel=$(cat /proc/sys/kernel/osrelease 2>/dev/null)
case "$_krel" in
	6.1.*)
		_kdir="/lib/modules/$_krel"
		__insmod "$_kdir/rk_dvbm.ko"
		__insmod "$_kdir/phy-rockchip-csi2-dphy-hw.ko"
		__insmod "$_kdir/phy-rockchip-csi2-dphy.ko"
		__insmod "$_kdir/video_rkcif.ko"
		__insmod "$_kdir/video_rkisp.ko"
		if grep -qa "sony,imx415" /proc/device-tree/i2c*/imx415*/compatible 2>/dev/null; then
			__insmod "$_kdir/imx415.ko"
		fi
		if grep -qa "galaxycore,gc2093" /proc/device-tree/i2c*/gc2093*/compatible 2>/dev/null; then
			__insmod "$_kdir/gc2093.ko"
		fi
		for _s in imx415 gc2093; do
			if lsmod | grep -w "$_s" | awk '{print $3}' | grep -qw 0; then
				rmmod "$_s"
			fi
		done
		[ -e /sys/module/video_rkcif/parameters/clr_unready_dev ] && echo 1 > /sys/module/video_rkcif/parameters/clr_unready_dev
		[ -e /sys/module/video_rkisp/parameters/clr_unready_dev ] && echo 1 > /sys/module/video_rkisp/parameters/clr_unready_dev
		__insmod "$_kdir/rga3.ko"
		__insmod "$_kdir/rk_vcodec.ko"
		__insmod "$_kdir/rknpu.ko"
		__insmod "$_kdir/rve.ko"
		# 5.10-only mpp_vcodec.ko and rockit.ko are intentionally skipped on 6.1.
		# WS73V100 wireless modules are managed by /etc/init.d/S60wifi_init by USB role.
		udevadm control --start-exec-queue
		exit 0
		;;
esac
"""
    + K61_BLOCK_END
)

FACTORY_WIFI_INIT = """#!/bin/sh
case $1 in
        start)
                insmod /oem/usr/ko/plat_soc.ko
                insmod /oem/usr/ko/wifi_soc.ko
                insmod /oem/usr/ko/ble_soc.ko
                insmod /oem/usr/ko/sle_soc.ko
                ;;
        stop)
                ifconfig wlan0 down
                ;;
        *)
                exit 1
                ;;
esac
"""


def find_module_sources(release: str) -> dict[str, Path]:
    base = MOD_OUT / release / "kernel"
    mapping = {
        "rk_dvbm.ko": base / "drivers/video/rockchip/dvbm/rk_dvbm.ko",
        "phy-rockchip-csi2-dphy-hw.ko": base / "drivers/phy/rockchip/phy-rockchip-csi2-dphy-hw.ko",
        "phy-rockchip-csi2-dphy.ko": base / "drivers/phy/rockchip/phy-rockchip-csi2-dphy.ko",
        "video_rkcif.ko": base / "drivers/media/platform/rockchip/cif/video_rkcif.ko",
        "video_rkisp.ko": base / "drivers/media/platform/rockchip/isp/video_rkisp.ko",
        "imx415.ko": base / "drivers/media/i2c/imx415.ko",
        "gc2093.ko": base / "drivers/media/i2c/gc2093.ko",
        "rga3.ko": base / "drivers/video/rockchip/rga3/rga3.ko",
        "rk_vcodec.ko": base / "drivers/video/rockchip/mpp/rk_vcodec.ko",
        "rve.ko": base / "drivers/video/rockchip/rve/rve.ko",
        "rknpu.ko": ROOT / "release/spi_nand-k61/rknpu.ko",
        "cfg80211.ko": base / "net/wireless/cfg80211.ko",
        "ws73v100_plat.ko": WS73_OUT / "ws73v100_plat.ko",
        "ws73v100.ko": WS73_OUT / "ws73v100.ko",
        "ble_soc.ko": WS73_OUT / "ble_soc.ko",
        "sle_soc.ko": WS73_OUT / "sle_soc.ko",
    }
    for name, src in mapping.items():
        if not src.is_file():
            raise SystemExit(f"Missing required 6.1 module: {src} ({name})")
    return mapping


def extract_vermagic(blob: bytes) -> str:
    m = re.search(rb"vermagic=([^\0]+)", blob)
    return m.group(1).decode("ascii", errors="replace").strip() if m else ""


def update_loader(current: str, restore: bool) -> str:
    pattern = re.compile(
        re.escape(K61_BLOCK_BEGIN) + r".*?" + re.escape(K61_BLOCK_END),
        re.DOTALL,
    )
    cleaned = pattern.sub("", current)
    if restore:
        return cleaned
    anchor = "__insmod rk_dvbm.ko\n"
    if cleaned.count(anchor) != 1:
        raise SystemExit("Unexpected /oem/usr/ko/insmod_ko.sh layout (missing unique __insmod rk_dvbm.ko).")
    return cleaned.replace(anchor, K61_LOADER_BLOCK + anchor, 1)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", help="Target SSH alias, e.g. kunrv")
    parser.add_argument("--dry-run", action="store_true", help="Show planned changes without writing")
    parser.add_argument("--restore", action="store_true", help="Restore OEM loader and factory S60wifi_init")
    parser.add_argument(
        "--clean-staging",
        action="store_true",
        help="Remove duplicate /root/ko-k61 staging directory after verifying /lib/modules/<release>/",
    )
    args = parser.parse_args()

    def remote(cmd: str, data: bytes | None = None) -> bytes:
        res = subprocess.run(
            ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", "--", args.host, cmd],
            input=data if data is not None else b"",
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        if res.returncode != 0:
            raise RuntimeError(
                f"Remote command failed (rc={res.returncode}): {cmd}\n{res.stderr.decode(errors='replace')}"
            )
        return res.stdout

    def read_remote(path: str) -> bytes:
        q = shlex.quote(path)
        return remote(f"if test -f {q}; then cat {q}; fi")

    release = remote("cat /proc/sys/kernel/osrelease").decode().strip()
    compatible = remote("cat /proc/device-tree/compatible")
    if b"industio,ido-evb1106-v1" not in compatible:
        raise SystemExit("Target board is not industio,ido-evb1106-v1")
    if not re.fullmatch(r"6\.1\.\d+[-.a-zA-Z0-9_]*", release):
        raise SystemExit(f"Expected Linux 6.1.x target kernel, got {release!r}")

    changes: list[tuple[str, bytes, bytes, str]] = []

    current_loader = read_remote(LOADER).decode()
    updated_loader = update_loader(current_loader, args.restore).encode()
    remote("sh -n", updated_loader)
    if current_loader.encode() != updated_loader:
        changes.append((LOADER, current_loader.encode(), updated_loader, "0755"))

    current_wifi = read_remote(WIFI_INIT)
    if args.restore:
        target_wifi = FACTORY_WIFI_INIT.encode()
    else:
        target_wifi = (OVERLAY / "etc/init.d/S60wifi_init").read_bytes()
    remote("sh -n", target_wifi)
    if current_wifi != target_wifi:
        changes.append((WIFI_INIT, current_wifi, target_wifi, "0755"))

    if not args.restore:
        # Modules -> /lib/modules/<release>/ (never /oem); verify all share identical vermagic
        mod_sources = find_module_sources(release)
        expected_vermagic = None
        for name, src in mod_sources.items():
            blob = src.read_bytes()
            vm = extract_vermagic(blob)
            if not vm.startswith(f"{release} "):
                raise SystemExit(f"Module {src} vermagic {vm!r} does not match release {release!r}")
            if expected_vermagic is None:
                expected_vermagic = vm
            elif vm != expected_vermagic:
                raise SystemExit(f"Module {src} vermagic mismatch: {vm!r} != {expected_vermagic!r}")
            if name == "rknpu.ko" and b"fixed NPU clock:" not in blob:
                raise SystemExit(f"Module {src} is missing fixed-clock RV1106 RKNPU patch")
            dst = f"/lib/modules/{release}/{name}"
            old = read_remote(dst)
            if old != blob:
                changes.append((dst, old, blob, "0644"))

        # Helper binaries, init scripts, and isolated RKNN Runtime 2.3.2
        v4l_bin = ROOT / "apps/v4l-id/v4l_id"
        sntp_bin = ROOT / "apps/sntp-sync/sntp-sync"
        acodec_bin = ROOT / "apps/acodec-init/acodec-init"
        robot_bin = ROOT / "apps/robot-check/robot-check"
        rknn_chk_bin = ROOT / "apps/rknn-check/rknn-check"
        rtc_script = OVERLAY / "etc/init.d/S99rtcinit"
        mic_script = OVERLAY / "etc/init.d/S60micinit"
        for p in (v4l_bin, sntp_bin, acodec_bin, robot_bin, rknn_chk_bin, rtc_script, mic_script):
            if not p.is_file():
                raise SystemExit(f"Missing build artifact/script: {p}")

        rtc_bytes = rtc_script.read_bytes()
        mic_bytes = mic_script.read_bytes()
        rknn_env_bytes = RKNN_ENV_SCRIPT.encode()
        remote("sh -n", rtc_bytes)
        remote("sh -n", mic_bytes)
        remote("sh -n", rknn_env_bytes)

        extras = [
            (V4L_ID_DST, v4l_bin.read_bytes(), "0755"),
            (SNTP_DST, sntp_bin.read_bytes(), "0755"),
            (ACODEC_DST, acodec_bin.read_bytes(), "0755"),
            (ROBOT_CHK_DST, robot_bin.read_bytes(), "0755"),
            (RKNN_CHK_DST, rknn_chk_bin.read_bytes(), "0755"),
            (RTC_INIT, rtc_bytes, "0755"),
            (MIC_INIT, mic_bytes, "0755"),
        ]
        if RKNN_232.is_file():
            extras.append((RKNN_LIB_DST, RKNN_232.read_bytes(), "0644"))
            extras.append((RKNN_ENV_DST, rknn_env_bytes, "0644"))

        for dst, blob, mode in extras:
            old = read_remote(dst)
            if old != blob:
                changes.append((dst, old, blob, mode))

    print(f"Target: {args.host} (kernel {release})")
    if not args.restore:
        print(f"Module set vermagic: {expected_vermagic}")
    if not changes:
        print("All managed files are already up to date.")
    else:
        total_bytes = sum(len(new) for _, _, new, _ in changes)
        print(f"Planned updates ({len(changes)} files, {total_bytes / 1024:.1f} KiB):")
        for path, old, new, mode in changes:
            status = "create" if not old else "update"
            print(f"  [{status}] {path} ({len(new)} B, mode {mode})")

    if args.dry_run:
        if args.clean_staging:
            print("Would remove /root/ko-k61 after verifying /lib/modules/" + release)
        return

    if changes:
        backup_root = ROOT / "output/k61-backups" / datetime.now().strftime("%Y%m%d-%H%M%S")
        backup_root.mkdir(parents=True, exist_ok=True)
        print(f"Backup dir: {backup_root}")

        for path, old, new, mode in changes:
            if old:
                rel = path.lstrip("/")
                bfile = backup_root / rel
                bfile.parent.mkdir(parents=True, exist_ok=True)
                bfile.write_bytes(old)

            folder = str(Path(path).parent)
            qfolder = shlex.quote(folder)
            qpath = shlex.quote(path)
            tmp = remote(f"mkdir -p {qfolder} && mktemp {qfolder}/.k61.XXXXXX").decode().strip()
            qtmp = shlex.quote(tmp)
            try:
                remote(f"cat > {qtmp} && chmod {mode} {qtmp}", new)
                if read_remote(tmp) != new:
                    raise RuntimeError(f"Upload verification failed for {path}")
                remote(f"mv {qtmp} {qpath} && sync")
            finally:
                remote(f"if test -f {qtmp}; then rm -f {qtmp}; fi")
            if read_remote(path) != new:
                raise RuntimeError(f"Readback verification failed for {path}")
            print(f"  Verified {path}")

    if args.clean_staging and not args.restore:
        mod_sources = find_module_sources(release)
        for name in mod_sources:
            dst = f"/lib/modules/{release}/{name}"
            remote(f"test -s {shlex.quote(dst)}")
        staging_exists = remote("if test -d /root/ko-k61; then echo yes; fi").decode().strip()
        if staging_exists == "yes":
            remote("rm -rf /root/ko-k61 && sync")
            print("Removed duplicate staging directory /root/ko-k61.")

    print("Done. Reboot the board to verify cold-boot module loading and hardware tests.")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        sys.exit(1)
