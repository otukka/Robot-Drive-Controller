// The Linux HAL implementations, without hardware: SysfsPwm against a
// temporary directory laid out like /sys/class/pwm, and LinuxI2cBus against
// paths that aren't I²C adapters.

#include "hal/linux_i2c_bus.h"
#include "hal/sysfs_pwm.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace drive::hal;
namespace fs = std::filesystem;

namespace {

// A temporary sysfs-like tree, removed again at the end of the test.
class FakeSysfs {
  public:
    FakeSysfs() {
        std::string tmpl = (fs::temp_directory_path() / "drive-hal-XXXXXX").string();
        REQUIRE(::mkdtemp(tmpl.data()) != nullptr);
        root_ = tmpl;
    }
    ~FakeSysfs() {
        std::error_code ec;
        fs::remove_all(root_, ec);
    }

    // pwmchip<chip> with npwm and empty export/unexport files.
    void add_chip(unsigned chip, unsigned npwm) {
        const fs::path dir = chip_dir(chip);
        fs::create_directories(dir);
        write(dir / "npwm", std::to_string(npwm) + "\n");
        write(dir / "export", "");
        write(dir / "unexport", "");
    }
    // pwmchip<chip>/pwm<channel> with its attributes, as after an export.
    void add_exported_channel(unsigned chip, unsigned channel) {
        const fs::path dir = channel_dir(chip, channel);
        fs::create_directories(dir);
        write(dir / "period", "0\n");
        write(dir / "duty_cycle", "0\n");
        write(dir / "enable", "0\n");
    }

    std::string root() const {
        return root_.string();
    }
    fs::path chip_dir(unsigned chip) const {
        return root_ / ("pwmchip" + std::to_string(chip));
    }
    fs::path channel_dir(unsigned chip, unsigned channel) const {
        return chip_dir(chip) / ("pwm" + std::to_string(channel));
    }

    // The file up to its first newline. A regular file isn't truncated by a
    // write at offset 0, so a shorter value leaves old bytes after its '\n'.
    static std::string first_line(const fs::path &path) {
        std::ifstream in(path);
        std::string line;
        std::getline(in, line);
        return line;
    }
    static std::string contents(const fs::path &path) {
        std::ifstream in(path);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

  private:
    static void write(const fs::path &path, const std::string &text) {
        std::ofstream(path) << text;
    }
    fs::path root_;
};

} // namespace

TEST_CASE("SysfsPwm: writes period, duty and enable as sysfs lines") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);
    sysfs.add_exported_channel(0, 0);

    SysfsPwm pwm(sysfs.root().c_str());
    REQUIRE(pwm.open(0, 0).is_ok());
    CHECK(pwm.is_open());
    // Already exported: export isn't written.
    CHECK(FakeSysfs::contents(sysfs.chip_dir(0) / "export").empty());

    REQUIRE(pwm.set_period_ns(20000000).is_ok());
    REQUIRE(pwm.set_duty_ns(1500000).is_ok());
    REQUIRE(pwm.set_enabled(true).is_ok());
    const fs::path ch = sysfs.channel_dir(0, 0);
    CHECK(FakeSysfs::contents(ch / "period") == "20000000\n");
    CHECK(FakeSysfs::contents(ch / "duty_cycle") == "1500000\n");
    CHECK(FakeSysfs::contents(ch / "enable") == "1\n");

    // Later writes replace the value from the start of the attribute.
    REQUIRE(pwm.set_duty_ns(1100000).is_ok());
    REQUIRE(pwm.set_enabled(false).is_ok());
    CHECK(FakeSysfs::first_line(ch / "duty_cycle") == "1100000");
    CHECK(FakeSysfs::first_line(ch / "enable") == "0");
}

TEST_CASE("SysfsPwm: open exports the channel when it isn't exported") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);

    SysfsPwm pwm(sysfs.root().c_str());
    // Nothing creates pwm2 in a plain directory, so the open fails after
    // the export write. In sysfs the kernel creates it during that write.
    CHECK(pwm.open(0, 2).error() == ENOENT);
    CHECK_FALSE(pwm.is_open());
    CHECK(FakeSysfs::contents(sysfs.chip_dir(0) / "export") == "2\n");
}

