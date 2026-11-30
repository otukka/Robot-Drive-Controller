// MotorDriver against FakeI2cBus: the exact bytes of each register
// write, clamping, wheel mapping and polarity, stop(), the supply check, and
// retries and error counting when the bus fails.

#include "drivers/hiwonder_registers.h"
#include "drivers/motor_driver.h"
#include "fakes/fake_i2c_bus.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <climits>
#include <cstdint>
#include <vector>

using drive::drivers::check_config;
using drive::drivers::EncoderTotals;
using drive::drivers::MotorDriver;
using drive::drivers::MotorDriverConfig;
using drive::fakes::FakeI2cBus;
using drive::fakes::I2cTransaction;
namespace hiwonder = drive::drivers::hiwonder;

using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint8_t kAddr = 0x34;

// Records the pauses instead of sleeping.
std::vector<std::uint32_t> g_sleeps;
void record_sleep(std::uint32_t us) {
    g_sleeps.push_back(us);
}

struct Rig {
    explicit Rig(const MotorDriverConfig &config = MotorDriverConfig{})
        : driver(bus, config, record_sleep) {
        bus.add_device(config.address);
        g_sleeps.clear();
    }
    // init() and forget its transactions.
    void ready() {
        REQUIRE(driver.init().is_ok());
        bus.clear_transactions();
    }
    const I2cTransaction &only() const {
        REQUIRE(bus.transactions().size() == 1);
        return bus.transactions()[0];
    }

    FakeI2cBus bus;
    MotorDriver driver;
};

void check_write(const I2cTransaction &t, std::uint8_t reg, const Bytes &data) {
    CHECK(t.kind == I2cTransaction::Kind::Write);
    CHECK(t.address == kAddr);
    CHECK(t.reg == reg);
    CHECK(t.data == data);
    CHECK(t.error == 0);
}

Bytes le32(std::int32_t v) {
    const auto u = static_cast<std::uint32_t>(v);
    return {static_cast<std::uint8_t>(u), static_cast<std::uint8_t>(u >> 8),
            static_cast<std::uint8_t>(u >> 16), static_cast<std::uint8_t>(u >> 24)};
}

} // namespace

TEST_CASE("Hiwonder registers: little-endian decoding") {
    const std::uint8_t supply[2] = {0x7a, 0x10};
    CHECK(hiwonder::decode_u16_le(supply) == 4218);
    const std::uint8_t neg[4] = {0xfe, 0xff, 0xff, 0xff};
    CHECK(hiwonder::decode_i32_le(neg) == -2);
    const std::uint8_t big[4] = {0x78, 0x56, 0x34, 0x12};
    CHECK(hiwonder::decode_i32_le(big) == 0x12345678);
}

TEST_CASE("MotorDriver: init stops first, then sets motor type and polarity") {
    Rig rig;
    CHECK_FALSE(rig.driver.initialised());
    REQUIRE(rig.driver.init().is_ok());
    CHECK(rig.driver.initialised());

    const auto &t = rig.bus.transactions();
    REQUIRE(t.size() == 3);
    check_write(t[0], 0x33, {0, 0, 0, 0});
    check_write(t[1], 0x14, {3});
    check_write(t[2], 0x15, {0});
    CHECK(g_sleeps == std::vector<std::uint32_t>{5000, 5000, 5000});
}

TEST_CASE("MotorDriver: init writes the configured type and polarity") {
    MotorDriverConfig config;
    config.motor_type = hiwonder::kMotorTypeN20;
    config.encoder_polarity = 1;
    config.init_gap_us = 0;
    Rig rig(config);
    REQUIRE(rig.driver.init().is_ok());

    const auto &t = rig.bus.transactions();
    REQUIRE(t.size() == 3);
    check_write(t[1], 0x14, {2});
    check_write(t[2], 0x15, {1});
    CHECK(g_sleeps.empty());
}

TEST_CASE("MotorDriver: a bad config fails init with no bus traffic") {
    const auto rejects = [](MotorDriverConfig config) {
        CHECK(check_config(config) != nullptr);
        Rig rig(config);
        CHECK(rig.driver.init().error() == EINVAL);
        CHECK_FALSE(rig.driver.initialised());
        CHECK(rig.bus.transactions().empty());
    };

    CHECK(check_config(MotorDriverConfig{}) == nullptr);

    MotorDriverConfig c;
    c.left_channel = 4;
    rejects(c);
    c = {};
    c.right_channel = c.left_channel;
    rejects(c);
    c = {};
    c.max_speed = 0;
    rejects(c);
    c = {};
    c.max_speed = 128;
    rejects(c);
    c = {};
    c.encoder_polarity = 2;
    rejects(c);
    c = {};
    c.retries = 11;
    rejects(c);
    c = {};
    c.address = 0x80;
    rejects(c);
}

