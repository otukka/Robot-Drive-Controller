#include "safety/lockout.h"

#include <cstdio>
#include <cstring>

namespace drive::safety {

using protocol::StatusFlag;

bool Lockout::raise(StatusFlag reason) {
    const auto bit = static_cast<std::uint16_t>(reason) & protocol::kLockoutReasons;
    const bool event = !locked_out() || (reasons_ & bit) == 0 || reason == StatusFlag::Estop;
    reasons_ = static_cast<std::uint16_t>(reasons_ | bit);
    if (event) {
        lockout_id_ = static_cast<std::uint16_t>(lockout_id_ + 1);
    }
    return event;
}

void Lockout::clear(StatusFlag reason) {
    reasons_ = static_cast<std::uint16_t>(reasons_ & ~static_cast<std::uint16_t>(reason));
}

const char *flag_name(StatusFlag flag) {
    switch (flag) {
    case StatusFlag::Timeout:
        return "TIMEOUT";
    case StatusFlag::NoMotorPower:
        return "NO_MOTOR_POWER";
    case StatusFlag::MotorDriverError:
        return "MOTOR_DRIVER_ERROR";
    case StatusFlag::ServoError:
        return "SERVO_ERROR";
    case StatusFlag::Estop:
        return "ESTOP";
    case StatusFlag::Startup:
        return "STARTUP";
    case StatusFlag::SafeState:
        return "SAFE_STATE";
    case StatusFlag::Limited:
        return "LIMITED";
    }
    return "?";
}

const char *reason_names(std::uint16_t reasons, char *out, std::size_t out_size) {
    if (out_size == 0) {
        return out;
    }
    out[0] = '\0';
    std::size_t used = 0;
    for (unsigned bit = 0; bit < 8; ++bit) {
        const auto flag = static_cast<std::uint16_t>(1u << bit);
        if ((reasons & protocol::kLockoutReasons & flag) == 0) {
            continue;
        }
        const int n = std::snprintf(out + used, out_size - used, "%s%s", used ? "," : "",
                                    flag_name(static_cast<StatusFlag>(flag)));
        if (n < 0 || static_cast<std::size_t>(n) >= out_size - used) {
            out[used] = '\0'; // doesn't fit: keep only whole names
            break;
        }
        used += static_cast<std::size_t>(n);
    }
    if (used == 0) {
        std::snprintf(out, out_size, "-");
    }
    return out;
}

bool Lockout::reset_matches(std::uint16_t lockout_id) const {
    return locked_out() && lockout_id == lockout_id_;
}

bool Lockout::locked_out() const {
    return (reasons_ & protocol::kLockoutReasons) != 0;
}

bool Lockout::has(protocol::StatusFlag reason) const {
    return (reasons_ & static_cast<std::uint16_t>(reason)) != 0;
}

std::uint16_t Lockout::reasons() const {
    return reasons_;
}

std::uint16_t Lockout::lockout_id() const {
    return lockout_id_;
}

} // namespace drive::safety
