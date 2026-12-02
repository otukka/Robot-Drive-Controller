#include "fake_i2c_bus.h"

#include <cerrno>
#include <cstring>
#include <utility>

namespace drive::fakes {

void FakeI2cBus::add_device(std::uint8_t address) {
    devices_[address] = RegisterFile{};
}

void FakeI2cBus::remove_device(std::uint8_t address) {
    devices_.erase(address);
}

void FakeI2cBus::set_registers(std::uint8_t address, std::uint8_t reg,
                               std::vector<std::uint8_t> bytes) {
    RegisterFile &file = devices_.at(address);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        file[static_cast<std::uint8_t>(reg + i)] = bytes[i];
    }
}

std::vector<std::uint8_t> FakeI2cBus::registers(std::uint8_t address, std::uint8_t reg,
                                                std::size_t count) const {
    const RegisterFile &file = devices_.at(address);
    std::vector<std::uint8_t> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = file[static_cast<std::uint8_t>(reg + i)];
    }
    return out;
}

hal::Status FakeI2cBus::write_register(std::uint8_t address, std::uint8_t reg,
                                       const std::uint8_t *data, std::size_t size) {
    I2cTransaction t;
    t.kind = I2cTransaction::Kind::Write;
    t.address = address;
    t.reg = reg;

    hal::Status status = hal::check_i2c_write_args(address, data, size);
    if (status.is_ok()) {
        t.data.assign(data, data + size);
        status = errors_.take();
    }
    if (status.is_ok() && sda_ == Sda::Released) {
        const auto it = devices_.find(address);
        if (it == devices_.end()) {
            status = hal::Status::from_errno(ENXIO);
        } else {
            for (std::size_t i = 0; i < size; ++i) {
                it->second[static_cast<std::uint8_t>(reg + i)] = data[i];
            }
        }
    }
    t.error = status.error();
    transactions_.push_back(std::move(t));
    return status;
}

hal::Status FakeI2cBus::read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                                      std::size_t size) {
    I2cTransaction t;
    t.kind = I2cTransaction::Kind::Read;
    t.address = address;
    t.reg = reg;

    hal::Status status = hal::check_i2c_read_args(address, out, size);
    if (status.is_ok()) {
        status = errors_.take();
    }
    if (status.is_ok()) {
        if (sda_ == Sda::HeldLow) {
            std::memset(out, 0, size);
        } else {
            const auto it = devices_.find(address);
            if (it == devices_.end()) {
                status = hal::Status::from_errno(ENXIO);
            } else {
                for (std::size_t i = 0; i < size; ++i) {
                    out[i] = it->second[static_cast<std::uint8_t>(reg + i)];
                }
            }
        }
    }
    if (status.is_ok()) {
        t.data.assign(out, out + size);
    }
    t.error = status.error();
    transactions_.push_back(std::move(t));
    return status;
}

void FakeI2cBus::set_sda(Sda state) {
    sda_ = state;
}

ErrorInjector &FakeI2cBus::errors() {
    return errors_;
}

const std::vector<I2cTransaction> &FakeI2cBus::transactions() const {
    return transactions_;
}

void FakeI2cBus::clear_transactions() {
    transactions_.clear();
}

} // namespace drive::fakes