TEST_CASE("MotorDriver: speeds need init, stop doesn't") {
    Rig rig;
    CHECK(rig.driver.set_wheel_speeds(10, 10).error() == ENODEV);
    CHECK(rig.bus.transactions().empty());

    REQUIRE(rig.driver.stop().is_ok());
    check_write(rig.only(), 0x33, {0, 0, 0, 0});
}

TEST_CASE("MotorDriver: wheel speeds map to channels with polarity") {
    SECTION("defaults: left M1 reversed, right M3") {
        Rig rig;
        rig.ready();
        REQUIRE(rig.driver.set_wheel_speeds(10, 20).is_ok());
        check_write(rig.only(), 0x33, {0xF6, 0, 20, 0}); // -10, 0, +20, 0
        CHECK(rig.driver.commanded().left == 10);
        CHECK(rig.driver.commanded().right == 20);
        CHECK_FALSE(rig.driver.last_command_clamped());
    }
    SECTION("reverse driving flips both bytes") {
        Rig rig;
        rig.ready();
        REQUIRE(rig.driver.set_wheel_speeds(-10, -20).is_ok());
        check_write(rig.only(), 0x33, {10, 0, 0xEC, 0});
    }
    SECTION("other channels, no reversal") {
        MotorDriverConfig config;
        config.left_channel = 3;
        config.right_channel = 1;
        config.left_reversed = false;
        config.right_reversed = false;
        Rig rig(config);
        rig.ready();
        REQUIRE(rig.driver.set_wheel_speeds(5, -7).is_ok());
        check_write(rig.only(), 0x33, {0, 0xF9, 0, 5});
    }
    SECTION("right reversed only") {
        MotorDriverConfig config;
        config.left_reversed = false;
        config.right_reversed = true;
        Rig rig(config);
        rig.ready();
        REQUIRE(rig.driver.set_wheel_speeds(5, 5).is_ok());
        check_write(rig.only(), 0x33, {5, 0, 0xFB, 0});
    }
}

TEST_CASE("MotorDriver: speeds are clamped to max_speed") {
    Rig rig;
    rig.ready();

    REQUIRE(rig.driver.set_wheel_speeds(200, -51).is_ok());
    check_write(rig.only(), 0x33, {0xCE, 0, 0xCE, 0}); // -50 (reversed), -50
    CHECK(rig.driver.commanded().left == 50);
    CHECK(rig.driver.commanded().right == -50);
    CHECK(rig.driver.last_command_clamped());

    rig.bus.clear_transactions();
    REQUIRE(rig.driver.set_wheel_speeds(50, -50).is_ok());
    check_write(rig.only(), 0x33, {0xCE, 0, 0xCE, 0});
    CHECK_FALSE(rig.driver.last_command_clamped());

    rig.bus.clear_transactions();
    REQUIRE(rig.driver.set_wheel_speeds(INT_MIN, INT_MAX).is_ok());
    check_write(rig.only(), 0x33, {50, 0, 50, 0});
    CHECK(rig.driver.last_command_clamped());
}

TEST_CASE("MotorDriver: max_speed 127 uses the full int8 range") {
    MotorDriverConfig config;
    config.max_speed = 127;
    Rig rig(config);
    rig.ready();
    REQUIRE(rig.driver.set_wheel_speeds(1000, -1000).is_ok());
    check_write(rig.only(), 0x33, {0x81, 0, 0x81, 0}); // -127, -127
}

TEST_CASE("MotorDriver: stop writes zero to all four motors") {
    Rig rig;
    rig.ready();
    REQUIRE(rig.driver.set_wheel_speeds(200, 30).is_ok());
    rig.bus.clear_transactions();

    REQUIRE(rig.driver.stop().is_ok());
    check_write(rig.only(), 0x33, {0, 0, 0, 0});
    CHECK(rig.driver.commanded().left == 0);
    CHECK(rig.driver.commanded().right == 0);
    CHECK_FALSE(rig.driver.last_command_clamped());
    CHECK(rig.bus.registers(kAddr, 0x33, 4) == Bytes{0, 0, 0, 0});
}

