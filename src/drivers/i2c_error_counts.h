#pragma once

// The motor driver's I²C error counts (motor_driver.h).

#include "hal/status.h"

#include <cstdint>

namespace drive::drivers {

// I²C error counts since construction.
struct I2cErrorCounts {
    std::uint32_t failed_attempts = 0;   // every failed transfer, retried or not
    std::uint32_t failed_operations = 0; // calls that still failed after the retries
    hal::Status last_error;              // of the last failed attempt
};

} // namespace drive::drivers
