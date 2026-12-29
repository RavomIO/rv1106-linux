#!/usr/bin/env python3
"""Install the matching 6.1 RKNPU module into the IDO factory boot sequence."""
import argparse
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
LOADER = "/oem/usr/ko/insmod_ko.sh"
ORIGINAL = "__insmod rknpu.ko\n"
SELECTOR = """# IDO: keep the factory driver for the original kernel.
rknpu_release=$(cat /proc/sys/kernel/osrelease)
case "$rknpu_release" in
    6.1.*) __insmod "/lib/modules/$rknpu_release/rknpu.ko" ;;
    *) __insmod rknpu.ko ;;
esac
"""


def update_loader(current, restore):
    if current.count(SELECTOR) == 1:
        current = current.replace(SELECTOR, ORIGINAL)
    if current.splitlines().count(ORIGINAL.strip()) != 1 or current.count(ORIGINAL) != 1:
        raise SystemExit("Unexpected OEM loader layout. No changes made.")
    return current if restore else current.replace(ORIGINAL, SELECTOR)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", help="Target SSH alias, e.g. kunrv")
    parser.add_argument("--restore-loader", action="store_true", help="Restore the OEM module selection")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    def remote(cmd, data=None):
        return subprocess.run(
            ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", "--", args.host, cmd],
            input=data if data is not None else b"", stdout=subprocess.PIPE, check=True,
        ).stdout

    def read(path):
        return remote("cat " + shlex.quote(path))

    release = read("/proc/sys/kernel/osrelease").decode().strip()
    if b"industio,ido-evb1106-v1" not in read("/proc/device-tree/compatible"):
        raise SystemExit("Expected IDO-EVB1106-V1")
    current = read(LOADER)
    updated = update_loader(current.decode(), args.restore_loader).encode()
    remote("sh -n", updated)
    changes = []
    if not args.restore_loader:
        module = (ROOT / "release/spi_nand-k61/rknpu.ko").read_bytes()
        if not re.fullmatch(r"6\.1\.\d+[-.a-zA-Z0-9_]*", release) or (
            f"vermagic={release} ".encode() not in module or b"fixed NPU clock:" not in module
        ):
            raise SystemExit(f"Build a patched RKNPU module for {release} first")
        target = f"/lib/modules/{release}/rknpu.ko"
        old = remote(f"if test -f {target}; then cat {target}; fi")
        if module != old:
            changes.append((target, old, module, "0644"))
    if current != updated:
        changes.append((LOADER, current, updated, "0664"))

    if not changes:
        print("Already up to date")
        return
    print("Planned files:", ", ".join(path for path, *_ in changes))
    if args.dry_run:
        return
    backups = ROOT / "output/rknpu-backups"
    backups.mkdir(parents=True, exist_ok=True)
    backup = Path(tempfile.mkdtemp(dir=backups))
    print("Backup:", backup)
    for path, old, new, mode in changes:
        if old:
            (backup / Path(path).name).write_bytes(old)
        # Stage on the destination filesystem, then verify before atomic rename.
        folder = str(Path(path).parent)
        tmp = remote(f"mkdir -p {folder} && mktemp {folder}/.rknpu.XXXXXX").decode().strip()
        quoted = shlex.quote(tmp)
        try:
            remote(f"cat > {quoted} && chmod {mode} {quoted}", new)
            if read(tmp) != new:
                raise RuntimeError(f"Upload verification failed for {path}")
            if old and read(path) != old:
                raise RuntimeError(f"{path} changed during installation")
            remote(f"mv {quoted} {path} && sync")
        finally:
            remote(f"if test -f {quoted}; then unlink {quoted}; fi")
        if read(path) != new:
            raise RuntimeError(f"Readback failed for {path}")
        print("Verified", path)
    print("Takes effect at next boot. Running modules unchanged.")


if __name__ == "__main__":
    main()