TEST_CASE("SysfsPwm: missing chip and out-of-range channel") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);
    sysfs.add_exported_channel(0, 3);

    SysfsPwm pwm(sysfs.root().c_str());
    CHECK(pwm.open(1, 0).error() == ENOENT); // no pwmchip1: module not loaded
    CHECK(pwm.open(0, 4).error() == EINVAL); // npwm is 4
    CHECK(FakeSysfs::contents(sysfs.chip_dir(0) / "export").empty());
    CHECK(pwm.open(0, 3).is_ok());
}

TEST_CASE("SysfsPwm: a bad npwm reads as EIO") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);
    std::ofstream(sysfs.chip_dir(0) / "npwm") << "four\n";

    SysfsPwm pwm(sysfs.root().c_str());
    CHECK(pwm.open(0, 0).error() == EIO);
}

TEST_CASE("SysfsPwm: a missing attribute fails the open and closes the rest") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);
    sysfs.add_exported_channel(0, 0);
    fs::remove(sysfs.channel_dir(0, 0) / "enable");

    SysfsPwm pwm(sysfs.root().c_str());
    CHECK(pwm.open(0, 0).error() == ENOENT);
    CHECK_FALSE(pwm.is_open());
    CHECK(pwm.set_period_ns(20000000).error() == EBADF);
}

TEST_CASE("SysfsPwm: calls before open or after close fail with EBADF") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);
    sysfs.add_exported_channel(0, 0);

    SysfsPwm pwm(sysfs.root().c_str());
    CHECK(pwm.set_period_ns(20000000).error() == EBADF);
    CHECK(pwm.set_duty_ns(1500000).error() == EBADF);
    CHECK(pwm.set_enabled(true).error() == EBADF);

    REQUIRE(pwm.open(0, 0).is_ok());
    pwm.close();
    CHECK_FALSE(pwm.is_open());
    CHECK(pwm.set_enabled(true).error() == EBADF);
    // Closing leaves the output as it was.
    CHECK(FakeSysfs::contents(sysfs.channel_dir(0, 0) / "enable") == "0\n");
}

TEST_CASE("LinuxI2cBus: open errors and calls on a closed bus") {
    LinuxI2cBus bus;
    CHECK_FALSE(bus.is_open());
    CHECK(bus.open("/nonexistent/i2c-0").error() == ENOENT);
    CHECK(bus.open(nullptr).error() == EINVAL);

    std::uint8_t buf[2];
    CHECK(bus.read_register(0x34, 0x00, buf, 2).error() == EBADF);
    CHECK(bus.write_register(0x34, 0x00, buf, 2).error() == EBADF);
}

TEST_CASE("LinuxI2cBus: argument checks come before the device") {
    LinuxI2cBus bus;
    std::uint8_t buf[kMaxI2cTransferSize + 1] = {};
    CHECK(bus.read_register(0x80, 0x00, buf, 1).error() == EINVAL);
    CHECK(bus.read_register(0x34, 0x00, buf, 0).error() == EINVAL);
    CHECK(bus.read_register(0x34, 0x00, buf, sizeof buf).error() == EMSGSIZE);
    CHECK(bus.write_register(0x34, 0x00, nullptr, 1).error() == EINVAL);
    CHECK(bus.write_register(0x34, 0x00, buf, sizeof buf).error() == EMSGSIZE);
}

TEST_CASE("LinuxI2cBus: a node that isn't an I2C adapter fails the ioctl") {
    LinuxI2cBus bus;
    REQUIRE(bus.open("/dev/null").is_ok());
    CHECK(bus.is_open());

    std::uint8_t buf[2];
    // /dev/null doesn't implement I2C_RDWR.
    CHECK(bus.read_register(0x34, 0x00, buf, 2).error() == ENOTTY);
    CHECK(bus.write_register(0x34, 0x00, buf, 2).error() == ENOTTY);

    bus.close();
    CHECK_FALSE(bus.is_open());
}

TEST_CASE("SysfsPwm: copies the root, and rejects one that is too long") {
    FakeSysfs sysfs;
    sysfs.add_chip(0, 4);
    sysfs.add_exported_channel(0, 0);

    std::string root = sysfs.root();
    SysfsPwm pwm(root.c_str());
    root.assign(root.size(), 'x'); // the caller's string may change or go away
    CHECK(pwm.open(0, 0).is_ok());

    SysfsPwm too_long(std::string(SysfsPwm::kMaxRootSize, 'a').c_str());
    CHECK(too_long.open(0, 0).error() == ENAMETOOLONG);
}
