// drive-controller's command-line options.

#include "app/options.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>

using drive::app::Options;
using drive::app::parse_options;

namespace {

template <int N> bool parse(const char *const (&argv)[N], Options &out, std::string &error) {
    char text[128];
    const bool ok = parse_options(N, argv, out, text, sizeof text);
    error = text;
    return ok;
}

} // namespace

TEST_CASE("Options: none") {
    const char *const argv[] = {"drive-controller"};
    Options o;
    std::string error;
    REQUIRE(parse(argv, o, error));
    CHECK(o.config_path == nullptr);
    CHECK_FALSE(o.verbose);
    CHECK_FALSE(o.version);
    CHECK_FALSE(o.help);
}

TEST_CASE("Options: every form") {
    Options o;
    std::string error;
    SECTION("--config PATH") {
        const char *const argv[] = {"x", "--config", "/tmp/a.yaml", "--verbose"};
        REQUIRE(parse(argv, o, error));
        CHECK(std::strcmp(o.config_path, "/tmp/a.yaml") == 0);
        CHECK(o.verbose);
    }
    SECTION("--config=PATH") {
        const char *const argv[] = {"x", "--config=b.yaml", "-v"};
        REQUIRE(parse(argv, o, error));
        CHECK(std::strcmp(o.config_path, "b.yaml") == 0);
        CHECK(o.verbose);
    }
    SECTION("-c PATH, --version, -h") {
        const char *const argv[] = {"x", "-c", "c.yaml", "--version", "-h"};
        REQUIRE(parse(argv, o, error));
        CHECK(std::strcmp(o.config_path, "c.yaml") == 0);
        CHECK(o.version);
        CHECK(o.help);
    }
}

TEST_CASE("Options: errors leave the options unchanged") {
    Options o;
    o.verbose = true;
    std::string error;
    SECTION("unknown option") {
        const char *const argv[] = {"x", "--verbose", "--port"};
        CHECK_FALSE(parse(argv, o, error));
        CHECK(error == "unknown option '--port'");
    }
    SECTION("missing value") {
        const char *const argv[] = {"x", "--config"};
        CHECK_FALSE(parse(argv, o, error));
        CHECK(error == "--config needs a file name");
    }
    SECTION("empty value") {
        const char *const argv[] = {"x", "--config="};
        CHECK_FALSE(parse(argv, o, error));
        CHECK(error == "empty config file name");
    }
    CHECK(o.verbose);
    CHECK(o.config_path == nullptr);
}
