#include "fake_clock.h"

namespace drive::fakes {

FakeClock::FakeClock(std::uint32_t start_ms) : now_ms_(start_ms) {
}

std::uint32_t FakeClock::now_ms() const {
    return now_ms_;
}

void FakeClock::set(std::uint32_t ms) {
    now_ms_ = ms;
}

void FakeClock::advance(std::uint32_t ms) {
    now_ms_ += ms;
}

} // namespace drive::fakes
