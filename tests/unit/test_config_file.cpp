// The YAML config file reader: layout checks, typed getters, defaults, range
// checks, error messages and reading files.

#include "config/config_file.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <utility>

using drive::config::ConfigFile;
using drive::config::ErrorList;
using drive::config::parse_decimal;
using drive::config::parse_i32;
using drive::config::parse_ipv4;

namespace {

drive::hal::Status parse(ConfigFile &file, const std::string &text) {
    return file.parse(text.data(), text.size());
}

std::string all_errors(const ErrorList &errors) {
    std::string out;
    for (std::size_t i = 0; i < errors.kept(); ++i) {
        out += errors.message(i);
        out += '\n';
    }
    return out;
}

std::string first_error(const ErrorList &errors) {
    return errors.kept() > 0 ? std::string(errors.message(0)) : std::string();
}

// A temporary file that is removed again.
class TempFile {
  public:
    explicit TempFile(const std::string &content) {
        std::strcpy(path_, "/tmp/drive-config-test-XXXXXX");
        const int fd = ::mkstemp(path_);
        REQUIRE(fd >= 0);
        REQUIRE(::write(fd, content.data(), content.size()) ==
                static_cast<ssize_t>(content.size()));
        ::close(fd);
    }
    ~TempFile() {
        ::unlink(path_);
    }
    const char *path() const {
        return path_;
    }

  private:
    char path_[64];
};

} // namespace

TEST_CASE("Number parsing", "[config]") {
    std::int32_t i = 7;
    CHECK(parse_i32("0", i));
    CHECK(i == 0);
    CHECK(parse_i32("-2147483648", i));
    CHECK(i == INT32_MIN);
    CHECK(parse_i32("2147483647", i));
    CHECK(i == INT32_MAX);
    i = 7;
    CHECK_FALSE(parse_i32("2147483648", i));
    CHECK_FALSE(parse_i32("-2147483649", i));
    CHECK_FALSE(parse_i32("", i));
    CHECK_FALSE(parse_i32("-", i));
    CHECK_FALSE(parse_i32("+5", i));
    CHECK_FALSE(parse_i32("5 ", i));
    CHECK_FALSE(parse_i32("0x10", i));
    CHECK(i == 7);

    float f = 1.0f;
    CHECK(parse_decimal("65", f));
    CHECK(f == 65.0f);
    CHECK(parse_decimal("65.5", f));
    CHECK(f == 65.5f);
    CHECK(parse_decimal("-0.25", f));
    CHECK(f == -0.25f);
    CHECK(parse_decimal(".5", f));
    CHECK(f == 0.5f);
    CHECK(parse_decimal("7.", f));
    CHECK(f == 7.0f);
    f = 1.0f;
    CHECK_FALSE(parse_decimal("", f));
    CHECK_FALSE(parse_decimal(".", f));
    CHECK_FALSE(parse_decimal("1.2.3", f));
    CHECK_FALSE(parse_decimal("1e3", f));
    CHECK_FALSE(parse_decimal("1,5", f));
    CHECK_FALSE(parse_decimal(".nan", f));
    CHECK_FALSE(parse_decimal("1234567890123456", f)); // 16 digits
    CHECK(f == 1.0f);

    std::uint32_t a = 0;
    CHECK(parse_ipv4("192.168.4.10", a));
    CHECK(a == 0xC0A8040Au);
    CHECK(parse_ipv4("0.0.0.0", a));
    CHECK(a == 0u);
    CHECK(parse_ipv4("255.255.255.255", a));
    CHECK(a == 0xFFFFFFFFu);
    CHECK_FALSE(parse_ipv4("256.1.1.1", a));
    CHECK_FALSE(parse_ipv4("1.2.3", a));
    CHECK_FALSE(parse_ipv4("1.2.3.4.5", a));
    CHECK_FALSE(parse_ipv4("1..3.4", a));
    CHECK_FALSE(parse_ipv4("1.2.3.4 ", a));
    CHECK_FALSE(parse_ipv4("0001.2.3.4", a));
    CHECK_FALSE(parse_ipv4("host", a));
}

