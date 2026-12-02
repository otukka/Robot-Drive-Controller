#pragma once

// The two rear wheel speeds the motor driver last wrote (motor_driver.h).

#include <cstdint>

namespace drive::drivers {

// Wheel values, after the channel mapping and polarity: positive is forward.
struct WheelSpeeds {
    std::int16_t left = 0; // pulses per 10 ms
    std::int16_t right = 0;
};

} // namespace drive::drivers
