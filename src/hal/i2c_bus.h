#pragma once

// I²C bus interface. Drivers depend only on this, so unit tests can use a
// fake bus (tests/unit/fakes/). The Linux implementation is LinuxI2cBus.

#include "hal/status.h"

#include <cerrno>
#include <cstddef>
#include <cstdint>

namespace drive::hal {

// Largest data size of one register read or write, in bytes (the register
// byte not counted). The motor driver's largest transfer is 16 bytes (the
// encoder totals). Implementations may use a fixed buffer of this size.
constexpr std::size_t kMaxI2cTransferSize = 32;

// Highest 7-bit address.
constexpr std::uint8_t kMaxI2cAddress = 0x7F;

class I2cBus {
  public:
    virtual ~I2cBus() = default;

    // One transfer: START, address + W, [reg, data...], STOP. size may be 0,
    // which writes only the register byte.
    virtual Status write_register(std::uint8_t address, std::uint8_t reg, const std::uint8_t *data,
                                  std::size_t size) = 0;

    // Writes [reg], then a repeated START and reads size bytes into out:
    // START, address + W, reg, START, address + R, data..., STOP. On failure
    // the contents of out are unspecified.
    virtual Status read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                                 std::size_t size) = 0;
};

// Argument checks shared by every I2cBus implementation, so the real bus and
// the fakes reject the same calls with the same errors:
// - EINVAL: address above 0x7F, or a null pointer with size > 0
// - EINVAL: a read of 0 bytes
// - EMSGSIZE: size above kMaxI2cTransferSize
inline Status check_i2c_write_args(std::uint8_t address, const std::uint8_t *data,
                                   std::size_t size) {
    if (address > kMaxI2cAddress || (data == nullptr && size > 0)) {
        return Status::from_errno(EINVAL);
    }
    if (size > kMaxI2cTransferSize) {
        return Status::from_errno(EMSGSIZE);
    }
    return Status::success();
}

inline Status check_i2c_read_args(std::uint8_t address, const std::uint8_t *out, std::size_t size) {
    if (address > kMaxI2cAddress || out == nullptr || size == 0) {
        return Status::from_errno(EINVAL);
    }
    if (size > kMaxI2cTransferSize) {
        return Status::from_errno(EMSGSIZE);
    }
    return Status::success();
}

} // namespace drive::hal
