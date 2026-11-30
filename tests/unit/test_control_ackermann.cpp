// Ackermann kinematics against hand-computed cases: straight, full lock left
// and right, reverse, clamping, wheel scaling, the acceleration limit and the
// unit conversions.

#include "control/ackermann.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>

using Catch::Approx;
using drive::control::Ackermann;
using drive::control::AckermannConfig;
using drive::control::AckermannOutput;
using drive::control::check_config;
using drive::control::mm_s_to_pulses_10ms;
using drive::control::pulses_per_mm;
using drive::control::pulses_to_mm_s;
using drive::control::rear_wheel_speeds;

namespace {

constexpr double kPi = 3.14159265358979;

// Round numbers for hand computation: wheelbase 200 mm, track 160 mm, and a
// wheel whose circumference is exactly 1320 mm, so with 44 × 30 = 1320
// pulses per wheel turn, 1 pulse = 1 mm and 1000 mm/s = 10 pulses per 10 ms.
// No acceleration limit, and room to spare in the wheel limit.
AckermannConfig hand_config() {
    AckermannConfig c;
    c.wheelbase_mm = 200.0f;
    c.track_mm = 160.0f;
    c.wheel_diameter_mm = static_cast<float>(1320.0 / kPi);
    c.encoder_ppr = 44.0f;
    c.gear_ratio = 30.0f;
    c.max_speed_mm_s = 3000;
    c.max_accel_mm_s2 = 0;
    c.max_steer_left_mrad = 628;
    c.max_steer_right_mrad = 628;
    c.max_wheel_pulses = 127;
    return c;
}

// Full lock, 628 mrad: tan(0.628) = 0.72606, so
// k = (T/2)·tan(δ)/L = 80 · 0.72606 / 200 = 0.29042, and at 1000 mm/s
// the inner wheel runs 1000·(1 − k) = 709.58 mm/s, the outer 1290.42 mm/s.
constexpr double kInnerAtLock = 709.58;
constexpr double kOuterAtLock = 1290.42;

AckermannOutput step(Ackermann &a, int speed, int steering, std::uint32_t dt_ms = 20) {
    return a.step(speed, steering, dt_ms);
}

} // namespace

TEST_CASE("Default Ackermann config is usable", "[control]") {
    CHECK(check_config(AckermannConfig{}) == nullptr);
    CHECK(check_config(hand_config()) == nullptr);
}

TEST_CASE("Ackermann config checks reject bad values", "[control]") {
    AckermannConfig c = hand_config();
    c.wheelbase_mm = 0.0f;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.track_mm = NAN;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.wheel_diameter_mm = -65.0f;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.gear_ratio = 0.0f;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.max_speed_mm_s = 0;
    CHECK(check_config(c) != nullptr);
    c.max_speed_mm_s = 32768;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.max_accel_mm_s2 = -1;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.max_steer_left_mrad = 1501;
    CHECK(check_config(c) != nullptr);
    c.max_steer_left_mrad = 628;
    c.max_steer_right_mrad = 0;
    CHECK(check_config(c) != nullptr);

    c = hand_config();
    c.max_wheel_pulses = 128;
    CHECK(check_config(c) != nullptr);
    c.max_wheel_pulses = 0;
    CHECK(check_config(c) != nullptr);
}

TEST_CASE("Unit conversion between mm/s and pulses per 10 ms", "[control]") {
    const AckermannConfig hand = hand_config();
    CHECK(pulses_per_mm(hand) == Approx(1.0));
    CHECK(mm_s_to_pulses_10ms(hand, 1000.0f) == Approx(10.0));
    CHECK(mm_s_to_pulses_10ms(hand, -250.0f) == Approx(-2.5));

    // Defaults: 65 mm wheel, 1320 pulses per turn:
    // 1320 / (π · 65) = 6.4641 pulses per mm; 500 mm/s = 32.32 per 10 ms.
    const AckermannConfig def;
    CHECK(pulses_per_mm(def) == Approx(6.4641).epsilon(1e-4));
    CHECK(mm_s_to_pulses_10ms(def, 500.0f) == Approx(32.32).epsilon(1e-3));
}

TEST_CASE("Measured wheel speed from an encoder delta", "[control]") {
    const AckermannConfig hand = hand_config();
    CHECK(pulses_to_mm_s(hand, 200, 20) == 10000); // 200 mm in 20 ms
    CHECK(pulses_to_mm_s(hand, -15, 20) == -750);
    CHECK(pulses_to_mm_s(hand, 0, 20) == 0);
    CHECK(pulses_to_mm_s(hand, 1, 3) == 333); // 333.3
    CHECK(pulses_to_mm_s(hand, 1, 6) == 167); // 166.7, rounded to nearest
    CHECK(pulses_to_mm_s(hand, -1, 6) == -167);
    CHECK(pulses_to_mm_s(hand, 100, 0) == 0); // no time: no speed
    // Saturates instead of wrapping.
    CHECK(pulses_to_mm_s(hand, 1000000, 20) == INT16_MAX);
    CHECK(pulses_to_mm_s(hand, -1000000, 20) == INT16_MIN);

    // Defaults: 3232 pulses in 1 s is 3232 / 6.4641 = 499.99 mm/s.
    CHECK(pulses_to_mm_s(AckermannConfig{}, 3232, 1000) == 500);
}

