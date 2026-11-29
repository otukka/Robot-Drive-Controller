#!/bin/sh
# Download, verify and unpack the OpenWrt SDK that matches the Omega2S firmware.
#
# The board runs Ω-ware 23.05.3 = OpenWrt 23.05.3, target ramips/mt76x8
# (see docs/hardware.md). The cross toolchain inside this SDK builds the
# controller; see docs/getting-started.md.
#
# Usage: scripts/setup-sdk.sh [install-dir]   (default: $HOME/toolchains)
# Prints the export line for OPENWRT_SDK when done.

set -eu

DEST="${1:-$HOME/toolchains}"
RELEASE=23.05.3
TARGET=ramips/mt76x8
NAME="openwrt-sdk-$RELEASE-ramips-mt76x8_gcc-12.3.0_musl.Linux-x86_64"
SHA256=a4593baa04596a9d0c89f55e46bc7338574215173023abdc81e2de1bf00ed576
URL="https://downloads.openwrt.org/releases/$RELEASE/targets/$TARGET/$NAME.tar.xz"

if [ -d "$DEST/$NAME/staging_dir" ]; then
    echo "SDK already in $DEST/$NAME"
else
    mkdir -p "$DEST"
    tarball="$DEST/$NAME.tar.xz"
    if [ ! -f "$tarball" ]; then
        curl -fL --retry 3 --progress-bar -o "$tarball.part" "$URL"
        mv "$tarball.part" "$tarball"
    fi
    echo "$SHA256  $tarball" | sha256sum -c -
    tar -xJf "$tarball" -C "$DEST"
    rm -f "$tarball"
fi

echo "export OPENWRT_SDK=$DEST/$NAME"
