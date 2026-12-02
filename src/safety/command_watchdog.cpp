#include "safety/command_watchdog.h"

namespace drive::safety {

CommandWatchdog::CommandWatchdog(std::uint32_t timeout_ms) : timeout_ms_(timeout_ms) {
}

void CommandWatchdog::feed(std::uint32_t now_ms, Mode mode) {
    last_ms_ = now_ms;
    active_ = mode == Mode::Driving;
}

void CommandWatchdog::deactivate() {
    active_ = false;
}

bool CommandWatchdog::active() const {
    return active_;
}

bool CommandWatchdog::expired(std::uint32_t now_ms) const {
    return active_ && static_cast<std::uint32_t>(now_ms - last_ms_) >= timeout_ms_;
}

std::uint32_t CommandWatchdog::timeout_ms() const {
    return timeout_ms_;
}

std::uint32_t CommandWatchdog::last_feed_ms() const {
    return last_ms_;
}

} // namespace drive::safety
