#pragma once

// One control tick's result from Ackermann::step() (ackermann.h).

#include <cstdint>

namespace drive::control {

struct AckermannOutput {
    // Steering angle for SteeringDriver::set_angle_mrad(), clamped to the
    // steering limits. + left.
    std::int16_t steering_mrad = 0;
    // Vehicle speed after the speed limit and the acceleration limit, mm/s,
    // rounded. Before any wheel scaling.
    std::int16_t speed_mm_s = 0;
    // Wheel speeds for MotorDriver::set_wheel_speeds(), pulses per 10 ms,
    // positive forward, within ±max_wheel_pulses.
    std::int16_t left_pulses = 0;
    std::int16_t right_pulses = 0;
    // What was limited. The acceleration limit isn't counted.
    bool speed_clamped = false;    // command beyond max_speed_mm_s
    bool steering_clamped = false; // command beyond a steering limit
    bool wheels_scaled = false;    // a wheel would have exceeded max_wheel_pulses
    // The protocol's LIMITED flag: the command was clamped to a limit.
    bool limited() const {
        return speed_clamped || steering_clamped || wheels_scaled;
    }
};

} // namespace drive::control
