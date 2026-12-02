#pragma once

// One call recorded by FakePwm.

#include <cstdint>

namespace drive::fakes {

struct PwmCall {
    enum class Op { Period, Duty, Enable };

    Op op = Op::Period;
    std::uint32_t value = 0; // ns, or 0/1 for Enable
    int error = 0;           // errno of the result, 0 on success
};

} // namespace drive::fakes
