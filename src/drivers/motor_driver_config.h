#pragma once

// Settings of the motor driver (motor_driver.h).

#include <cstdint>

namespace drive::drivers {

struct MotorDriverConfig {
    std::uint8_t address = 0x34;
    std::uint8_t motor_type = 3;       // register 0x14; 3 = JGB37-520
    std::uint8_t encoder_polarity = 0; // register 0x15, 0 or 1
    // Motor channel of each wheel, 0..3 for M1..M4. The two must differ.
    // The robot is wired with the left rear wheel on M1 and the right rear
    // wheel on M3 (docs/wiring.md).
    std::uint8_t left_channel = 0;
    std::uint8_t right_channel = 2;
    // A reversed wheel gets its speed negated on the way out and its encoder
    // total negated on the way in, so both read positive when it rolls
    // forward. Hiwonder's Ackermann example drives forward with M1 negative
    // and M3 positive.
    bool left_reversed = true;
    bool right_reversed = false;
    // Largest speed magnitude written, in pulses per 10 ms (1..127).
    std::uint8_t max_speed = 50;
    // Supply readings below this many mV set supply_low(). 0 turns the check
    // off. The V1.4 board's supply register doesn't follow the motor rail.
    std::uint16_t min_supply_mv = 0;
    // Extra attempts after a failed transfer (0..10).
    std::uint8_t retries = 2;
    // Pause after each init() write, in µs. Hiwonder's example waits 5 ms
    // between the motor type and polarity writes.
    std::uint32_t init_gap_us = 5000;
};

} // namespace drive::drivers
