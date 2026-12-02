#include "hal/monotonic_clock.h"

#include <time.h>

namespace drive::hal {

std::uint32_t MonotonicClock::now_ms() const {
    timespec ts{};
    // CLOCK_MONOTONIC can't fail with a valid timespec pointer.
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const auto ms = static_cast<std::uint64_t>(ts.tv_sec) * 1000u +
                    static_cast<std::uint64_t>(ts.tv_nsec) / 1000000u;
    return static_cast<std::uint32_t>(ms);
}

} // namespace drive::hal
