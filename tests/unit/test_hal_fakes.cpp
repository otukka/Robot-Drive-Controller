// The fakes in tests/unit/fakes/: recording, register files, error injection,
// the PWM range rules and the fake clock. Later tests rely on these
// behaving like the real hardware path.

#include "fakes/fake_clock.h"
#include "fakes/fake_i2c_bus.h"
#include "fakes/fake_pwm.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <vector>

using namespace drive;
using drive::fakes::FakeClock;
using drive::fakes::FakeI2cBus;
using drive::fakes::FakePwm;
using drive::fakes::I2cTransaction;
using drive::fakes::PwmCall;

using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint8_t kDriver = 0x34;

} // namespace

TEST_CASE("ErrorInjector: fail_next counts down, fail_always persists") {
    fakes::ErrorInjector e;
    CHECK(e.take().is_ok());

    e.fail_next(EIO, 2);
    CHECK(e.take().error() == EIO);
    CHECK(e.take().error() == EIO);
    CHECK(e.take().is_ok());

    e.fail_always(ETIMEDOUT);
    for (int i = 0; i < 5; ++i) {
        CHECK(e.take().error() == ETIMEDOUT);
    }
    e.clear();
    CHECK(e.take().is_ok());
}

TEST_CASE("FakeI2cBus: writes land in the register file and are recorded") {
    FakeI2cBus bus;
    bus.add_device(kDriver);

    const std::uint8_t speed[4] = {10, 0xF6, 0, 0}; // +10, -10
    REQUIRE(bus.write_register(kDriver, 0x33, speed, sizeof speed).is_ok());
    CHECK(bus.registers(kDriver, 0x33, 4) == Bytes{10, 0xF6, 0, 0});

    REQUIRE(bus.transactions().size() == 1);
    const I2cTransaction &t = bus.transactions()[0];
    CHECK(t.kind == I2cTransaction::Kind::Write);
    CHECK(t.address == kDriver);
    CHECK(t.reg == 0x33);
    CHECK(t.data == Bytes{10, 0xF6, 0, 0});
    CHECK(t.error == 0);

    // A register-only write is valid.
    REQUIRE(bus.write_register(kDriver, 0x00, nullptr, 0).is_ok());
    CHECK(bus.transactions().back().data.empty());

    bus.clear_transactions();
    CHECK(bus.transactions().empty());
}

TEST_CASE("FakeI2cBus: reads return the register file and are recorded") {
    FakeI2cBus bus;
    bus.add_device(kDriver);
    bus.set_registers(kDriver, 0x00, {0x7A, 0x10}); // 4218 mV
    CHECK(bus.transactions().empty());              // setup isn't recorded

    std::uint8_t buf[2] = {};
    REQUIRE(bus.read_register(kDriver, 0x00, buf, 2).is_ok());
    CHECK(buf[0] == 0x7A);
    CHECK(buf[1] == 0x10);

    REQUIRE(bus.transactions().size() == 1);
    const I2cTransaction &t = bus.transactions()[0];
    CHECK(t.kind == I2cTransaction::Kind::Read);
    CHECK(t.reg == 0x00);
    CHECK(t.data == Bytes{0x7A, 0x10});
}

TEST_CASE("FakeI2cBus: register addresses auto-increment and wrap") {
    FakeI2cBus bus;
    bus.add_device(kDriver);
    const std::uint8_t data[3] = {1, 2, 3};
    REQUIRE(bus.write_register(kDriver, 0xFE, data, 3).is_ok());
    CHECK(bus.registers(kDriver, 0xFE, 2) == Bytes{1, 2});
    CHECK(bus.registers(kDriver, 0x00, 1) == Bytes{3});

    std::uint8_t buf[3] = {};
    REQUIRE(bus.read_register(kDriver, 0xFE, buf, 3).is_ok());
    CHECK(Bytes(buf, buf + 3) == Bytes{1, 2, 3});
}