TEST_CASE("Sections, comments, flow maps and quoting", "[config]") {
    ErrorList errors;
    ConfigFile file(errors);
    const std::string text = "# a comment\n"
                             "\n"
                             "a:\n"
                             "  one: 1   # trailing comment\r\n"
                             "  text: three words\n"
                             "b: {two: 2, quoted: \"7\"}\n"
                             "empty:\n";
    const auto status = parse(file, text);
    INFO(all_errors(errors));
    REQUIRE(status.is_ok());

    std::uint32_t one = 0, two = 0, quoted = 0;
    char words[32] = {};
    CHECK(file.get_u32("a.one", 0, 10, one));
    CHECK(file.get_string("a.text", words, sizeof words));
    CHECK(file.get_u32("b.two", 0, 10, two));
    CHECK(file.get_u32("b.quoted", 0, 10, quoted));
    CHECK(one == 1);
    CHECK(std::string(words) == "three words");
    CHECK(two == 2);
    CHECK(quoted == 7);
    CHECK(file.has("a.one"));
    CHECK_FALSE(file.has("a.two"));
    CHECK_FALSE(file.has("empty.x"));

    // "empty:" is a section with no settings: fine once something asks.
    std::uint32_t x = 3;
    CHECK(file.get_u32("empty.x", 0, 9, x));
    CHECK(x == 3);
    CHECK(file.check_unused());
    CHECK(errors.empty());
}

TEST_CASE("An empty or comment-only file has no settings", "[config]") {
    for (const char *text : {"", "# only a comment\n", "\n\n", "---\n"}) {
        ErrorList errors;
        ConfigFile file(errors);
        INFO(text);
        CHECK(parse(file, text).is_ok());
        std::uint32_t v = 5;
        CHECK(file.get_u32("a.b", 0, 9, v));
        CHECK(v == 5);
        CHECK(file.check_unused());
        CHECK(errors.empty());
    }
}

TEST_CASE("A file that isn't a map of sections is rejected", "[config]") {
    // YAML text and the error it gives.
    const std::pair<const char *, const char *> cases[] = {
        {"just text\n", "config:1: expected sections, like 'network:', at the top level"},
        {"- 1\n- 2\n", "config:1: expected sections, like 'network:', at the top level"},
        {"a: 5\n", "config:1: a: expected settings under it, like '  port: 5005'"},
        {"a: [1, 2]\n", "config:1: a: expected settings under it, like '  port: 5005'"},
        {"a:\n  x: 1\na:\n  y: 2\n", "config:3: section 'a' appears again (first on line 1)"},
        {"a:\n  x: 1\n  x: 2\n", "config:3: a.x is set again (first on line 2)"},
        {"a: {x: 1}\n---\nb: {y: 2}\n", "only one YAML document is allowed"},
    };
    for (const auto &[text, error] : cases) {
        ErrorList errors;
        ConfigFile file(errors);
        INFO(text);
        CHECK(parse(file, text).error() == EINVAL);
        INFO(all_errors(errors));
        CHECK(first_error(errors).find(error) != std::string::npos);
    }
}

TEST_CASE("A YAML syntax error names the line", "[config]") {
    ErrorList errors;
    errors.set_source("bad.yaml");
    ConfigFile file(errors);
    CHECK(parse(file, "a:\n  x: 1\n  y: [1, 2\n").error() == EINVAL);
    INFO(all_errors(errors));
    REQUIRE(errors.count() == 1);
    CHECK(first_error(errors).find("bad.yaml:") == 0);
    CHECK(first_error(errors).find("YAML syntax error") != std::string::npos);

    // Nothing is available after a syntax error.
    std::uint32_t x = 9;
    CHECK(file.get_u32("a.x", 0, 9, x));
    CHECK(x == 9);
    CHECK(file.check_unused());

    // The reader works again on the next parse.
    errors.clear();
    REQUIRE(parse(file, "a: {x: 4}\n").is_ok());
    CHECK(file.get_u32("a.x", 0, 9, x));
    CHECK(x == 4);
}

TEST_CASE("Absent settings keep the default", "[config]") {
    ErrorList errors;
    ConfigFile file(errors);
    REQUIRE(parse(file, "s:\n  other: 1\n").is_ok());

    std::uint32_t u = 42;
    std::int32_t i = -7;
    float f = 1.5f;
    bool b = true;
    char text[8] = "dflt";
    std::uint32_t list[4] = {9, 9, 9, 9};
    std::size_t count = 3;
    CHECK(file.get_u32("s.u", 0, 100, u));
    CHECK(file.get_i32("s.i", -10, 10, i));
    CHECK(file.get_decimal("s.f", 0.0f, 2.0f, f));
    CHECK(file.get_bool("t.b", b)); // a section that isn't there either
    CHECK(file.get_string("s.text", text, sizeof text));
    CHECK(file.get_ipv4_list("s.l", list, 4, count));
    CHECK(u == 42);
    CHECK(i == -7);
    CHECK(f == 1.5f);
    CHECK(b);
    CHECK(std::string(text) == "dflt");
    CHECK(count == 3);
    CHECK(errors.empty());
}

