#pragma once

// FakeI2cBus: an I2cBus for unit tests. Each device added to it has a 256-byte
// register file. Writes store their data from the register on, reads return
// it, both auto-incrementing (wrapping at 0xFF). Every call is recorded,
// failed ones included, and errors can be injected.

#include "error_injector.h"
#include "hal/i2c_bus.h"
#include "i2c_transaction.h"

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace drive::fakes {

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

    // The state of the SDA line. Held low, every transfer gets an ACK, reads
    // return all zeros, and writes have no effect, whether a device is
    // present or not. This is how a stuck bus looks on the board
    // (docs/motor-driver.md).
    enum class Sda {
        Released, // normal operation
        HeldLow,  // stuck bus
    };
    void set_sda(Sda state) {
        sda_ = state;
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
    Sda sda_ = Sda::Released;
};

} // namespace drive::fakes
