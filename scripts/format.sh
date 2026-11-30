#!/bin/sh
# Format source files in place: C++ with clang-format (.clang-format), Python
# with autopep8 (setup.cfg).
#
# Usage: scripts/format.sh [file ...]   (default: all tracked C++ and Python files)
#        scripts/format.sh --hook       (Claude Code hook: JSON on stdin, needs jq)
# Other file types, files outside the repo and files under build/ and
# external/ (third-party submodules) are skipped.
#
# The formatters run only in the build container (image robot-drive-build), so
# every developer formats with the same versions. The image isn't built or
# updated here, so this stays fast enough for a hook: run
# scripts/docker-build.sh once first, and after changing docker/Dockerfile.
# Exits 1 if the image is missing or a formatter fails.

set -eu

IMAGE=robot-drive-build

root=$(cd "$(dirname "$0")/.." && pwd -P)

if [ "${1-}" = --hook ]; then
    # PostToolUse hook input: format the file the Edit or Write tool changed.
    f=$(jq -r '.tool_input.file_path // empty')
    [ -n "$f" ] || exit 0
    set -- "$f"
elif [ "$#" -eq 0 ]; then
    cd "$root"
    set -- $(git ls-files '*.h' '*.hpp' '*.cc' '*.cpp' '*.py')
fi

# Keep only C++ and Python files in the repo, as repo-relative paths.
files=
for f in "$@"; do
    [ -f "$f" ] || continue
    abs=$(realpath "$f")
    case "$abs" in
    "$root"/build/* | "$root"/build-*/* | "$root"/external/*) continue ;;
    "$root"/*.h | "$root"/*.hpp | "$root"/*.cc | "$root"/*.cpp | "$root"/*.py) ;;
    *) continue ;;
    esac
    files="$files ${abs#"$root"/}"
done
[ -n "$files" ] || exit 0

# On the host: run this script again in the container. The paths are relative
# to the repo root, which is /work there.
if [ -z "${FORMAT_IN_CONTAINER-}" ] && [ ! -f /.dockerenv ]; then
    if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
        echo "format.sh: no $IMAGE image; run scripts/docker-build.sh once." \
            "Not formatted:$files" >&2
        exit 1
    fi
    # Same user and mount as scripts/docker-build.sh, so file owners don't change.
    exec docker run --rm \
        --user "$(id -u):$(id -g)" \
        -e HOME=/tmp \
        -e FORMAT_IN_CONTAINER=1 \
        -v "$root:/work" \
        -w /work \
        "$IMAGE" \
        scripts/format.sh $files
fi

# In the container.
cd "$root"
status=0
for f in $files; do
    case "$f" in
    *.py) autopep8 --in-place "$f" || status=1 ;;
    *) clang-format -i "$f" || status=1 ;;
    esac
done
exit "$status"
