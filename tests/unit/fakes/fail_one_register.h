#pragma once

// An I2cBus that passes everything to a FakeI2cBus, except that writes to
// one register fail with EIO.

#include "fake_i2c_bus.h"
#include "hal/i2c_bus.h"

#include <cstddef>
#include <cstdint>

namespace drive::fakes {

class FailOneRegister final : public hal::I2cBus {
  public:
    FailOneRegister(FakeI2cBus &inner, std::uint8_t reg);
    hal::Status write_register(std::uint8_t address, std::uint8_t reg, const std::uint8_t *data,
                               std::size_t size) override;
    hal::Status read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                              std::size_t size) override;

  private:
    FakeI2cBus &inner_;
    std::uint8_t reg_;
};

} // namespace drive::fakes
