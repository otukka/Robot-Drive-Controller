#pragma once

// Settings of the steering servo driver (steering_driver.h).

#include <cstdint>

namespace drive::drivers {

struct SteeringDriverConfig {
    std::uint32_t period_us = 20000; // 50 Hz
    std::uint32_t centre_us = 1500;  // pulse for straight ahead
    // Full lock on each side: the steering angle (positive, mrad) and the
    // pulse that gives it. Either pulse may be above or below the centre,
    // depending on how the servo is mounted. Defaults: Hiwonder's ±36°
    // (0.628 rad) at 1:1 servo to steering, 500–2500 µs over 180°.
    std::uint16_t left_limit_mrad = 628;
    std::uint32_t left_us = 1900;
    std::uint16_t right_limit_mrad = 628;
    std::uint32_t right_us = 1100;
    // Pulse range the servo accepts. Centre and both lock pulses must lie in
    // it, and it must be shorter than the period.
    std::uint32_t min_pulse_us = 500;
    std::uint32_t max_pulse_us = 2500;
};

} // namespace drive::drivers
