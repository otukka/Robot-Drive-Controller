#!/bin/sh
# Build and test in the build container (docker/Dockerfile).
#
# The image has the host compiler, CMake, clang-format and the OpenWrt SDK.
# It is built on first use; the first build downloads the SDK (~180 MB).
#
# Usage:
#   scripts/docker-build.sh            host build + unit tests, then board build
#   scripts/docker-build.sh CMD ...    run CMD in the container, in the repo
#
# The repo is mounted at /work. The container's build/ is build/docker/ on the
# host, so container and native builds don't share CMake caches.

set -eu

IMAGE=robot-drive-build

repo_root=$(cd "$(dirname "$0")/.." && pwd)
cd "$repo_root"

if docker image inspect "$IMAGE" >/dev/null 2>&1; then
    docker build -q -t "$IMAGE" -f docker/Dockerfile . >/dev/null
else
    echo "docker-build: building image $IMAGE (downloads the SDK once)" >&2
    docker build -t "$IMAGE" -f docker/Dockerfile .
fi

if [ "$#" -eq 0 ]; then
    set -- sh -ec '
        cmake --preset host
        cmake --build --preset host -j
        ctest --preset host
        cmake --preset omega2s
        cmake --build --preset omega2s -j'
fi

tty=
if [ -t 0 ] && [ -t 1 ]; then
    tty=-it
fi

mkdir -p build/docker
# Run as the calling user so build output isn't owned by root.
docker run --rm $tty \
    --user "$(id -u):$(id -g)" \
    -e HOME=/tmp \
    -v "$repo_root:/work" \
    -v "$repo_root/build/docker:/work/build" \
    -w /work \
    "$IMAGE" \
    "$@"
