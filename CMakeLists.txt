cmake_minimum_required(VERSION 3.21)

project(drive-controller VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# Unit tests run on the host only. They need no board and no Saleae.
if(CMAKE_CROSSCOMPILING)
    set(_drive_tests_default OFF)
else()
    set(_drive_tests_default ON)
endif()
option(DRIVE_BUILD_TESTS "Build the host unit tests" ${_drive_tests_default})
option(DRIVE_STATIC_LIBSTDCXX "Link libstdc++ statically (the board has no libstdcpp6)"
       ${CMAKE_CROSSCOMPILING})
option(DRIVE_BUILD_DEBUG_TOOLS "Build the debug tools (hal-probe), which aren't shipped" ON)

# Warnings for project sources only, not for fetched dependencies.
add_library(drive_warnings INTERFACE)
target_compile_options(drive_warnings INTERFACE -Wall -Wextra -Werror)

# Size: let the linker drop unused functions and data. Applied to every build
# so host and target object code stay comparable.
add_compile_options(-ffunction-sections -fdata-sections)
add_link_options(-Wl,--gc-sections)

# Version string: project version plus `git describe`, taken at configure
# time. Re-run CMake to refresh the git part.
find_package(Git QUIET)
set(DRIVE_GIT_DESCRIBE "unknown")
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} describe --always --dirty
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE DRIVE_GIT_DESCRIBE
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
endif()
configure_file(src/app/version_info.h.in ${CMAKE_BINARY_DIR}/generated/version_info.h @ONLY)

add_subdirectory(src)

if(DRIVE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/unit)
    add_subdirectory(tests/tools)
endif()
