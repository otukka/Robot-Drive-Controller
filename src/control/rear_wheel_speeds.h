#pragma once

// Rear wheel speeds from rear_wheel_speeds() (ackermann.h).

namespace drive::control {

// Rear wheel speeds (mm/s) for a vehicle speed and steering angle, from the
// formula above. No clamping.
struct RearWheelSpeeds {
    float left = 0.0f;
    float right = 0.0f;
};

} // namespace drive::control
