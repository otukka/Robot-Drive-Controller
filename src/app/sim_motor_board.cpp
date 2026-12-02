#include "app/sim_motor_board.h"

#include <spdlog/spdlog.h>

#include <cerrno>
#include <cstring>

namespace drive::app {

namespace hw = drivers::hiwonder;

SimMotorBoard::SimMotorBoard(std::uint8_t address) : address_(address) {
    registers_[hw::kRegSupply] = 4200 & 0xFF;
    registers_[hw::kRegSupply + 1] = 4200 >> 8;
    last_ms_ = clock_.now_ms();
}

hal::Status SimMotorBoard::write_register(std::uint8_t address, std::uint8_t reg,
                                          const std::uint8_t *data, std::size_t size) {
    const hal::Status status = check(address, hal::check_i2c_write_args(address, data, size));
    if (!status.is_ok()) {
        return status;
    }
    integrate();
    for (std::size_t i = 0; i < size; ++i) {
        registers_[static_cast<std::uint8_t>(reg + i)] = data[i];
    }
    if (reg == hw::kRegFixedSpeed && size == hw::kSpeedSize) {
        const auto *s = reinterpret_cast<const std::int8_t *>(data);
        if (std::memcmp(s, last_logged_, sizeof last_logged_) != 0) {
            std::memcpy(last_logged_, s, sizeof last_logged_);
            spdlog::debug("sim: motor speeds M1 {}, M2 {}, M3 {}, M4 {}", s[0], s[1], s[2], s[3]);
        }
    }
    return status;
}

hal::Status SimMotorBoard::read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                                         std::size_t size) {
    const hal::Status status = check(address, hal::check_i2c_read_args(address, out, size));
    if (!status.is_ok()) {
        return status;
    }
    integrate();
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = registers_[static_cast<std::uint8_t>(reg + i)];
    }
    return status;
}

hal::Status SimMotorBoard::check(std::uint8_t address, hal::Status args) const {
    if (!args.is_ok()) {
        return args;
    }
    return address == address_ ? args : hal::Status::from_errno(ENXIO);
}

void SimMotorBoard::integrate() {
    const std::uint32_t now = clock_.now_ms();
    const std::uint32_t dt_ms = now - last_ms_;
    last_ms_ = now;
    for (std::size_t m = 0; m < hw::kChannels; ++m) {
        const auto speed = static_cast<std::int8_t>(registers_[hw::kRegFixedSpeed + m]);
        // Pulses per 10 ms × ms, so the total is this over 10.
        travel_[m] += static_cast<std::int64_t>(speed) * dt_ms;
        const auto total = static_cast<std::uint32_t>(travel_[m] / 10);
        std::uint8_t *p = &registers_[hw::kRegEncoderTotal + 4 * m];
        p[0] = static_cast<std::uint8_t>(total);
        p[1] = static_cast<std::uint8_t>(total >> 8);
        p[2] = static_cast<std::uint8_t>(total >> 16);
        p[3] = static_cast<std::uint8_t>(total >> 24);
    }
}

} // namespace drive::app
