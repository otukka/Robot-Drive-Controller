#pragma once

// Monotonic time source. Logic that needs the time takes a Clock, so unit
// tests can use a fake one (tests/unit/fakes/) and control time exactly.

#include <cstdint>

namespace drive::hal {

class Clock {
  public:
    virtual ~Clock() = default;

    // Milliseconds on a monotonic clock. Wraps at 2^32 (about 49.7 days), as
    // the protocol's timestamps do, so compare times by unsigned difference:
    // `now - then >= timeout`, never `now >= then + timeout`.
    virtual std::uint32_t now_ms() const = 0;
};

// CLOCK_MONOTONIC: unaffected by changes to the wall-clock time.
class MonotonicClock final : public Clock {
  public:
    std::uint32_t now_ms() const override;
};

} // namespace drive::hal
