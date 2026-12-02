#pragma once

// FakeClock: a Clock for unit tests. Time moves only when the test says so.

#include "hal/clock.h"

#include <cstdint>

namespace drive::fakes {

class FakeClock final : public hal::Clock {
  public:
    explicit FakeClock(std::uint32_t start_ms = 0);

    std::uint32_t now_ms() const override;

    void set(std::uint32_t ms);
    // Wraps at 2^32, as the real clock does.
    void advance(std::uint32_t ms);

  private:
    std::uint32_t now_ms_;
};

} // namespace drive::fakes
