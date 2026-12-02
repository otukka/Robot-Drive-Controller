#pragma once

// Settings of the Ackermann control (ackermann.h).

#include <cstdint>

namespace drive::control {

struct AckermannConfig {
    // Geometry, in mm. Wheelbase: front axle to rear axle. Track: rear wheel
    // centre to rear wheel centre.
    float wheelbase_mm = 170.0f;
    float track_mm = 170.0f;
    float wheel_diameter_mm = 65.0f;
    // Encoder pulses per motor-shaft revolution, as the motor driver counts
    // them, and the gearbox reduction (motor turns per wheel turn).
    float encoder_ppr = 44.0f;
    float gear_ratio = 30.0f;
    // Vehicle speed limit, mm/s (1..32767). Commands are clamped to it.
    std::int32_t max_speed_mm_s = 500;
    // How fast the vehicle speed may grow in magnitude, mm/s per second.
    // Slowing down isn't limited. 0 turns the limit off.
    std::int32_t max_accel_mm_s2 = 1000;
    // Steering limits, mrad, both positive (1..1500). Set from the servo's
    // lock angles, so the kinematics use the angle the servo really steers.
    std::int32_t max_steer_left_mrad = 628;
    std::int32_t max_steer_right_mrad = 628;
    // Largest wheel speed, pulses per 10 ms (1..127). Set from the motor
    // driver's limit. If a wheel would go faster, both wheels are scaled down
    // together, which keeps the turn radius.
    std::int32_t max_wheel_pulses = 50;
};

} // namespace drive::control