TEST_CASE("Rear wheel speeds follow the electronic differential", "[control]") {
    const AckermannConfig c = hand_config();

    const auto straight = rear_wheel_speeds(c, 1000.0f, 0.0f);
    CHECK(straight.left == Approx(1000.0));
    CHECK(straight.right == Approx(1000.0));

    const auto left = rear_wheel_speeds(c, 1000.0f, 0.628f);
    CHECK(left.left == Approx(kInnerAtLock).epsilon(1e-4));
    CHECK(left.right == Approx(kOuterAtLock).epsilon(1e-4));

    const auto right = rear_wheel_speeds(c, 1000.0f, -0.628f);
    CHECK(right.left == Approx(kOuterAtLock).epsilon(1e-4));
    CHECK(right.right == Approx(kInnerAtLock).epsilon(1e-4));

    // Reverse: both negative, same ratio.
    const auto back = rear_wheel_speeds(c, -1000.0f, 0.628f);
    CHECK(back.left == Approx(-kInnerAtLock).epsilon(1e-4));
    CHECK(back.right == Approx(-kOuterAtLock).epsilon(1e-4));

    // The mean of the two is the vehicle speed.
    CHECK((left.left + left.right) / 2 == Approx(1000.0));
}

TEST_CASE("Straight ahead: equal wheel speeds", "[control]") {
    Ackermann a(hand_config());
    const AckermannOutput out = step(a, 1000, 0);
    CHECK(out.steering_mrad == 0);
    CHECK(out.speed_mm_s == 1000);
    CHECK(out.left_pulses == 10);
    CHECK(out.right_pulses == 10);
    CHECK_FALSE(out.limited());
}

TEST_CASE("Full lock left and right", "[control]") {
    Ackermann a(hand_config());

    // 709.58 and 1290.42 mm/s are 7.10 and 12.90 pulses per 10 ms.
    AckermannOutput out = step(a, 1000, 628);
    CHECK(out.steering_mrad == 628);
    CHECK(out.left_pulses == 7);
    CHECK(out.right_pulses == 13);
    CHECK_FALSE(out.limited());

    out = step(a, 1000, -628);
    CHECK(out.steering_mrad == -628);
    CHECK(out.left_pulses == 13);
    CHECK(out.right_pulses == 7);
    CHECK_FALSE(out.limited());
}

TEST_CASE("Reverse, straight and turning", "[control]") {
    Ackermann a(hand_config());

    AckermannOutput out = step(a, -1000, 0);
    CHECK(out.speed_mm_s == -1000);
    CHECK(out.left_pulses == -10);
    CHECK(out.right_pulses == -10);

    // Reversing with the wheels turned left: the left wheel is still inner.
    out = step(a, -1000, 628);
    CHECK(out.left_pulses == -7);
    CHECK(out.right_pulses == -13);
}

TEST_CASE("Steering beyond a lock is clamped", "[control]") {
    AckermannConfig c = hand_config();
    c.max_steer_right_mrad = 500; // asymmetric locks
    Ackermann a(c);

    AckermannOutput out = step(a, 0, 1000);
    CHECK(out.steering_mrad == 628);
    CHECK(out.steering_clamped);
    CHECK(out.limited());

    out = step(a, 0, -1000);
    CHECK(out.steering_mrad == -500);
    CHECK(out.steering_clamped);

    out = step(a, 0, -500);
    CHECK(out.steering_mrad == -500);
    CHECK_FALSE(out.steering_clamped);

    // The kinematics use the clamped angle: same wheels as at the lock.
    const AckermannOutput at_lock = step(a, 1000, 628);
    const AckermannOutput beyond = step(a, 1000, 32767);
    CHECK(beyond.left_pulses == at_lock.left_pulses);
    CHECK(beyond.right_pulses == at_lock.right_pulses);
}

TEST_CASE("Steering with zero speed turns no wheel", "[control]") {
    Ackermann a(hand_config());
    const AckermannOutput out = step(a, 0, 400);
    CHECK(out.steering_mrad == 400);
    CHECK(out.left_pulses == 0);
    CHECK(out.right_pulses == 0);
    CHECK_FALSE(out.limited());
}

TEST_CASE("Speed beyond the limit is clamped", "[control]") {
    Ackermann a(hand_config()); // max 3000 mm/s

    AckermannOutput out = step(a, 5000, 0);
    CHECK(out.speed_mm_s == 3000);
    CHECK(out.left_pulses == 30);
    CHECK(out.speed_clamped);
    CHECK(out.limited());

    out = step(a, -32768, 0);
    CHECK(out.speed_mm_s == -3000);
    CHECK(out.right_pulses == -30);
    CHECK(out.speed_clamped);

    out = step(a, 3000, 0);
    CHECK_FALSE(out.speed_clamped);
}

