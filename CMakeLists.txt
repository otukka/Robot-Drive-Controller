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
option(DRIVE_FAKE_HAL "Build drive-controller-fake, the controller on simulated hardware"
       ${_drive_tests_default})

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

# rapidyaml (YAML parser for the config file), a git submodule pinned to a
# release tag. Only the library is built: no tests, tools or install rules.
set(_drive_ryml_dir ${CMAKE_SOURCE_DIR}/external/rapidyaml)
if(NOT EXISTS ${_drive_ryml_dir}/CMakeLists.txt)
    message(FATAL_ERROR "external/rapidyaml is empty. Fetch the submodule with:\n"
                        "  git submodule update --init")
endif()
set(RYML_DEV OFF CACHE BOOL "" FORCE)
set(RYML_INSTALL OFF CACHE BOOL "" FORCE)
set(RYML_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
add_subdirectory(${_drive_ryml_dir} ${CMAKE_BINARY_DIR}/external/rapidyaml EXCLUDE_FROM_ALL)
# Treat its headers as system headers, so -Wall -Wextra -Werror in project
# sources doesn't apply to them.
get_target_property(_drive_ryml_inc ryml INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(ryml PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_drive_ryml_inc}")

# cxxopts (command-line options), a header-only git submodule pinned to a
# release tag. Built without std::regex (CXXOPTS_NO_REGEX) to keep the
# binary small.
set(_drive_cxxopts_dir ${CMAKE_SOURCE_DIR}/external/cxxopts)
if(NOT EXISTS ${_drive_cxxopts_dir}/CMakeLists.txt)
    message(FATAL_ERROR "external/cxxopts is empty. Fetch the submodule with:\n"
                        "  git submodule update --init")
endif()
add_subdirectory(${_drive_cxxopts_dir} ${CMAKE_BINARY_DIR}/external/cxxopts EXCLUDE_FROM_ALL)
get_target_property(_drive_cxxopts_inc cxxopts INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(cxxopts PROPERTIES
    INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_drive_cxxopts_inc}")
target_compile_definitions(cxxopts INTERFACE CXXOPTS_NO_REGEX)

# spdlog (logging), a git submodule pinned to a release tag. Built as a static
# library with its bundled fmt. The controller is single-threaded, so no
# thread id or thread-local storage per message. Its headers are system
# headers, so -Werror in project sources doesn't apply to them.
set(_drive_spdlog_dir ${CMAKE_SOURCE_DIR}/external/spdlog)
if(NOT EXISTS ${_drive_spdlog_dir}/CMakeLists.txt)
    message(FATAL_ERROR "external/spdlog is empty. Fetch the submodule with:\n"
                        "  git submodule update --init")
endif()
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
set(SPDLOG_SYSTEM_INCLUDES ON CACHE BOOL "" FORCE)
set(SPDLOG_NO_THREAD_ID ON CACHE BOOL "" FORCE)
set(SPDLOG_NO_TLS ON CACHE BOOL "" FORCE)
add_subdirectory(${_drive_spdlog_dir} ${CMAKE_BINARY_DIR}/external/spdlog EXCLUDE_FROM_ALL)

# Asio (event loop, UDP socket, timer, signals), a header-only git submodule
# pinned to a release tag. Standalone Asio, without Boost: namespace asio::.
# The repo has no CMake support, so this is its interface target.
set(_drive_asio_inc ${CMAKE_SOURCE_DIR}/external/asio/include)
if(NOT EXISTS ${_drive_asio_inc}/asio.hpp)
    message(FATAL_ERROR "external/asio is empty. Fetch the submodule with:\n"
                        "  git submodule update --init")
endif()
find_package(Threads REQUIRED)
add_library(asio INTERFACE)
target_include_directories(asio SYSTEM INTERFACE ${_drive_asio_inc})
target_compile_definitions(asio INTERFACE ASIO_STANDALONE ASIO_NO_DEPRECATED)
target_link_libraries(asio INTERFACE Threads::Threads)

add_subdirectory(src)

if(DRIVE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/unit)
    add_subdirectory(tests/tools)
    if(DRIVE_FAKE_HAL)
        add_subdirectory(tests/e2e)
    endif()
endif()
