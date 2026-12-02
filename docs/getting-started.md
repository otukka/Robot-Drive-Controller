# Getting started

## Prerequisites

- Omega2S eval board flashed with Onion OS (Ω-ware 23.05.3, see
  [hardware.md](hardware.md))
- Serial console over USB-C, or SSH over Wi-Fi or Ethernet
  ([dev-bed.md](dev-bed.md))
- PC with ROS 2 (_TODO: distro_) on the same network as the controller
- Linux x86-64 build host with Docker (the build container has everything
  else, and the formatters always run in it), and for a native build also
  CMake 3.21 or newer, a C++17 host compiler (for the unit tests), `make`,
  `curl`, `xz` and Python 3.7 or newer
- Python 3.7 or newer on the PC that runs [drivectl](drivectl.md)
- Internet access the first time, for the SDK, the rapidyaml, cxxopts,
  spdlog and Asio submodules and Catch2 (fetched by CMake)

## Get the source

```sh
git clone --recurse-submodules <repo-url>
```

## Build in Docker

```sh
scripts/docker-build.sh
```

This builds the image `robot-drive-build` from
[docker/Dockerfile][dockerfile] on first use, then runs the host build, the
unit tests and the board build inside it. The first image build downloads
the OpenWrt SDK (see below). Later runs reuse the cached image.

To run another command in the container, pass it as arguments. It runs in the
repo, as your user:

```sh
scripts/docker-build.sh ctest --preset host
scripts/docker-build.sh scripts/format.sh src/app/main.cpp
```

The container sees `build/docker/` as its `build/`, so its output is in
`build/docker/host/` and `build/docker/omega2s/`. Native builds use `build/`
directly, and the two never share a CMake cache. Paths in the container's
`compile_commands.json` start with `/work`, so point editor tooling at a
native build.

The image is Ubuntu 24.04, with CMake 3.28, GCC 13, clang-format 18,
Python 3.12 and autopep8 2.0, so every developer builds and formats with the
same versions.
It keeps only the cross toolchain from the SDK (about 280 MB of its 850 MB).
The image is about 1 GB in all, mostly GCC, CMake and clang-format.

[dockerfile]: ../docker/Dockerfile

## Native build

The rest of this section sets up and runs the same build without Docker.

### OpenWrt SDK

The cross-compiler comes from the OpenWrt SDK that matches the firmware:
OpenWrt 23.05.3, target `ramips/mt76x8`, GCC 12.3.0 with musl. Onion's
Ω-ware 23.05.3 is built from that release, so the upstream SDK works for
user-space programs. Kernel modules would need Onion's own build, but the
controller has none.

Install it once (about 180 MB download):

```sh
scripts/setup-sdk.sh              # unpacks into ~/toolchains
export OPENWRT_SDK=~/toolchains/openwrt-sdk-23.05.3-ramips-mt76x8_gcc-12.3.0_musl.Linux-x86_64
```

The script checks the tarball's SHA-256 against the one OpenWrt publishes.
Pass a directory to install somewhere else. Put the `export` line in your
shell profile. CMake also caches the path in the build directory, so a
re-run of the build doesn't need it.

The toolchain file ([cmake/toolchain-omega2s.cmake][toolchain]) sets
`STAGING_DIR` for the compiler itself, so you don't need to export it.

[toolchain]: ../cmake/toolchain-omega2s.cmake

### Build and test on the host

```sh
cmake --preset host
cmake --build --preset host -j
ctest --preset host
```

This builds in `build/host/` (Debug) and runs the unit tests: the Catch2
tests, and the Python tests for `tools/` if CMake finds Python 3. If it
does, it also runs the end-to-end test, which drives
`drive-controller-fake` (the controller on simulated hardware) with
`drivectl.py` over loopback UDP. They need neither the board nor the
Saleae. The binaries are in `build/host/bin/`; see
[controller.md](controller.md#fake-hardware) for running the fake one by
hand.

### Cross build for the board

```sh
cmake --preset omega2s
cmake --build --preset omega2s -j
file build/omega2s/bin/drive-controller.stripped
```

This builds in `build/omega2s/` (MinSizeRel: `-Os`, unused sections removed,
libstdc++ linked statically). It writes two binaries:

- `bin/drive-controller`: unstripped, for `addr2line` on crash addresses
- `bin/drive-controller.stripped`: what goes onto the board

It also builds the `hal-probe` debug tool in the same two forms. It isn't
deployed or shipped; see [hal.md](hal.md#hal-probe). Configure with
`-DDRIVE_BUILD_DEBUG_TOOLS=OFF` to leave it out.

`file` should report `ELF 32-bit LSB executable, MIPS, MIPS32 rel2`,
dynamically linked against `/lib/ld-musl-mipsel-sf.so.1`.

libstdc++ is linked statically because the factory image has no
`libstdcpp6` ([board-setup.md](board-setup.md)). The binary needs only
musl `libc` and `libgcc_s`, which are in the factory image.

## Deploy

```sh
scripts/deploy.sh [root@<board>] [remote-path]
```

The board defaults to `$DRIVE_BOARD`, which you can set in your shell
profile with `export DRIVE_BOARD=root@<board>`. The path defaults to
`/usr/bin/drive-controller`. The script copies the stripped board binary with
`scp -O` (dropbear has no SFTP), under a temporary name, then renames it. It
doesn't start the binary. If both a Docker and a native board build exist, it
copies the newer one and prints which. Deploy runs on the host, not in the
container, so it uses your SSH key. Setting up key login is in
[dev-bed.md](dev-bed.md).

## Run

`--version` opens no hardware:

```sh
ssh root@<board> drive-controller --version
```

Starting the controller centres the steering servo, writes zero speed to
the motor driver and initialises it. See [dev-bed.md](dev-bed.md) before
running it on the robot. It reads `/etc/drive-controller.yaml` unless
`--config` names another file, and refuses to start without one. Copy the
shipped [default config][conf] there first and adjust it
([configuration.md](configuration.md)):

```sh
scp -O packaging/drive-controller.yaml root@<board>:/etc/drive-controller.yaml
ssh root@<board> drive-controller --verbose
```

It starts locked out (`STARTUP`): clear that with `tools/drivectl.py reset`
before driving. Options, logging, exit status and what it does on each
tick: [controller.md](controller.md).

[conf]: ../packaging/drive-controller.yaml

## Format and line length

```sh
scripts/format.sh [files]
scripts/check-line-length.sh [files]
```

`scripts/format.sh` formats files in place: C++ (`.h`, `.hpp`, `.cc`,
`.cpp`) with `clang-format` and [.clang-format][clang-format-file], Python
with `autopep8` and the `[pycodestyle]` section of [setup.cfg][setup-cfg]
(100 columns). It skips other file types, files outside the repo and
`build/`. Without arguments it formats every tracked C++ and Python file.

The formatters run only in the build container, so every developer formats
with the same versions; neither needs to be installed on the host.
`scripts/format.sh` starts the existing `robot-drive-build` image itself and
doesn't build or update it: run `scripts/docker-build.sh` once first, and
again after changing [docker/Dockerfile](../docker/Dockerfile).

[clang-format-file]: ../.clang-format
[setup-cfg]: ../setup.cfg