TEST_CASE("MotorDriver: encoder totals per wheel, with polarity") {
    Rig rig;
    Bytes regs;
    for (const std::int32_t v : {-1000, 111, 2000, 222}) { // M1..M4
        const Bytes b = le32(v);
        regs.insert(regs.end(), b.begin(), b.end());
    }
    rig.bus.set_registers(kAddr, 0x3C, regs);

    EncoderTotals totals;
    REQUIRE(rig.driver.read_encoder_totals(totals).is_ok());
    CHECK(totals.left == 1000); // M1, reversed
    CHECK(totals.right == 2000);

    const I2cTransaction &t = rig.only();
    CHECK(t.kind == I2cTransaction::Kind::Read);
    CHECK(t.reg == 0x3C);
    CHECK(t.data.size() == 16);
}

TEST_CASE("MotorDriver: reversed encoder totals wrap as int32") {
    Rig rig;
    rig.bus.set_registers(kAddr, 0x3C, le32(INT32_MIN));
    EncoderTotals totals;
    REQUIRE(rig.driver.read_encoder_totals(totals).is_ok());
    CHECK(totals.left == INT32_MIN);

    rig.bus.set_registers(kAddr, 0x3C, le32(INT32_MAX));
    REQUIRE(rig.driver.read_encoder_totals(totals).is_ok());
    CHECK(totals.left == -INT32_MAX);
}

TEST_CASE("MotorDriver: encoder totals of all zero are valid") {
    Rig rig;
    EncoderTotals totals{5, 5};
    REQUIRE(rig.driver.read_encoder_totals(totals).is_ok());
    CHECK(totals.left == 0);
    CHECK(totals.right == 0);
    CHECK(rig.driver.errors().failed_attempts == 0);
}

TEST_CASE("MotorDriver: supply reading in mV") {
    Rig rig;
    rig.bus.set_registers(kAddr, 0x00, {0x7a, 0x10});
    std::uint16_t mv = 0;
    REQUIRE(rig.driver.read_supply_mv(mv).is_ok());
    CHECK(mv == 4218);
    CHECK(rig.driver.supply_mv() == 4218);
    CHECK_FALSE(rig.driver.supply_low()); // check off by default

    const I2cTransaction &t = rig.only();
    CHECK(t.kind == I2cTransaction::Kind::Read);
    CHECK(t.reg == 0x00);
    CHECK(t.data.size() == 2);
}

TEST_CASE("MotorDriver: supply below the threshold sets supply_low") {
    MotorDriverConfig config;
    config.min_supply_mv = 11000;
    Rig rig(config);
    std::uint16_t mv = 0;

    rig.bus.set_registers(kAddr, 0x00, {0xc7, 0x2e}); // 11975 mV
    REQUIRE(rig.driver.read_supply_mv(mv).is_ok());
    CHECK_FALSE(rig.driver.supply_low());

    rig.bus.set_registers(kAddr, 0x00, {0xf7, 0x2a}); // 10999 mV
    REQUIRE(rig.driver.read_supply_mv(mv).is_ok());
    CHECK(mv == 10999);
    CHECK(rig.driver.supply_low());

    rig.bus.set_registers(kAddr, 0x00, {0xf8, 0x2a}); // 11000 mV: not below
    REQUIRE(rig.driver.read_supply_mv(mv).is_ok());
    CHECK_FALSE(rig.driver.supply_low());
}

TEST_CASE("MotorDriver: 0 mV is a bus fault, retried, then EBADMSG") {
    MotorDriverConfig config;
    config.min_supply_mv = 11000;
    Rig rig(config);
    std::uint16_t mv = 0;

    rig.bus.set_registers(kAddr, 0x00, {0x00, 0x2a}); // 10752 mV: low
    REQUIRE(rig.driver.read_supply_mv(mv).is_ok());
    REQUIRE(rig.driver.supply_low());
    rig.bus.clear_transactions();

    rig.bus.set_sda_held_low(true);
    mv = 1234;
    CHECK(rig.driver.read_supply_mv(mv).error() == EBADMSG);
    CHECK(mv == 1234); // out untouched on failure
    CHECK(rig.driver.supply_mv() == 0);
    CHECK(rig.driver.supply_low()); // unchanged by a failed read
    CHECK(rig.bus.transactions().size() == 3);
    CHECK(rig.driver.errors().failed_attempts == 3);
    CHECK(rig.driver.errors().failed_operations == 1);
    CHECK(rig.driver.errors().last_error.error() == EBADMSG);
}

