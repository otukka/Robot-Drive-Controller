#!/bin/sh
# Copy the stripped cross-built controller to the Omega2S.
#
# Copies only. It does not start the binary. The file is copied under a
# temporary name and then renamed, so a running copy is never half-written.
# OpenWrt's dropbear has no SFTP server, hence `scp -O`.
#
# Usage: scripts/deploy.sh [ssh-host] [remote-path]
#   ssh-host     default: $DRIVE_BOARD (for example root@omega-xxxx.lan)
#   remote-path  default: /usr/bin/drive-controller
# Build first with scripts/docker-build.sh, or natively with
# cmake --build --preset omega2s. If both builds exist, the newer binary wins.

set -eu

cd "$(dirname "$0")/.."

HOST="${1:-${DRIVE_BOARD:-}}"
DEST="${2:-/usr/bin/drive-controller}"

if [ -z "$HOST" ]; then
    echo "deploy: no board; pass root@<board> or set DRIVE_BOARD" >&2
    exit 1
fi

BIN=
for b in build/omega2s/bin/drive-controller.stripped \
    build/docker/omega2s/bin/drive-controller.stripped; do
    if [ -f "$b" ] && { [ -z "$BIN" ] || [ "$b" -nt "$BIN" ]; }; then
        BIN=$b
    fi
done

if [ -z "$BIN" ]; then
    echo "deploy: no board build found; run scripts/docker-build.sh" >&2
    exit 1
fi

echo "deploy: $BIN ($(wc -c < "$BIN") bytes) -> $HOST:$DEST"
scp -O -q "$BIN" "$HOST:$DEST.new"
ssh -o BatchMode=yes "$HOST" "chmod 755 '$DEST.new' && mv '$DEST.new' '$DEST'"
