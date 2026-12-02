#pragma once

// The lockout of the safe state: which lockout reasons are set and the
// lockout_id that names the current lockout. The rules are docs/protocol.md,
// "Lockout and reset". Pure code: the controller does the hardware side (stopping the
// motors, re-initialising a driver) and tells the lockout the outcome.

#include "protocol/codec.h"

#include <cstddef>
#include <cstdint>

namespace drive::safety {

class Lockout {
  public:
    // Starts with no reason set and lockout_id 0. The controller raises
    // STARTUP at once, which makes lockout_id 1.
    Lockout() = default;

    // Sets a lockout reason. It is a lockout event, and lockout_id goes up by 1
    // (wrapping), when it wasn't locked out before, when the reason
    // wasn't set yet, or for every ESTOP. Returns true for a lockout event.
    // `reason` must be one of the lockout reasons (low byte), not a state flag.
    bool raise(protocol::StatusFlag reason);

    // True if a RESET carrying lockout_id may clear the lockout: it is locked
    // out and lockout_id is the current one.
    bool reset_matches(std::uint16_t lockout_id) const {
        return locked_out() && lockout_id == lockout_id_;
    }

    // Clears one reason, as a RESET does once its cause has gone. lockout_id
    // doesn't change, so a reason that stays set keeps the same lockout.
    void clear(protocol::StatusFlag reason);

    bool locked_out() const {
        return (reasons_ & protocol::kLockoutReasons) != 0;
    }
    bool has(protocol::StatusFlag reason) const {
        return (reasons_ & static_cast<std::uint16_t>(reason)) != 0;
    }
    // The lockout reasons that are set, as status flag bits (low byte only).
    std::uint16_t reasons() const {
        return reasons_;
    }
    std::uint16_t lockout_id() const {
        return lockout_id_;
    }

  private:
    std::uint16_t reasons_ = 0;
    std::uint16_t lockout_id_ = 0;
};

// The protocol name of a status flag ("ESTOP", "TIMEOUT", ...), or "?" for a
// value that isn't one flag.
const char *flag_name(protocol::StatusFlag flag);

// Writes the names of the lockout reasons in `reasons`, comma-separated, to out
// (always NUL-terminated), or "-" for none. Returns out.
const char *reason_names(std::uint16_t reasons, char *out, std::size_t out_size);

} // namespace drive::safety