TEST_CASE("MotorDriver: a transient error is retried and succeeds") {
    Rig rig;
    rig.ready();
    rig.bus.errors().fail_next(EIO, 2);

    REQUIRE(rig.driver.set_wheel_speeds(10, 10).is_ok());
    const auto &t = rig.bus.transactions();
    REQUIRE(t.size() == 3);
    CHECK(t[0].error == EIO);
    CHECK(t[1].error == EIO);
    check_write(t[2], 0x33, {0xF6, 0, 10, 0});
    CHECK(rig.driver.errors().failed_attempts == 2);
    CHECK(rig.driver.errors().failed_operations == 0);
    CHECK(rig.driver.commanded().left == 10);
}

TEST_CASE("MotorDriver: a failed write is reported after the retries") {
    Rig rig;
    rig.ready();
    REQUIRE(rig.driver.set_wheel_speeds(10, 10).is_ok());
    rig.bus.clear_transactions();

    rig.bus.errors().fail_always(EIO);
    CHECK(rig.driver.set_wheel_speeds(200, 30).error() == EIO);
    CHECK(rig.bus.transactions().size() == 3);
    CHECK(rig.driver.errors().failed_attempts == 3);
    CHECK(rig.driver.errors().failed_operations == 1);
    CHECK(rig.driver.errors().last_error.error() == EIO);
    // commanded() and the clamp flag still describe the last successful write.
    CHECK(rig.driver.commanded().left == 10);
    CHECK(rig.driver.commanded().right == 10);
    CHECK_FALSE(rig.driver.last_command_clamped());

    CHECK(rig.driver.stop().error() == EIO);
    CHECK(rig.driver.errors().failed_operations == 2);

    EncoderTotals totals;
    CHECK(rig.driver.read_encoder_totals(totals).error() == EIO);
    CHECK(rig.driver.errors().failed_operations == 3);
    CHECK(rig.driver.errors().failed_attempts == 9);
}

TEST_CASE("MotorDriver: a stuck bus (ETIMEDOUT) is not retried") {
    Rig rig;
    rig.ready();
    rig.bus.errors().fail_always(ETIMEDOUT);
    CHECK(rig.driver.stop().error() == ETIMEDOUT);
    CHECK(rig.bus.transactions().size() == 1);
    CHECK(rig.driver.errors().failed_attempts == 1);
    CHECK(rig.driver.errors().failed_operations == 1);
}

TEST_CASE("MotorDriver: retries = 0 tries once") {
    MotorDriverConfig config;
    config.retries = 0;
    Rig rig(config);
    rig.bus.errors().fail_always(EIO);
    CHECK(rig.driver.stop().error() == EIO);
    CHECK(rig.bus.transactions().size() == 1);
}

TEST_CASE("MotorDriver: no device at the address gives ENXIO") {
    Rig rig;
    rig.ready();
    rig.bus.remove_device(kAddr);
    CHECK(rig.driver.init().error() == ENXIO);
    CHECK_FALSE(rig.driver.initialised());     // a failed re-init clears it
    CHECK(rig.bus.transactions().size() == 3); // the first stop(), retried
    CHECK(rig.driver.set_wheel_speeds(10, 10).error() == ENODEV);
}

namespace {

// Passes everything to a FakeI2cBus, except that writes to one register fail.
class FailOneRegister final : public drive::hal::I2cBus {
  public:
    FailOneRegister(FakeI2cBus &inner, std::uint8_t reg) : inner_(inner), reg_(reg) {
    }
    drive::hal::Status write_register(std::uint8_t address, std::uint8_t reg,
                                      const std::uint8_t *data, std::size_t size) override {
        if (reg == reg_) {
            return drive::hal::Status::from_errno(EIO);
        }
        return inner_.write_register(address, reg, data, size);
    }
    drive::hal::Status read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                                     std::size_t size) override {
        return inner_.read_register(address, reg, out, size);
    }

  private:
    FakeI2cBus &inner_;
    std::uint8_t reg_;
};

} // namespace

TEST_CASE("MotorDriver: a failed init write leaves it uninitialised") {
    FakeI2cBus fake;
    fake.add_device(kAddr);
    FailOneRegister bus(fake, hiwonder::kRegMotorType);
    MotorDriver driver(bus, MotorDriverConfig{}, record_sleep);

    CHECK(driver.init().error() == EIO);
    CHECK_FALSE(driver.initialised());
    CHECK(driver.errors().failed_attempts == 3);
    CHECK(driver.errors().failed_operations == 1);
    // The opening stop() went through; nothing after the failed write did.
    REQUIRE(fake.transactions().size() == 1);
    check_write(fake.transactions()[0], 0x33, {0, 0, 0, 0});

    CHECK(driver.set_wheel_speeds(10, 10).error() == ENODEV);
    CHECK(fake.transactions().size() == 1);
}
