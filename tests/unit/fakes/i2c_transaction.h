#pragma once

// One call recorded by FakeI2cBus.

#include <cstdint>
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

} // namespace drive::fakes