TEST_CASE("Typed getters read good values", "[config]") {
    ErrorList errors;
    ConfigFile file(errors);
    REQUIRE(parse(file, "s:\n"
                        "  u: 0x34\n"
                        "  i: -628\n"
                        "  f: 65.5\n"
                        "  t1: true\n  t2: True\n  t3: TRUE\n"
                        "  f1: false\n  f2: False\n  f3: FALSE\n"
                        "  text: /dev/i2c-0\n"
                        "  l: [192.168.4.10, 10.0.0.1, 127.0.0.1]\n"
                        "  block:\n    - 10.0.0.2\n"
                        "  empty_list: []\n"
                        "  null_list:\n")
                .is_ok());

    std::uint32_t u = 0;
    CHECK(file.get_u32("s.u", 0, 0x7f, u));
    CHECK(u == 0x34);
    std::int32_t i = 0;
    CHECK(file.get_i32("s.i", -1000, 1000, i));
    CHECK(i == -628);
    float f = 0.0f;
    CHECK(file.get_decimal("s.f", 10.0f, 500.0f, f));
    CHECK(f == 65.5f);
    for (const char *name : {"s.t1", "s.t2", "s.t3"}) {
        bool b = false;
        CHECK(file.get_bool(name, b));
        CHECK(b);
    }
    for (const char *name : {"s.f1", "s.f2", "s.f3"}) {
        bool b = true;
        CHECK(file.get_bool(name, b));
        CHECK_FALSE(b);
    }
    char text[16] = {};
    CHECK(file.get_string("s.text", text, sizeof text));
    CHECK(std::string(text) == "/dev/i2c-0");

    std::uint32_t list[4] = {};
    std::size_t count = 0;
    CHECK(file.get_ipv4_list("s.l", list, 4, count));
    REQUIRE(count == 3);
    CHECK(list[0] == 0xC0A8040Au);
    CHECK(list[1] == 0x0A000001u);
    CHECK(list[2] == 0x7F000001u);
    CHECK(file.get_ipv4_list("s.block", list, 4, count));
    CHECK(count == 1);
    CHECK(list[0] == 0x0A000002u);
    count = 5;
    CHECK(file.get_ipv4_list("s.empty_list", list, 4, count));
    CHECK(count == 0);
    count = 5;
    CHECK(file.get_ipv4_list("s.null_list", list, 4, count));
    CHECK(count == 0);

    CHECK(file.check_unused());
    CHECK(errors.empty());
}

TEST_CASE("Typed getters reject bad values and keep the default", "[config]") {
    ErrorList errors;
    errors.set_source("x.yaml");
    ConfigFile file(errors);
    REQUIRE(parse(file, "s:\n"                                    // 1
                        "  u_range: 3000\n"                       // 2
                        "  u_text: fast\n"                        // 3
                        "  u_neg: -1\n"                           // 4
                        "  i_range: -2000\n"                      // 5
                        "  f_text: 6,5\n"                         // 6
                        "  f_range: 0.5\n"                        // 7
                        "  b: yes\n"                              // 8
                        "  text: toolong\n"                       // 9
                        "  l: [1.2.3.4, x]\n"                     // 10
                        "  l_many: [1.1.1.1, 2.2.2.2, 3.3.3.3]\n" // 11
                        "  empty:\n"                              // 12
                        "  nested: {a: 1}\n"                      // 13
                        "  l_scalar: 1.2.3.4\n")                  // 14
                .is_ok());

    std::uint32_t u = 1500;
    CHECK_FALSE(file.get_u32("s.u_range", 500, 2500, u));
    CHECK_FALSE(file.get_u32("s.u_text", 0, 10, u));
    CHECK_FALSE(file.get_u32("s.u_neg", 0, 10, u));
    CHECK(u == 1500);
    std::int32_t i = 5;
    CHECK_FALSE(file.get_i32("s.i_range", -1000, 1000, i));
    CHECK(i == 5);
    float f = 65.0f;
    CHECK_FALSE(file.get_decimal("s.f_text", 0.0f, 100.0f, f));
    CHECK_FALSE(file.get_decimal("s.f_range", 10.0f, 500.0f, f));
    CHECK(f == 65.0f);
    bool b = true;
    CHECK_FALSE(file.get_bool("s.b", b));
    CHECK(b);
    char text[5] = "dflt";
    CHECK_FALSE(file.get_string("s.text", text, sizeof text));
    CHECK(std::string(text) == "dflt");
    std::uint32_t list[2] = {};
    std::size_t count = 1;
    CHECK_FALSE(file.get_ipv4_list("s.l", list, 2, count));
    CHECK_FALSE(file.get_ipv4_list("s.l_many", list, 2, count));
    CHECK(count == 1);
    std::uint32_t e = 7;
    CHECK_FALSE(file.get_u32("s.empty", 0, 10, e));
    CHECK_FALSE(file.get_u32("s.nested", 0, 10, e));
    CHECK(e == 7);
    CHECK_FALSE(file.get_ipv4_list("s.l_scalar", list, 2, count));

    INFO(all_errors(errors));
    REQUIRE(errors.count() == 13);
    const char *expected[] = {
        "x.yaml:2: s.u_range: 3000 is out of range 500..2500",
        "x.yaml:3: s.u_text: 'fast' is not a whole number >= 0",
        "x.yaml:4: s.u_neg: '-1' is not a whole number >= 0",
        "x.yaml:5: s.i_range: -2000 is out of range -1000..1000",
        "x.yaml:6: s.f_text: '6,5' is not a decimal number",
        "x.yaml:7: s.f_range: 0.5 is out of range 10..500",
        "x.yaml:8: s.b: 'yes' is not true or false",
        "x.yaml:9: s.text: longer than 4 characters",
        "x.yaml:10: s.l: 'x' is not an IPv4 address",
        "x.yaml:11: s.l_many: more than 2 addresses",
        "x.yaml:12: s.empty: missing value",
        "x.yaml:13: s.nested: expected a single value, not a list or map",
        "x.yaml:14: s.l_scalar: expected a list, like [192.168.4.2]",
    };
    for (std::size_t n = 0; n < sizeof expected / sizeof expected[0]; ++n) {
        CHECK(std::string(errors.message(n)) == expected[n]);
    }
    CHECK(file.check_unused()); // every setting was asked for
}

