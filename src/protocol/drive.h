#pragma once

// The DRIVE message payload (docs/protocol.md, "DRIVE").

#include <cstdint>

namespace drive::protocol {

// DRIVE payload. Positive speed is forward, positive steering is left
// (counter-clockwise seen from above), as in ROS REP 103.
struct Drive {
    std::int16_t speed_mm_s = 0;
    std::int16_t steering_mrad = 0;
};

} // namespace drive::protocol
