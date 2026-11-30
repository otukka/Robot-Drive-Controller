#!/bin/sh
# Report lines that are too long to read comfortably in an editor or terminal.
#
# Markdown: prose and lists 80 columns; table rows and fenced code 100.
# Reference-style link definitions ("[name]: https://...") are exempt.
# Everything else (C++, shell, PlantUML, ...): 100, the .clang-format limit.
#
# Usage: scripts/check-line-length.sh [file ...]
#   (default: all tracked files, except the submodules under external/)
# Exits 1 if any line is too long.

set -eu

cd "$(dirname "$0")/.."

if [ "$#" -eq 0 ]; then
    set -- $(git ls-files | grep -vE '\.svg$|^LICENSE$|^external/')
fi

status=0
for f in "$@"; do
    case "$f" in
    *.md) md=1 ;;
    *) md=0 ;;
    esac
    awk -v f="$f" -v md="$md" '
        md && /^[[:space:]]*```/ { fence = !fence; next }
        md && !fence && /^[[:space:]]*\[[^]]+\]: / { next }
        {
            max = 100
            if (md && !fence && $0 !~ /^[[:space:]]*\|/) max = 80
            # gawk in a UTF-8 locale counts characters. Other awks count
            # bytes, so lines with µ, ² or → may be over-reported.
            n = length($0)
            if (n > max) { printf "%s:%d: %d > %d\n", f, NR, n, max; bad = 1 }
        }
        END { exit bad }
    ' "$f" || status=1
done
exit "$status"
