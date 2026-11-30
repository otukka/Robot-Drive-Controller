#pragma once

// Driver for the steering servo on a hardware PWM channel: 50 Hz, pulse width
// from the steering angle. See docs/drivers.md.
//
// The angle maps to the pulse width linearly on each side of the centre,
// through two calibration points: the pulse at full left lock and the pulse at
// full right lock. Angles beyond the locks are clamped. Integer arithmetic
// only (the MT7688 has no FPU).

#include "hal/pwm_channel.h"
#include "hal/status.h"

#include <cstdint>

namespace drive::drivers {

struct SteeringDriverConfig {
    std::uint32_t period_us = 20000; // 50 Hz
    std::uint32_t centre_us = 1500;  // pulse for straight ahead
    // Full lock on each side: the steering angle (positive, mrad) and the
    // pulse that gives it. Either pulse may be above or below the centre,
    // depending on how the servo is mounted. Defaults: Hiwonder's ±36°
    // (0.628 rad) at 1:1 servo to steering, 500–2500 µs over 180°.
    std::uint16_t left_limit_mrad = 628;
    std::uint32_t left_us = 1900;
    std::uint16_t right_limit_mrad = 628;
    std::uint32_t right_us = 1100;
    // Pulse range the servo accepts. Centre and both lock pulses must lie in
    // it, and it must be shorter than the period.
    std::uint32_t min_pulse_us = 500;
    std::uint32_t max_pulse_us = 2500;
};

// nullptr if config is usable, otherwise what is wrong with it.
const char *check_config(const SteeringDriverConfig &config);

// Pulse width in ns for a steering angle (mrad, + left), clamped to the locks.
// clamped is set to whether the angle was beyond a lock. config must pass
// check_config().
std::uint32_t steering_pulse_ns(const SteeringDriverConfig &config, int angle_mrad, bool &clamped);

class SteeringDriver {
  public:
    // Doesn't touch the channel. The config is copied.
    SteeringDriver(hal::PwmChannel &pwm, const SteeringDriverConfig &config);

    // Sets the period, the centre pulse and enables the output. On success the
    // servo is ready: set_angle_mrad() is allowed. Any failure here or later
    // makes it not ready, until init() or centre() succeeds. EINVAL, with no
    // PWM call, if check_config() rejects the config.
    hal::Status init();
    bool ready() const {
        return ready_;
    }

    // Steering angle in mrad, + left (REP 103), clamped to the locks;
    // last_command_clamped() says whether it was. One duty-cycle write.
    // ENODEV, with no PWM call, while not ready.
    hal::Status set_angle_mrad(int angle_mrad);

    // Steers straight ahead. When ready, one duty-cycle write; otherwise the
    // whole init() sequence. Allowed at any time.
    hal::Status centre();

    // The pulse of the last successful write, in ns, or 0 before one.
    std::uint32_t duty_ns() const {
        return duty_ns_;
    }
    bool last_command_clamped() const {
        return clamped_;
    }
    // Calls (init, set_angle_mrad, centre) that failed since construction,
    // and the error of the last one.
    std::uint32_t failures() const {
        return failures_;
    }
    hal::Status last_error() const {
        return last_error_;
    }
    const SteeringDriverConfig &config() const {
        return config_;
    }

  private:
    hal::Status write_duty(std::uint32_t duty_ns);
    hal::Status fail(hal::Status status);

    hal::PwmChannel &pwm_;
    SteeringDriverConfig config_;
    bool ready_ = false;
    bool clamped_ = false;
    std::uint32_t duty_ns_ = 0;
    std::uint32_t failures_ = 0;
    hal::Status last_error_;
};

} // namespace drive::drivers
