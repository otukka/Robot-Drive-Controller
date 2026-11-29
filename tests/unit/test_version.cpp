// Placeholder test: proves the test build, Catch2 and CTest are wired up.

#include "app/version.h"
#include "version_info.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>

TEST_CASE("version matches the CMake project version") {
    CHECK(std::strcmp(drive::version(), DRIVE_VERSION) == 0);
    CHECK(std::strlen(drive::version()) > 0);
}

TEST_CASE("git describe is never empty") {
    CHECK(std::strlen(drive::git_describe()) > 0);
}
