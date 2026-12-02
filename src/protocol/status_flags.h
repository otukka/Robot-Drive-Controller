#pragma once

// Status flags of FEEDBACK and PONG (docs/protocol.md, "Status flags").

#include <cstdint>

namespace drive::protocol {

// Status flags, one bit each. The low byte holds the lockout reasons: while any
// of them is set, the controller is locked out in the safe state and ignores
// DRIVE until a RESET clears them. The high byte holds state flags. Bits not
// listed here are reserved: sent as 0, ignored by receivers.
enum class StatusFlag : std::uint16_t {
    // Lockout reasons. Each stays set until a RESET clears it.
    Timeout = 1u << 0,          // the command watchdog expired while driving
    NoMotorPower = 1u << 1,     // supply voltage fell below the configured threshold
    MotorDriverError = 1u << 2, // an I²C transfer to the motor driver failed
    ServoError = 1u << 3,       // a steering PWM write failed
    Estop = 1u << 4,            // an ESTOP was received
    Startup = 1u << 5,          // the controller has started (or restarted)
    // State.
    SafeState = 1u << 8, // motors stopped and steering centred, for any reason
    Limited = 1u << 9,   // the current command was clamped to a speed or steering limit
};

constexpr std::uint16_t kLockoutReasons = 0x003F;
// All flags this version defines.
constexpr std::uint16_t kKnownStatusFlags = 0x033F;

// A set of status flags. Keeps unknown bits as they are, so a decoded value
// re-encodes to the same bytes.
class StatusFlags {
  public:
    constexpr StatusFlags() = default;
    constexpr explicit StatusFlags(std::uint16_t bits) : bits_(bits) {
    }

    constexpr bool has(StatusFlag flag) const {
        return (bits_ & static_cast<std::uint16_t>(flag)) != 0;
    }
    constexpr void set(StatusFlag flag, bool on = true) {
        if (on) {
            bits_ = static_cast<std::uint16_t>(bits_ | static_cast<std::uint16_t>(flag));
        } else {
            clear(flag);
        }
    }
    constexpr void clear(StatusFlag flag) {
        bits_ = static_cast<std::uint16_t>(bits_ & ~static_cast<std::uint16_t>(flag));
    }
    constexpr std::uint16_t bits() const {
        return bits_;
    }
    // True if any lockout reason is set.
    constexpr bool locked_out() const {
        return (bits_ & kLockoutReasons) != 0;
    }

  private:
    std::uint16_t bits_ = 0;
};

} // namespace drive::protocol