TEST_CASE("FakeI2cBus: no device at the address is a NACK (ENXIO)") {
    FakeI2cBus bus;
    std::uint8_t buf[2] = {0xAA, 0xAA};
    CHECK(bus.read_register(kDriver, 0x00, buf, 2).error() == ENXIO);
    const std::uint8_t v = 1;
    CHECK(bus.write_register(kDriver, 0x14, &v, 1).error() == ENXIO);

    REQUIRE(bus.transactions().size() == 2);
    CHECK(bus.transactions()[0].error == ENXIO);
    CHECK(bus.transactions()[0].data.empty());
    CHECK(bus.transactions()[1].error == ENXIO);
    CHECK(bus.transactions()[1].data == Bytes{1}); // what was attempted

    bus.add_device(kDriver);
    CHECK(bus.read_register(kDriver, 0x00, buf, 2).is_ok());
    bus.remove_device(kDriver);
    CHECK(bus.read_register(kDriver, 0x00, buf, 2).error() == ENXIO);
}

TEST_CASE("FakeI2cBus: injected errors fail the call and change nothing") {
    FakeI2cBus bus;
    bus.add_device(kDriver);
    bus.set_registers(kDriver, 0x33, {5, 5, 5, 5});

    bus.errors().fail_next(EIO);
    const std::uint8_t zero[4] = {};
    CHECK(bus.write_register(kDriver, 0x33, zero, 4).error() == EIO);
    CHECK(bus.registers(kDriver, 0x33, 4) == Bytes{5, 5, 5, 5});
    CHECK(bus.transactions().back().error == EIO);

    // The next call succeeds again.
    CHECK(bus.write_register(kDriver, 0x33, zero, 4).is_ok());
    CHECK(bus.registers(kDriver, 0x33, 4) == Bytes{0, 0, 0, 0});

    bus.errors().fail_always(ETIMEDOUT);
    std::uint8_t buf[4];
    CHECK(bus.read_register(kDriver, 0x33, buf, 4).error() == ETIMEDOUT);
    CHECK(bus.read_register(kDriver, 0x33, buf, 4).error() == ETIMEDOUT);
    bus.errors().clear();
    CHECK(bus.read_register(kDriver, 0x33, buf, 4).is_ok());
}

TEST_CASE("FakeI2cBus: SDA held low reads zeros and ACKs everything") {
    FakeI2cBus bus;
    bus.add_device(kDriver);
    bus.set_registers(kDriver, 0x00, {0x7A, 0x10});
    bus.set_sda(FakeI2cBus::Sda::HeldLow);

    std::uint8_t buf[2] = {0xAA, 0xAA};
    REQUIRE(bus.read_register(kDriver, 0x00, buf, 2).is_ok());
    CHECK(buf[0] == 0);
    CHECK(buf[1] == 0);
    CHECK(bus.transactions().back().data == Bytes{0, 0});

    // Even with no device at the address.
    REQUIRE(bus.read_register(0x50, 0x00, buf, 2).is_ok());

    // Writes "succeed" but have no effect.
    const std::uint8_t v[2] = {1, 2};
    REQUIRE(bus.write_register(kDriver, 0x00, v, 2).is_ok());
    bus.set_sda(FakeI2cBus::Sda::Released);
    CHECK(bus.registers(kDriver, 0x00, 2) == Bytes{0x7A, 0x10});
}

TEST_CASE("FakeI2cBus: argument checks match the real bus") {
    FakeI2cBus bus;
    bus.add_device(kDriver);
    std::uint8_t buf[hal::kMaxI2cTransferSize + 1] = {};

    CHECK(bus.read_register(0x80, 0x00, buf, 1).error() == EINVAL);
    CHECK(bus.read_register(kDriver, 0x00, buf, 0).error() == EINVAL);
    CHECK(bus.read_register(kDriver, 0x00, nullptr, 1).error() == EINVAL);
    CHECK(bus.read_register(kDriver, 0x00, buf, sizeof buf).error() == EMSGSIZE);
    CHECK(bus.read_register(kDriver, 0x00, buf, hal::kMaxI2cTransferSize).is_ok());

    CHECK(bus.write_register(0x80, 0x00, buf, 1).error() == EINVAL);
    CHECK(bus.write_register(kDriver, 0x00, nullptr, 1).error() == EINVAL);
    CHECK(bus.write_register(kDriver, 0x00, buf, sizeof buf).error() == EMSGSIZE);
    CHECK(bus.write_register(kDriver, 0x00, buf, hal::kMaxI2cTransferSize).is_ok());

    // Argument errors win over injected ones, and don't use them up.
    bus.errors().fail_next(EIO);
    CHECK(bus.read_register(kDriver, 0x00, buf, 0).error() == EINVAL);
    CHECK(bus.read_register(kDriver, 0x00, buf, 1).error() == EIO);

    // Every call is recorded, rejected ones too.
    CHECK(bus.transactions().size() == 11);
}

