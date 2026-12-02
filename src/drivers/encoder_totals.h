#pragma once

// The two rear wheel encoder totals (motor_driver.h).

#include <cstdint>

namespace drive::drivers {

struct EncoderTotals {
    std::int32_t left = 0; // pulses, wrapping as int32
    std::int32_t right = 0;
};

} // namespace drive::drivers
