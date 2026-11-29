# Cross toolchain for the Omega2S: OpenWrt 23.05.3 SDK, ramips/mt76x8,
# mipsel_24kc, GCC 12.3.0, musl. Install the SDK with scripts/setup-sdk.sh.
#
# Set OPENWRT_SDK (environment or -D) to the unpacked SDK directory.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR mipsel)

if(NOT OPENWRT_SDK)
    set(OPENWRT_SDK "$ENV{OPENWRT_SDK}")
endif()
if(NOT OPENWRT_SDK OR NOT IS_DIRECTORY "${OPENWRT_SDK}/staging_dir")
    message(FATAL_ERROR
        "OPENWRT_SDK is not set or not an OpenWrt SDK: '${OPENWRT_SDK}'. "
        "Run scripts/setup-sdk.sh and export OPENWRT_SDK.")
endif()
# Keep it in the cache so later re-runs don't need the environment variable.
set(OPENWRT_SDK "${OPENWRT_SDK}" CACHE PATH "Unpacked OpenWrt SDK directory")

set(OPENWRT_STAGING_DIR "${OPENWRT_SDK}/staging_dir")
set(_tc "${OPENWRT_STAGING_DIR}/toolchain-mipsel_24kc_gcc-12.3.0_musl")
set(_target "${OPENWRT_STAGING_DIR}/target-mipsel_24kc_musl")
if(NOT IS_DIRECTORY "${_tc}")
    message(FATAL_ERROR "Toolchain not found in the SDK: ${_tc}")
endif()

# The OpenWrt compiler wrappers warn if STAGING_DIR is unset. CMake runs the
# compiler at configure time and again at build time (compile and link), so
# set it for all of them.
set(ENV{STAGING_DIR} "${OPENWRT_STAGING_DIR}")
foreach(_lang C CXX)
    set(CMAKE_${_lang}_COMPILER_LAUNCHER env "STAGING_DIR=${OPENWRT_STAGING_DIR}")
    set(CMAKE_${_lang}_LINKER_LAUNCHER env "STAGING_DIR=${OPENWRT_STAGING_DIR}")
endforeach()

set(CMAKE_C_COMPILER "${_tc}/bin/mipsel-openwrt-linux-musl-gcc")
set(CMAKE_CXX_COMPILER "${_tc}/bin/mipsel-openwrt-linux-musl-g++")
set(CMAKE_STRIP "${_tc}/bin/mipsel-openwrt-linux-musl-strip" CACHE FILEPATH "")

# Same CPU flags as OpenWrt's own mipsel_24kc packages.
set(CMAKE_C_FLAGS_INIT "-mips32r2 -mtune=24kc")
set(CMAKE_CXX_FLAGS_INIT "-mips32r2 -mtune=24kc")

set(CMAKE_FIND_ROOT_PATH "${_tc}" "${_target}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
