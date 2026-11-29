#!/bin/sh
# List opkg packages on the Omega2S that differ from the factory image.
#
# Compares the live package database with the read-only one in /rom, so it
# shows everything installed or removed since the board was flashed. It also
# shows whether each package was installed by hand ("user") or pulled in as a
# dependency ("auto"). Read-only: it changes nothing on the board.
#
# Usage: scripts/board-packages.sh [ssh-host]   (default: $DRIVE_BOARD)

set -eu

HOST="${1:-${DRIVE_BOARD:-}}"

if [ -z "$HOST" ]; then
    echo "board-packages: no board; pass root@<board> or set DRIVE_BOARD" >&2
    exit 1
fi

ssh -o BatchMode=yes "$HOST" sh -s <<'EOF'
set -eu
ROM=/rom/usr/lib/opkg/status
NOW=/usr/lib/opkg/status
names() { grep '^Package:' "$1" | cut -d' ' -f2 | sort; }
names "$ROM" > /tmp/.pk_rom
names "$NOW" > /tmp/.pk_now

. /etc/openwrt_release
echo "# firmware: $DISTRIB_RELEASE $DISTRIB_REVISION, kernel $(uname -r)"
echo "# factory image: $(wc -l < /tmp/.pk_rom) packages," \
    "installed now: $(wc -l < /tmp/.pk_now)"
echo "# added since flashing (package version how):"
grep -vxFf /tmp/.pk_rom /tmp/.pk_now | while read -r p; do
    awk -v p="$p" '
        /^Package: / { f = ($2 == p); v = ""; how = "auto" }
        f && /^Version: / { v = $2 }
        f && /^Status: / { if ($0 ~ / user /) how = "user" }
        f && /^$/ { print p, v, how; f = 0 }
        END { if (f) print p, v, how }
    ' "$NOW"
done
echo "# removed since flashing:"
grep -vxFf /tmp/.pk_now /tmp/.pk_rom || true
rm -f /tmp/.pk_rom /tmp/.pk_now
EOF
