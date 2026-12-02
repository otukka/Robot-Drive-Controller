#include "hal/i2c_bus.h"

#include <cerrno>

namespace drive::hal {

Status check_i2c_write_args(std::uint8_t address, const std::uint8_t *data, std::size_t size) {
    if (address > kMaxI2cAddress || (data == nullptr && size > 0)) {
        return Status::from_errno(EINVAL);
    }
    if (size > kMaxI2cTransferSize) {
        return Status::from_errno(EMSGSIZE);
    }
    return Status::success();
}

Status check_i2c_read_args(std::uint8_t address, const std::uint8_t *out, std::size_t size) {
    if (address > kMaxI2cAddress || out == nullptr || size == 0) {
        return Status::from_errno(EINVAL);
    }
    if (size > kMaxI2cTransferSize) {
        return Status::from_errno(EMSGSIZE);
    }
    return Status::success();
}

} // namespace drive::hal