TEST_CASE("FakePwm: starts like a freshly exported channel") {
    FakePwm pwm;
    CHECK(pwm.period_ns() == 0);
    CHECK(pwm.duty_ns() == 0);
    CHECK_FALSE(pwm.enabled());
    CHECK(pwm.calls().empty());
}

TEST_CASE("FakePwm: the servo setup sequence is recorded in order") {
    FakePwm pwm;
    REQUIRE(pwm.set_period_ns(20000000).is_ok());
    REQUIRE(pwm.set_duty_ns(1500000).is_ok());
    REQUIRE(pwm.set_enabled(true).is_ok());

    CHECK(pwm.period_ns() == 20000000);
    CHECK(pwm.duty_ns() == 1500000);
    CHECK(pwm.enabled());

    REQUIRE(pwm.calls().size() == 3);
    CHECK(pwm.calls()[0].op == PwmCall::Op::Period);
    CHECK(pwm.calls()[0].value == 20000000);
    CHECK(pwm.calls()[1].op == PwmCall::Op::Duty);
    CHECK(pwm.calls()[1].value == 1500000);
    CHECK(pwm.calls()[2].op == PwmCall::Op::Enable);
    CHECK(pwm.calls()[2].value == 1);
    for (const PwmCall &c : pwm.calls()) {
        CHECK(c.error == 0);
    }

    REQUIRE(pwm.set_enabled(false).is_ok());
    CHECK_FALSE(pwm.enabled());
    CHECK(pwm.calls().back().value == 0);

    pwm.clear_calls();
    CHECK(pwm.calls().empty());
}

TEST_CASE("FakePwm: rejects what the Linux PWM core rejects") {
    FakePwm pwm;
    // Duty before period: the period is still 0.
    CHECK(pwm.set_duty_ns(1500000).error() == EINVAL);
    CHECK(pwm.duty_ns() == 0);
    // Enabling with a period of 0.
    CHECK(pwm.set_enabled(true).error() == EINVAL);
    CHECK_FALSE(pwm.enabled());
    // A period of 0.
    CHECK(pwm.set_period_ns(0).error() == EINVAL);

    REQUIRE(pwm.set_period_ns(20000000).is_ok());
    REQUIRE(pwm.set_duty_ns(1500000).is_ok());
    // Duty above the period, and a period below the duty.
    CHECK(pwm.set_duty_ns(20000001).error() == EINVAL);
    CHECK(pwm.set_period_ns(1000000).error() == EINVAL);
    CHECK(pwm.period_ns() == 20000000);
    CHECK(pwm.duty_ns() == 1500000);
    // Duty equal to the period is allowed.
    CHECK(pwm.set_duty_ns(20000000).is_ok());

    CHECK(pwm.calls().size() == 8);
    CHECK(pwm.calls()[0].error == EINVAL);
}

TEST_CASE("FakePwm: injected errors fail the call and change nothing") {
    FakePwm pwm;
    REQUIRE(pwm.set_period_ns(20000000).is_ok());

    pwm.errors().fail_next(EIO);
    CHECK(pwm.set_duty_ns(1500000).error() == EIO);
    CHECK(pwm.duty_ns() == 0);
    CHECK(pwm.calls().back().error == EIO);
    CHECK(pwm.calls().back().value == 1500000);

    CHECK(pwm.set_duty_ns(1500000).is_ok());

    pwm.errors().fail_always(ENODEV);
    CHECK(pwm.set_enabled(true).error() == ENODEV);
    CHECK(pwm.set_period_ns(20000000).error() == ENODEV);
    CHECK_FALSE(pwm.enabled());
}

TEST_CASE("FakeClock: set, advance and wrap") {
    FakeClock clock;
    CHECK(clock.now_ms() == 0);
    clock.advance(20);
    CHECK(clock.now_ms() == 20);
    clock.set(1000);
    CHECK(clock.now_ms() == 1000);

    FakeClock near_wrap(UINT32_MAX - 9);
    near_wrap.advance(20);
    CHECK(near_wrap.now_ms() == 10);

    const hal::Clock &as_clock = near_wrap;
    CHECK(as_clock.now_ms() == 10);
}
