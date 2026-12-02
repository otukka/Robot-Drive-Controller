#pragma once

// Clock on Linux CLOCK_MONOTONIC: unaffected by changes to the wall-clock
// time.

#include "hal/clock.h"

namespace drive::hal {

class MonotonicClock final : public Clock {
  public:
    std::uint32_t now_ms() const override;
};

} // namespace drive::hal
