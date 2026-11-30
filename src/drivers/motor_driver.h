#pragma once

// Driver for the Hiwonder 4-channel encoder motor driver (I²C), for the two
// rear wheels. It uses the board's closed-loop speed register, reads the
// encoder totals and the supply voltage, and retries failed transfers. See
// docs/drivers.md and docs/motor-driver.md.
//
// The driver doesn't decide when to stop: the caller (the controller) puts
// the motors in the safe state with stop() and latches faults. The board
// keeps the last speed it was given until a new write or a power loss.

#include "hal/i2c_bus.h"
#include "hal/status.h"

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

// Wheel values, after the channel mapping and polarity: positive is forward.
struct WheelSpeeds {
    std::int16_t left = 0; // pulses per 10 ms
    std::int16_t right = 0;
};

struct EncoderTotals {
    std::int32_t left = 0; // pulses, wrapping as int32
    std::int32_t right = 0;
};

// I²C error counts since construction.
struct I2cErrorCounts {
    std::uint32_t failed_attempts = 0;   // every failed transfer, retried or not
    std::uint32_t failed_operations = 0; // calls that still failed after the retries
    hal::Status last_error;              // of the last failed attempt
};

// Pauses for a number of microseconds. Unit tests pass one that only records.
using SleepUsFn = void (*)(std::uint32_t us);
void sleep_us(std::uint32_t us);

// nullptr if config is usable, otherwise what is wrong with it.
const char *check_config(const MotorDriverConfig &config);

class MotorDriver {
  public:
    // Doesn't touch the bus. The config is copied.
    MotorDriver(hal::I2cBus &bus, const MotorDriverConfig &config, SleepUsFn sleep = sleep_us);

    // Writes zero speed to all four motors first, then the motor type and
    // the encoder polarity. On success, set_wheel_speeds() is allowed. On
    // failure, it isn't, until init() succeeds again. EINVAL, with no bus
    // traffic, if check_config() rejects the config.
    hal::Status init();
    bool initialised() const {
        return initialised_;
    }

    // Writes both wheel speeds in one transfer to the closed-loop speed
    // register, all four motors, the unused two at 0. Each speed is clamped
    // to ±max_speed first; last_command_clamped() says whether it was.
    // ENODEV, with no bus traffic, before a successful init().
    hal::Status set_wheel_speeds(int left, int right);

    // Writes zero speed to all four motors. Allowed before init().
    hal::Status stop();

    // Reads the four encoder totals in one transfer and keeps the two wheels'.
    hal::Status read_encoder_totals(EncoderTotals &out);

    // Reads the supply-voltage register and updates supply_low(). A reading
    // of 0 mV counts as a failed attempt with EBADMSG: a bus with SDA held
    // low gives it (docs/motor-driver.md). On failure, supply_mv() is 0 and
    // supply_low() keeps its value.
    hal::Status read_supply_mv(std::uint16_t &out);

    // The speeds of the last successful write (0 after stop()), clamped.
    WheelSpeeds commanded() const {
        return commanded_;
    }
    bool last_command_clamped() const {
        return clamped_;
    }
    // The last successful supply reading, or 0 if the last read failed.
    std::uint16_t supply_mv() const {
        return supply_mv_;
    }
    // True if the last successful supply reading was below min_supply_mv.
    bool supply_low() const {
        return supply_low_;
    }
    const I2cErrorCounts &errors() const {
        return errors_;
    }
    const MotorDriverConfig &config() const {
        return config_;
    }

  private:
    hal::Status write_speeds(std::int16_t left, std::int16_t right);
    hal::Status write_with_retries(std::uint8_t reg, const std::uint8_t *data, std::size_t size);
    hal::Status read_with_retries(std::uint8_t reg, std::uint8_t *out, std::size_t size,
                                  bool zero_is_error);
    bool record_attempt(hal::Status status);
    void pause();

    hal::I2cBus &bus_;
    MotorDriverConfig config_;
    SleepUsFn sleep_;
    bool initialised_ = false;
    bool clamped_ = false;
    WheelSpeeds commanded_;
    std::uint16_t supply_mv_ = 0;
    bool supply_low_ = false;
    I2cErrorCounts errors_;
};

} // namespace drive::drivers