TEST_CASE("Unknown sections and settings are reported", "[config]") {
    ErrorList errors;
    errors.set_source("y.yaml");
    ConfigFile file(errors);
    REQUIRE(parse(file, "s:\n  known: 1\n  centre: 1500\nother:\n  x: 1\n").is_ok());
    std::uint32_t known = 0;
    CHECK(file.get_u32("s.known", 0, 9, known));
    CHECK_FALSE(file.check_unused());
    INFO(all_errors(errors));
    REQUIRE(errors.count() == 2);
    CHECK(std::string(errors.message(0)) == "y.yaml:3: unknown setting 's.centre'");
    CHECK(std::string(errors.message(1)) == "y.yaml:4: unknown section 'other'");
}

TEST_CASE("Error list keeps the first messages and counts the rest", "[config]") {
    ErrorList errors;
    errors.set_source("z.yaml");
    for (unsigned n = 1; n <= ErrorList::kMaxErrors + 3; ++n) {
        errors.add(n, "error %u", n);
    }
    CHECK(errors.count() == ErrorList::kMaxErrors + 3);
    CHECK(errors.kept() == ErrorList::kMaxErrors);
    CHECK(std::string(errors.message(0)) == "z.yaml:1: error 1");
    errors.add(0, "no line");
    CHECK(errors.count() == ErrorList::kMaxErrors + 4);

    // Long messages are cut, not overrun.
    ErrorList more;
    more.add(0, "%s", std::string(500, 'x').c_str());
    CHECK(std::strlen(more.message(0)) == ErrorList::kMaxLength - 1);

    more.clear();
    CHECK(more.empty());
}

TEST_CASE("An oversized text is an error", "[config]") {
    ErrorList errors;
    ConfigFile file(errors);
    CHECK(parse(file, std::string(ConfigFile::kMaxFileSize + 1, '#')).error() == EFBIG);
    CHECK(errors.count() == 1);

    // Exactly the maximum size is fine.
    errors.clear();
    std::string full = "a: {b: 1}\n#";
    full.resize(ConfigFile::kMaxFileSize, '#');
    CHECK(parse(file, full).is_ok());
    CHECK(file.has("a.b"));
}

TEST_CASE("Loading a file", "[config]") {
    TempFile conf("motor:\n  speed: 12\n");
    ErrorList errors;
    ConfigFile file(errors);
    REQUIRE(file.load_file(conf.path()).is_ok());
    std::uint32_t speed = 0;
    CHECK(file.get_u32("motor.speed", 0, 100, speed));
    CHECK(speed == 12);

    // Errors name the file and line.
    CHECK_FALSE(file.get_u32("motor.speed", 0, 5, speed));
    CHECK(first_error(errors) ==
          std::string(conf.path()) + ":2: motor.speed: 12 is out of range 0..5");
}

TEST_CASE("Loading a missing or oversized file", "[config]") {
    ErrorList errors;
    ConfigFile file(errors);
    CHECK(file.load_file("/nonexistent/drive.yaml").error() == ENOENT);
    CHECK(first_error(errors).find("/nonexistent/drive.yaml: can't open: ") == 0);

    TempFile big(std::string(ConfigFile::kMaxFileSize + 1, '#'));
    errors.clear();
    CHECK(file.load_file(big.path()).error() == EFBIG);
    CHECK(first_error(errors).find("larger than 16384 bytes") != std::string::npos);
}