TEST_CASE("A wheel over the motor limit scales both wheels", "[control]") {
    AckermannConfig c = hand_config();
    c.max_wheel_pulses = 20;
    Ackermann a(c);

    // 2000 mm/s at full left lock: 14.19 and 25.81 pulses. Scaled by
    // 20 / 25.81, the outer wheel gets 20 and the inner 10.998 -> 11, so the
    // ratio between them (the turn radius) stays.
    AckermannOutput out = step(a, 2000, 628);
    CHECK(out.right_pulses == 20);
    CHECK(out.left_pulses == 11);
    CHECK(out.wheels_scaled);
    CHECK_FALSE(out.speed_clamped);
    CHECK(out.limited());
    CHECK(out.speed_mm_s == 2000); // the vehicle speed is before scaling

    // Reverse: same magnitudes.
    out = step(a, -2000, -628);
    CHECK(out.left_pulses == -20);
    CHECK(out.right_pulses == -11);
    CHECK(out.wheels_scaled);

    // Exactly at the limit isn't scaled.
    out = step(a, 2000, 0);
    CHECK(out.left_pulses == 20);
    CHECK_FALSE(out.wheels_scaled);
}

TEST_CASE("Acceleration limit ramps the speed up", "[control]") {
    AckermannConfig c = hand_config();
    c.max_accel_mm_s2 = 1000; // 20 mm/s per 20 ms tick
    Ackermann a(c);

    AckermannOutput out = step(a, 500, 0);
    CHECK(out.speed_mm_s == 20);
    CHECK_FALSE(out.limited()); // ramping isn't LIMITED
    out = step(a, 500, 0);
    CHECK(out.speed_mm_s == 40);
    for (int i = 0; i < 22; ++i) {
        out = step(a, 500, 0);
    }
    CHECK(out.speed_mm_s == 480);
    out = step(a, 500, 0);
    CHECK(out.speed_mm_s == 500);
    out = step(a, 500, 0);
    CHECK(out.speed_mm_s == 500);
    CHECK(out.left_pulses == 5);

    // Reverse ramps the same way.
    a.reset();
    out = step(a, -500, 0);
    CHECK(out.speed_mm_s == -20);
    CHECK(out.left_pulses == 0); // -0.2 pulses
    out = step(a, -500, 0, 50);
    CHECK(out.speed_mm_s == -70);
}

TEST_CASE("Slowing down is immediate, a change of direction starts from 0", "[control]") {
    AckermannConfig c = hand_config();
    c.max_accel_mm_s2 = 1000;
    Ackermann a(c);
    for (int i = 0; i < 25; ++i) {
        step(a, 500, 0);
    }
    REQUIRE(a.speed_mm_s() == Approx(500.0));

    AckermannOutput out = step(a, 100, 0);
    CHECK(out.speed_mm_s == 100);
    out = step(a, 0, 0);
    CHECK(out.speed_mm_s == 0);

    for (int i = 0; i < 25; ++i) {
        step(a, 500, 0);
    }
    // Full reverse: drops to 0, then one tick of reverse acceleration.
    out = step(a, -500, 0);
    CHECK(out.speed_mm_s == -20);
}

TEST_CASE("Acceleration limit caps a late tick and restarts after reset", "[control]") {
    AckermannConfig c = hand_config();
    c.max_accel_mm_s2 = 1000;
    Ackermann a(c);

    // dt is capped at 100 ms: at most 100 mm/s in one step.
    AckermannOutput out = step(a, 500, 0, 5000);
    CHECK(out.speed_mm_s == 100);

    // A step with dt 0 doesn't change the speed.
    out = step(a, 500, 0, 0);
    CHECK(out.speed_mm_s == 100);

    a.reset();
    CHECK(a.speed_mm_s() == 0.0f);
    out = step(a, 500, 0);
    CHECK(out.speed_mm_s == 20);
}

TEST_CASE("No acceleration limit when it is 0", "[control]") {
    Ackermann a(hand_config());
    CHECK(step(a, 2500, 0).speed_mm_s == 2500);
    CHECK(step(a, -2500, 0).speed_mm_s == -2500);
}

TEST_CASE("Default config at full lock and 500 mm/s", "[control]") {
    // Defaults: wheelbase 170, track 170, 6.4641 pulses per mm, max 50.
    // k = 85 · 0.72606 / 170 = 0.36303. Wheels at 500 mm/s:
    // 500 · 0.63697 · 6.4641 / 100 = 20.59 and 500 · 1.36303 · ... = 44.05.
    AckermannConfig c;
    c.max_accel_mm_s2 = 0;
    Ackermann a(c);
    const AckermannOutput out = step(a, 500, 628);
    CHECK(out.left_pulses == 21);
    CHECK(out.right_pulses == 44);
    CHECK_FALSE(out.limited());
}
