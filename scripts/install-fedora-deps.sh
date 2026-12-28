#!/usr/bin/env bash
set -euo pipefail

echo "[fedora-deps] Installing Fedora native build dependencies for RV1106 SDK..."
sudo dnf install -y \
    gcc gcc-c++ make cmake ninja-build \
    glibc-devel.i686 libstdc++-devel.i686 zlib-ng-compat.i686 \
    bison flex gawk bc cpio rsync unzip zip tar xz bzip2 gzip lz4 zstd \
    file patch diffutils findutils grep sed perl perl-FindBin perl-Thread-Queue \
    python3 python3-pyelftools dtc uboot-tools mtd-utils dosfstools mtools \
    e2fsprogs squashfs-tools parted fakeroot \
    ncurses-devel openssl-devel elfutils-libelf-devel gmp-devel mpfr-devel libmpc-devel \
    libfdt-devel libtool autoconf automake pkgconf-pkg-config texinfo expect gperf \
    glib2-devel pixman-devel zlib-ng-compat-devel kmod net-tools
echo "[fedora-deps] Done."
