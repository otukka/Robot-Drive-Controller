// SteeringDriver against FakePwm: the angle-to-pulse mapping, clamping to the
// locks, the init and centre sequences, and behaviour when a PWM write fails.

#include "drivers/steering_driver.h"
#include "fakes/fake_pwm.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <climits>
#include <cstdint>
#include <vector>

using drive::drivers::check_config;
using drive::drivers::steering_pulse_ns;
using drive::drivers::SteeringDriver;
using drive::drivers::SteeringDriverConfig;
using drive::fakes::FakePwm;
using drive::fakes::PwmCall;

namespace {

std::uint32_t pulse(const SteeringDriverConfig &config, int angle_mrad) {
    bool clamped = false;
    return steering_pulse_ns(config, angle_mrad, clamped);
}

bool clamps(const SteeringDriverConfig &config, int angle_mrad) {
    bool clamped = false;
    steering_pulse_ns(config, angle_mrad, clamped);
    return clamped;
}

void check_call(const PwmCall &call, PwmCall::Op op, std::uint32_t value, int error = 0) {
    CHECK(call.op == op);
    CHECK(call.value == value);
    CHECK(call.error == error);
}

// Passes everything to a FakePwm, except that enabling fails.
class FailEnable final : public drive::hal::PwmChannel {
  public:
    explicit FailEnable(FakePwm &inner) : inner_(inner) {
    }
    drive::hal::Status set_period_ns(std::uint32_t period_ns) override {
        return inner_.set_period_ns(period_ns);
    }
    drive::hal::Status set_duty_ns(std::uint32_t duty_ns) override {
        return inner_.set_duty_ns(duty_ns);
    }
    drive::hal::Status set_enabled(bool enabled) override {
        inner_.errors().fail_next(EIO);
        return inner_.set_enabled(enabled);
    }

  private:
    FakePwm &inner_;
};

} // namespace

TEST_CASE("steering_pulse_ns: default mapping, + left") {
    const SteeringDriverConfig c;
    REQUIRE(check_config(c) == nullptr);
    CHECK(pulse(c, 0) == 1500000);
    CHECK(pulse(c, 628) == 1900000);  // full left lock
    CHECK(pulse(c, -628) == 1100000); // full right lock
    CHECK(pulse(c, 314) == 1700000);
    CHECK(pulse(c, -314) == 1300000);
    // 1 mrad = 400000 / 628 ns = 636.94 ns, rounded to the nearest ns.
    CHECK(pulse(c, 1) == 1500637);
    CHECK(pulse(c, -1) == 1499363);
}

TEST_CASE("steering_pulse_ns: clamps to the locks") {
    const SteeringDriverConfig c;
    CHECK_FALSE(clamps(c, 628));
    CHECK_FALSE(clamps(c, -628));
    CHECK(clamps(c, 629));
    CHECK(clamps(c, -629));
    CHECK(pulse(c, 1000) == 1900000);
    CHECK(pulse(c, -1000) == 1100000);
    CHECK(pulse(c, INT_MAX) == 1900000);
    CHECK(pulse(c, INT_MIN) == 1100000);
}

TEST_CASE("steering_pulse_ns: asymmetric and mirrored servos") {
    SteeringDriverConfig c;
    c.centre_us = 1520;
    c.left_limit_mrad = 600;
    c.left_us = 1100; // mounted mirrored: left is the shorter pulse
    c.right_limit_mrad = 500;
    c.right_us = 1920;
    REQUIRE(check_config(c) == nullptr);

    CHECK(pulse(c, 0) == 1520000);
    CHECK(pulse(c, 600) == 1100000);
    CHECK(pulse(c, 300) == 1310000);
    CHECK(pulse(c, -500) == 1920000);
    CHECK(pulse(c, -250) == 1720000);
    CHECK(pulse(c, 700) == 1100000);
    CHECK(pulse(c, -501) == 1920000);
    CHECK(clamps(c, -501));
    CHECK_FALSE(clamps(c, 600));
}

TEST_CASE("check_config: servo settings") {
    const auto rejects = [](const SteeringDriverConfig &c) { CHECK(check_config(c) != nullptr); };
    SteeringDriverConfig c;

    c.period_us = 0;
    rejects(c);
    c = {};
    c.period_us = 100001;
    rejects(c);
    c = {};
    c.max_pulse_us = 20000; // not below the period
    rejects(c);
    c = {};
    c.min_pulse_us = 2500; // not below max
    rejects(c);
    c = {};
    c.left_us = 2600; // outside the pulse range
    rejects(c);
    c = {};
    c.centre_us = 400;
    rejects(c);
    c = {};
    c.left_limit_mrad = 0;
    rejects(c);
    c = {};
    c.right_limit_mrad = 0;
    rejects(c);
    c = {};
    c.left_us = c.centre_us;
    rejects(c);
    c = {};
    c.right_us = 1700; // same side as the left lock
    rejects(c);
}

TEST_CASE("SteeringDriver: init sets 50 Hz, centre, then enables") {
    FakePwm pwm;
    SteeringDriver servo(pwm, SteeringDriverConfig{});
    CHECK(pwm.calls().empty());
    CHECK_FALSE(servo.ready());

    REQUIRE(servo.init().is_ok());
    CHECK(servo.ready());
    const auto &calls = pwm.calls();
    REQUIRE(calls.size() == 3);
    check_call(calls[0], PwmCall::Op::Period, 20000000);
    check_call(calls[1], PwmCall::Op::Duty, 1500000);
    check_call(calls[2], PwmCall::Op::Enable, 1);
    CHECK(pwm.enabled());
    CHECK(pwm.period_ns() == 20000000);
    CHECK(pwm.duty_ns() == 1500000);
    CHECK(servo.duty_ns() == 1500000);
}

