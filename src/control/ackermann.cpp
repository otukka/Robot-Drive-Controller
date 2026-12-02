#include "control/ackermann.h"

#include <cmath>
#include <cstdint>

namespace drive::control {

namespace {

constexpr float kPi = 3.14159265358979f;
// Largest steering limit: tan() grows without bound toward 90°.
constexpr std::int32_t kMaxSteerLimitMrad = 1500;
constexpr std::int32_t kMaxWheelPulses = 127; // int8 in the motor driver's register

// x rounded to the nearest integer, halves away from zero, saturated to int16.
std::int16_t round_int16(float x) {
    if (!(x == x)) {
        return 0; // NaN
    }
    if (x >= 32767.0f) {
        return INT16_MAX;
    }
    if (x <= -32768.0f) {
        return INT16_MIN;
    }
    const float r = x >= 0.0f ? x + 0.5f : x - 0.5f;
    return static_cast<std::int16_t>(static_cast<std::int32_t>(r));
}

bool positive(float x) {
    return x > 0.0f && x < 1e9f; // also rejects NaN and infinity
}

int clamp(int value, int lo, int hi, bool &clamped) {
    if (value > hi) {
        clamped = true;
        return hi;
    }
    if (value < lo) {
        clamped = true;
        return lo;
    }
    clamped = false;
    return value;
}

} // namespace

const char *check_config(const AckermannConfig &config) {
    if (!positive(config.wheelbase_mm) || !positive(config.track_mm)) {
        return "wheelbase and track must be above 0 mm";
    }
    if (!positive(config.wheel_diameter_mm)) {
        return "wheel diameter must be above 0 mm";
    }
    if (!positive(config.encoder_ppr) || !positive(config.gear_ratio)) {
        return "encoder pulses per revolution and gear ratio must be above 0";
    }
    if (config.max_speed_mm_s < 1 || config.max_speed_mm_s > INT16_MAX) {
        return "max speed must be 1..32767 mm/s";
    }
    if (config.max_accel_mm_s2 < 0) {
        return "max acceleration must be 0 (no limit) or more";
    }
    if (config.max_steer_left_mrad < 1 || config.max_steer_left_mrad > kMaxSteerLimitMrad ||
        config.max_steer_right_mrad < 1 || config.max_steer_right_mrad > kMaxSteerLimitMrad) {
        return "steering limits must be 1..1500 mrad";
    }
    if (config.max_wheel_pulses < 1 || config.max_wheel_pulses > kMaxWheelPulses) {
        return "max wheel speed must be 1..127 pulses per 10 ms";
    }
    return nullptr;
}

float pulses_per_mm(const AckermannConfig &config) {
    return config.encoder_ppr * config.gear_ratio / (kPi * config.wheel_diameter_mm);
}

float mm_s_to_pulses_10ms(const AckermannConfig &config, float speed_mm_s) {
    return speed_mm_s * pulses_per_mm(config) / 100.0f;
}

std::int16_t pulses_to_mm_s(const AckermannConfig &config, std::int32_t delta_pulses,
                            std::uint32_t dt_ms) {
    if (dt_ms == 0) {
        return 0;
    }
    const float mm = static_cast<float>(delta_pulses) / pulses_per_mm(config);
    return round_int16(mm * 1000.0f / static_cast<float>(dt_ms));
}

RearWheelSpeeds rear_wheel_speeds(const AckermannConfig &config, float speed_mm_s,
                                  float steering_rad) {
    const float k = 0.5f * config.track_mm * std::tan(steering_rad) / config.wheelbase_mm;
    return RearWheelSpeeds{speed_mm_s * (1.0f - k), speed_mm_s * (1.0f + k)};
}

Ackermann::Ackermann(const AckermannConfig &config) : config_(config) {
}

AckermannOutput Ackermann::step(int speed_mm_s, int steering_mrad, std::uint32_t dt_ms) {
    AckermannOutput out;

    const int target =
        clamp(speed_mm_s, -config_.max_speed_mm_s, config_.max_speed_mm_s, out.speed_clamped);
    const int steering = clamp(steering_mrad, -config_.max_steer_right_mrad,
                               config_.max_steer_left_mrad, out.steering_clamped);

    // Acceleration limit: the speed may grow in magnitude by at most
    // max_accel * dt. Slowing down, including to 0 on a change of direction,
    // is immediate; the new direction then starts from 0.
    const float t = static_cast<float>(target);
    if (config_.max_accel_mm_s2 == 0) {
        speed_mm_s_ = t;
    } else {
        const std::uint32_t dt = dt_ms < kMaxStepMs ? dt_ms : kMaxStepMs;
        const float max_change =
            static_cast<float>(config_.max_accel_mm_s2) * static_cast<float>(dt) / 1000.0f;
        if (t > 0.0f) {
            const float from = speed_mm_s_ > 0.0f ? speed_mm_s_ : 0.0f;
            speed_mm_s_ = from + max_change < t ? from + max_change : t;
        } else if (t < 0.0f) {
            const float from = speed_mm_s_ < 0.0f ? speed_mm_s_ : 0.0f;
            speed_mm_s_ = from - max_change > t ? from - max_change : t;
        } else {
            speed_mm_s_ = 0.0f;
        }
    }

    const RearWheelSpeeds wheels =
        rear_wheel_speeds(config_, speed_mm_s_, static_cast<float>(steering) / 1000.0f);
    float left = mm_s_to_pulses_10ms(config_, wheels.left);
    float right = mm_s_to_pulses_10ms(config_, wheels.right);

    // Scale both wheels by the same factor, so the turn radius stays.
    const float limit = static_cast<float>(config_.max_wheel_pulses);
    const float fastest = std::fabs(left) > std::fabs(right) ? std::fabs(left) : std::fabs(right);
    if (fastest > limit) {
        const float scale = limit / fastest;
        left *= scale;
        right *= scale;
        out.wheels_scaled = true;
    }

    out.steering_mrad = static_cast<std::int16_t>(steering);
    out.speed_mm_s = round_int16(speed_mm_s_);
    out.left_pulses = round_int16(left);
    out.right_pulses = round_int16(right);
    return out;
}

void Ackermann::reset() {
    speed_mm_s_ = 0.0f;
}

float Ackermann::speed_mm_s() const {
    return speed_mm_s_;
}

const AckermannConfig &Ackermann::config() const {
    return config_;
}

} // namespace drive::control
