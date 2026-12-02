#pragma once

// The command watchdog (docs/protocol.md, "Command timeout"): a deadline from
// the last accepted DRIVE or STOP, active only while the robot is driving.
// When it expires, the controller goes to the safe state and locks out with
// TIMEOUT. Pure code: the caller supplies the time.

#include <cstdint>

namespace drive::safety {

class CommandWatchdog {
  public:
    // What the robot does after an accepted command.
    enum class Mode {
        Driving, // a DRIVE while not locked out: the watchdog is active
        Stopped, // a STOP, or a DRIVE while locked out: the watchdog is inactive
    };

    explicit CommandWatchdog(std::uint32_t timeout_ms);

    // An accepted DRIVE or STOP at now_ms. Restarts the deadline, and
    // activates or deactivates the watchdog according to mode.
    void feed(std::uint32_t now_ms, Mode mode);

    // Stops watching, as on entering the safe state. The deadline is kept,
    // but expired() stays false until a feed() with Mode::Driving.
    void deactivate();

    // True while the watchdog is watching: the robot drives, and expired()
    // can become true.
    bool active() const;

    // True if active and no command has been fed for timeout_ms or more. Times
    // are monotonic ms and may wrap.
    bool expired(std::uint32_t now_ms) const;

    std::uint32_t timeout_ms() const;
    // Time of the last feed().
    std::uint32_t last_feed_ms() const;

  private:
    std::uint32_t timeout_ms_;
    std::uint32_t last_ms_ = 0;
    // True while the robot drives: only then can the watchdog expire. A
    // stopped robot doesn't need it.
    bool active_ = false;
};

} // namespace drive::safety
