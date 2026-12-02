// HAL helpers: Status, number parsing and formatting, the monotonic clock.

#include "hal/monotonic_clock.h"
#include "hal/status.h"
#include "hal/text.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>

using namespace drive::hal;

TEST_CASE("Status: success and errno values") {
    CHECK(Status().is_ok());
    CHECK(Status::success().is_ok());
    CHECK(Status::success().error() == 0);
    CHECK(std::string(to_string(Status::success())) == "ok");

    const Status s = Status::from_errno(ENXIO);
    CHECK_FALSE(s.is_ok());
    CHECK(s.error() == ENXIO);
    CHECK(s == Status::from_errno(ENXIO));
    CHECK(s != Status::from_errno(EIO));
    CHECK(std::string(to_string(s)) == std::string(std::strerror(ENXIO)));

    // A failure never reads as success.
    CHECK(Status::from_errno(0).error() == EIO);
    CHECK(Status::from_errno(-3).error() == EIO);
}

TEST_CASE("parse_u32: decimal and hex") {
    std::uint32_t v = 7;
    CHECK(parse_u32("0", v));
    CHECK(v == 0);
    CHECK(parse_u32("20000000", v));
    CHECK(v == 20000000);
    CHECK(parse_u32("4294967295", v));
    CHECK(v == UINT32_MAX);
    CHECK(parse_u32("0x34", v));
    CHECK(v == 0x34);
    CHECK(parse_u32("0X3c", v));
    CHECK(v == 0x3C);
    CHECK(parse_u32("0xFFFFFFFF", v));
    CHECK(v == UINT32_MAX);
    CHECK(parse_u32("010", v)); // not octal
    CHECK(v == 10);
}

TEST_CASE("parse_u32: one trailing newline, as in sysfs") {
    std::uint32_t v = 0;
    CHECK(parse_u32("4\n", v));
    CHECK(v == 4);
    CHECK_FALSE(parse_u32("4\n\n", v));
    CHECK_FALSE(parse_u32("4\n5", v));
    CHECK_FALSE(parse_u32("\n", v));
}

TEST_CASE("parse_u32: rejects bad input and leaves out unchanged") {
    std::uint32_t v = 123;
    CHECK_FALSE(parse_u32(nullptr, v));
    CHECK_FALSE(parse_u32("", v));
    CHECK_FALSE(parse_u32("0x", v));
    CHECK_FALSE(parse_u32("-1", v));
    CHECK_FALSE(parse_u32("+1", v));
    CHECK_FALSE(parse_u32(" 1", v));
    CHECK_FALSE(parse_u32("1 ", v));
    CHECK_FALSE(parse_u32("12a", v));
    CHECK_FALSE(parse_u32("0x1g", v));
    CHECK_FALSE(parse_u32("4294967296", v));  // 2^32
    CHECK_FALSE(parse_u32("0x100000000", v)); // 2^32
    CHECK_FALSE(parse_u32("99999999999999999999", v));
    CHECK(v == 123);
}

TEST_CASE("format_u32_line: sysfs form") {
    char buf[16];
    std::size_t n = format_u32_line(0, buf, sizeof buf);
    CHECK(std::string(buf, n) == "0\n");
    n = format_u32_line(1500000, buf, sizeof buf);
    CHECK(std::string(buf, n) == "1500000\n");
    n = format_u32_line(UINT32_MAX, buf, sizeof buf);
    CHECK(std::string(buf, n) == "4294967295\n");
}

TEST_CASE("format_u32_line: too small a buffer writes nothing") {
    char buf[8] = {'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};
    CHECK(format_u32_line(1500000, buf, 7) == 0); // needs 8
    CHECK(buf[0] == 'x');
    CHECK(format_u32_line(1500000, buf, 8) == 8);
    CHECK(format_u32_line(5, nullptr, 0) == 0);
    CHECK(format_u32_line(5, buf, 1) == 0);
    CHECK(format_u32_line(5, buf, 2) == 2);
}

TEST_CASE("parse_u32 reads back what format_u32_line writes") {
    for (std::uint32_t value : {0u, 1u, 50u, 20000000u, UINT32_MAX}) {
        char buf[12];
        const std::size_t n = format_u32_line(value, buf, sizeof buf - 1);
        REQUIRE(n > 0);
        buf[n] = '\0';
        std::uint32_t back = 0;
        CHECK(parse_u32(buf, back));
        CHECK(back == value);
    }
}

TEST_CASE("MonotonicClock moves forward") {
    MonotonicClock clock;
    const std::uint32_t a = clock.now_ms();
    const std::uint32_t b = clock.now_ms();
    // Unsigned difference, so this holds across a wrap too.
    CHECK(static_cast<std::uint32_t>(b - a) < 1000);
}
