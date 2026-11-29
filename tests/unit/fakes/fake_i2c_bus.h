#pragma once

// FakeI2cBus: an I2cBus for unit tests. Each device added to it has a 256-byte
// register file. Writes store their data from the register on, reads return
// it, both auto-incrementing (wrapping at 0xFF). Every call is recorded,
// failed ones included, and errors can be injected.

#include "error_injector.h"
#include "hal/i2c_bus.h"

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace drive::fakes {

struct I2cTransaction {
    enum class Kind { Write, Read };

    Kind kind = Kind::Write;
    std::uint8_t address = 0;
    std::uint8_t reg = 0;
    std::vector<std::uint8_t> data; // bytes written, or bytes returned by a read
    int error = 0;                  // errno of the result, 0 on success
};

class FakeI2cBus final : public hal::I2cBus {
  public:
    // A device that ACKs at this address, with all registers 0. Transfers to
    // an address with no device fail with ENXIO, as a NACK does on the board.
    void add_device(std::uint8_t address);
    void remove_device(std::uint8_t address);

    // Sets registers directly, without recording a transaction.
    void set_registers(std::uint8_t address, std::uint8_t reg, std::vector<std::uint8_t> bytes);
    // Reads registers directly, without recording a transaction.
    std::vector<std::uint8_t> registers(std::uint8_t address, std::uint8_t reg,
                                        std::size_t count) const;

    // SDA held low: every transfer gets an ACK, reads return all zeros, and
    // writes have no effect, whether a device is present or not. This is how
    // a stuck bus looks on the board (docs/motor-driver.md).
    void set_sda_held_low(bool held) {
        sda_held_low_ = held;
    }

    // Injected errors take precedence over everything else except the
    // argument checks. A failed call is recorded, but changes no register.
    ErrorInjector &errors() {
        return errors_;
    }

    const std::vector<I2cTransaction> &transactions() const {
        return transactions_;
    }
    void clear_transactions() {
        transactions_.clear();
    }

    hal::Status write_register(std::uint8_t address, std::uint8_t reg, const std::uint8_t *data,
                               std::size_t size) override;
    hal::Status read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                              std::size_t size) override;

  private:
    using RegisterFile = std::array<std::uint8_t, 256>;

    std::map<std::uint8_t, RegisterFile> devices_;
    std::vector<I2cTransaction> transactions_;
    ErrorInjector errors_;
    bool sda_held_low_ = false;
};

} // namespace drive::fakes
