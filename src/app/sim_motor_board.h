#pragma once

// A simulated Hiwonder motor board, for drive-controller-fake: an I2cBus with
// one device, a 256-byte register file. The supply register reads 4200 mV.
// Each motor's encoder total grows by its speed register (pulses per 10 ms)
// over time, as an ideal closed loop would. Speed changes are logged in
// verbose mode.

#include "drivers/hiwonder_registers.h"
#include "hal/i2c_bus.h"
#include "hal/monotonic_clock.h"

#include <cstddef>
#include <cstdint>

namespace drive::app {

class SimMotorBoard final : public hal::I2cBus {
  public:
    // A board at this 7-bit address. Transfers to other addresses fail with
    // ENXIO, as a NACK does.
    explicit SimMotorBoard(std::uint8_t address);

    hal::Status write_register(std::uint8_t address, std::uint8_t reg, const std::uint8_t *data,
                               std::size_t size) override;
    hal::Status read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                              std::size_t size) override;

  private:
    hal::Status check(std::uint8_t address, hal::Status args) const;
    // Advances the encoder totals to now from the speed registers.
    void integrate();

    std::uint8_t address_;
    std::uint8_t registers_[256] = {};
    std::int64_t travel_[drivers::hiwonder::kChannels] = {}; // pulses × 10
    std::int8_t last_logged_[drivers::hiwonder::kChannels] = {};
    hal::MonotonicClock clock_;
    std::uint32_t last_ms_ = 0;
};

} // namespace drive::app