TEST_CASE("SteeringDriver: init lowers a leftover duty cycle above the period") {
    FakePwm pwm;
    REQUIRE(pwm.set_period_ns(40000000).is_ok());
    REQUIRE(pwm.set_duty_ns(25000000).is_ok());
    pwm.clear_calls();

    SteeringDriver servo(pwm, SteeringDriverConfig{});
    REQUIRE(servo.init().is_ok());
    const auto &calls = pwm.calls();
    REQUIRE(calls.size() == 4);
    check_call(calls[0], PwmCall::Op::Period, 20000000, EINVAL);
    check_call(calls[1], PwmCall::Op::Duty, 1500000);
    check_call(calls[2], PwmCall::Op::Period, 20000000);
    check_call(calls[3], PwmCall::Op::Enable, 1);
    CHECK(pwm.period_ns() == 20000000);
    CHECK(pwm.duty_ns() == 1500000);
    CHECK(servo.failures() == 0);
}

TEST_CASE("SteeringDriver: a bad config fails init with no PWM call") {
    FakePwm pwm;
    SteeringDriverConfig c;
    c.right_us = 1600;
    SteeringDriver servo(pwm, c);
    CHECK(servo.init().error() == EINVAL);
    CHECK(servo.centre().error() == EINVAL);
    CHECK_FALSE(servo.ready());
    CHECK(pwm.calls().empty());
}

TEST_CASE("SteeringDriver: set_angle_mrad writes one duty cycle, clamped") {
    FakePwm pwm;
    SteeringDriver servo(pwm, SteeringDriverConfig{});
    CHECK(servo.set_angle_mrad(100).error() == ENODEV);
    CHECK(pwm.calls().empty());

    REQUIRE(servo.init().is_ok());
    pwm.clear_calls();

    REQUIRE(servo.set_angle_mrad(314).is_ok());
    REQUIRE(pwm.calls().size() == 1);
    check_call(pwm.calls()[0], PwmCall::Op::Duty, 1700000);
    CHECK(servo.duty_ns() == 1700000);
    CHECK_FALSE(servo.last_command_clamped());

    REQUIRE(servo.set_angle_mrad(-2000).is_ok());
    CHECK(pwm.duty_ns() == 1100000);
    CHECK(servo.last_command_clamped());

    REQUIRE(servo.centre().is_ok());
    CHECK(pwm.duty_ns() == 1500000);
    CHECK_FALSE(servo.last_command_clamped());
    CHECK(pwm.calls().size() == 3); // centre() is one write when ready
}

TEST_CASE("SteeringDriver: a failed write is reported and centre() re-inits") {
    FakePwm pwm;
    SteeringDriver servo(pwm, SteeringDriverConfig{});
    REQUIRE(servo.init().is_ok());
    REQUIRE(servo.set_angle_mrad(314).is_ok());
    pwm.clear_calls();

    pwm.errors().fail_next(EIO);
    CHECK(servo.set_angle_mrad(-314).error() == EIO);
    CHECK_FALSE(servo.ready());
    CHECK(servo.failures() == 1);
    CHECK(servo.last_error().error() == EIO);
    CHECK(servo.duty_ns() == 1700000); // the last successful write

    // Not ready: no more angle writes until centre() succeeds.
    CHECK(servo.set_angle_mrad(0).error() == ENODEV);
    CHECK(pwm.calls().size() == 1);

    REQUIRE(servo.centre().is_ok());
    CHECK(servo.ready());
    const auto &calls = pwm.calls();
    REQUIRE(calls.size() == 4);
    check_call(calls[1], PwmCall::Op::Period, 20000000);
    check_call(calls[2], PwmCall::Op::Duty, 1500000);
    check_call(calls[3], PwmCall::Op::Enable, 1);
    CHECK(servo.duty_ns() == 1500000);
}

TEST_CASE("SteeringDriver: init failures at each step") {
    SECTION("period") {
        FakePwm pwm;
        SteeringDriver servo(pwm, SteeringDriverConfig{});
        pwm.errors().fail_next(ENOENT);
        CHECK(servo.init().error() == ENOENT);
        CHECK(pwm.calls().size() == 1);
        CHECK_FALSE(servo.ready());
        CHECK(servo.failures() == 1);
    }
    SECTION("enable") {
        FakePwm pwm;
        FailEnable wrap(pwm);
        SteeringDriver servo(wrap, SteeringDriverConfig{});
        CHECK(servo.init().error() == EIO);
        CHECK_FALSE(servo.ready());
        CHECK_FALSE(pwm.enabled());
        CHECK(pwm.duty_ns() == 1500000); // the duty write before it went through
        CHECK(servo.failures() == 1);
    }
}

TEST_CASE("SteeringDriver: centre() before init does the whole init") {
    FakePwm pwm;
    SteeringDriver servo(pwm, SteeringDriverConfig{});
    REQUIRE(servo.centre().is_ok());
    CHECK(servo.ready());
    CHECK(pwm.calls().size() == 3);
    CHECK(pwm.enabled());
    CHECK(pwm.duty_ns() == 1500000);
}
