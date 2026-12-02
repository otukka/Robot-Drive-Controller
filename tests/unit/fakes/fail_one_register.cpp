#include "fail_one_register.h"

#include <cerrno>

namespace drive::fakes {

FailOneRegister::FailOneRegister(FakeI2cBus &inner, std::uint8_t reg) : inner_(inner), reg_(reg) {
}

hal::Status FailOneRegister::write_register(std::uint8_t address, std::uint8_t reg,
                                            const std::uint8_t *data, std::size_t size) {
    if (reg == reg_) {
        return hal::Status::from_errno(EIO);
    }
    return inner_.write_register(address, reg, data, size);
}

hal::Status FailOneRegister::read_register(std::uint8_t address, std::uint8_t reg,
                                           std::uint8_t *out, std::size_t size) {
    return inner_.read_register(address, reg, out, size);
}

} // namespace drive::fakes
