# Build environment for the controller: host compiler and tools for the unit
# tests, plus the OpenWrt SDK cross toolchain for the Omega2S.
#
# Used by scripts/docker-build.sh. Build context: the repo root (see
# .dockerignore).

# Ubuntu 24.04: CMake 3.28, GCC 13, clang-format 18. One set of tool versions
# for every developer.
FROM ubuntu:24.04

ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates cmake curl file g++ git make xz-utils \
    && rm -rf /var/lib/apt/lists/*

# OpenWrt SDK, verified against its SHA-256 by setup-sdk.sh. Only the cross
# toolchain is used, so drop the package-build parts. staging_dir/host/lib
# stays: the compiler wrappers run through its loader.
COPY scripts/setup-sdk.sh /tmp/setup-sdk.sh
RUN /tmp/setup-sdk.sh /opt/toolchains \
    && cd /opt/toolchains/openwrt-sdk-* \
    && rm -rf build_dir staging_dir/host/bin staging_dir/host/share \
        staging_dir/host/llvm-bpf-* \
    && rm /tmp/setup-sdk.sh
ENV OPENWRT_SDK=/opt/toolchains/openwrt-sdk-23.05.3-ramips-mt76x8_gcc-12.3.0_musl.Linux-x86_64

# Python 3.12 for the tools/ tests, and the formatters for scripts/format.sh:
# clang-format for C++, autopep8 for Python. In their own layer after the SDK,
# so changing them doesn't download the SDK again.
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        clang-format python3 python3-autopep8 \
    && rm -rf /var/lib/apt/lists/*

# The repo is bind-mounted and may be owned by a different uid.
RUN git config --system --add safe.directory '*'

WORKDIR /work
