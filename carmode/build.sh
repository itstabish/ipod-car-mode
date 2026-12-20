#!/bin/sh
# Build the firmware for the iPod Classic (ipod6g) in Docker.
#
# Usage, from the top of the repository:   ./carmode/build.sh
# Output: carmode-out/rockbox.zip (unzip onto the iPod) and rockbox.ipod
#
# The ARM toolchain is kept in a Docker volume (default name
# "rockbox-toolchain"). If it is not there yet it is built once with
# Rockbox's own tools/rockboxdev.sh, which takes roughly 20 to 40 minutes.
# That first-time toolchain step has not been tested from this script; the
# build itself has, and reproduces the released firmware file exactly.
set -eu

SRC="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$SRC/carmode-out}"
VOLUME="${TOOLCHAIN_VOLUME:-rockbox-toolchain}"
TOOLCHAIN_DIR="${TOOLCHAIN_DIR:-/opt/rbdev}"
mkdir -p "$OUT"

docker run --rm \
    -v "$SRC":/src \
    -v "$OUT":/out \
    -v "$VOLUME":"$TOOLCHAIN_DIR" \
    -e TOOLCHAIN_DIR="$TOOLCHAIN_DIR" \
    debian:bookworm bash -euc '
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq
        apt-get install -y -qq build-essential git perl curl wget zip unzip \
            texinfo bison flex libtool libtool-bin autoconf automake \
            libgmp-dev libmpfr-dev libmpc-dev libisl-dev python3 \
            ca-certificates patch gettext file bzip2 xz-utils >/dev/null
        git config --global --add safe.directory /src

        GCC=$(find "$TOOLCHAIN_DIR" -name arm-elf-eabi-gcc -type f -perm -u+x 2>/dev/null | head -1)
        if [ -z "$GCC" ]; then
            echo "== No toolchain in the volume yet; building it with rockboxdev.sh"
            mkdir -p /tmp/rbdev
            (cd /tmp/rbdev && RBDEV_PREFIX="$TOOLCHAIN_DIR" RBDEV_TARGET=a \
                RBDEV_DOWNLOAD=/tmp/rbdev/dl RBDEV_BUILD=/tmp/rbdev/build \
                /src/tools/rockboxdev.sh)
            GCC=$(find "$TOOLCHAIN_DIR" -name arm-elf-eabi-gcc -type f | head -1)
        fi
        export PATH="$(dirname "$GCC"):$PATH"
        echo "== Using $(arm-elf-eabi-gcc --version | head -1)"

        B=/src/build-carmode
        rm -rf "$B" && mkdir "$B" && cd "$B"
        ../tools/configure --target=ipod6g --type=N
        make -j"$(nproc)"
        make zip
        cp rockbox.zip rockbox.ipod /out/
        echo "== Built /out/rockbox.zip"
    '
echo "Done: $OUT/rockbox.zip"
