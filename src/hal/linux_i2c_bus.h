#pragma once

// I2cBus on a Linux i2c-dev node (/dev/i2c-N), using ioctl(I2C_RDWR) so a
// register read is one combined transfer with a repeated START.

#include "hal/i2c_bus.h"

namespace drive::hal {

class LinuxI2cBus final : public I2cBus {
  public:
    LinuxI2cBus() = default;
    ~LinuxI2cBus() override;

    LinuxI2cBus(const LinuxI2cBus &) = delete;
    LinuxI2cBus &operator=(const LinuxI2cBus &) = delete;

    // Opens the device node, for example "/dev/i2c-0". Opening doesn't touch
    // the bus. Closes any node opened before.
    Status open(const char *device);
    void close();
    bool is_open() const {
        return fd_ >= 0;
    }

    // Errors: the argument checks in i2c_bus.h, EBADF if not open, otherwise
    // the errno from the kernel driver. With i2c-mt7621, a NACK (no device
    // at the address) gives ENXIO, and a bus held low gives ETIMEDOUT after
    // about 1 s.
    Status write_register(std::uint8_t address, std::uint8_t reg, const std::uint8_t *data,
                          std::size_t size) override;
    Status read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                         std::size_t size) override;

  private:
    int fd_ = -1;
};

} // namespace drive::hal
