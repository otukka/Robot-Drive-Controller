#pragma once

// A simulated PWM channel for drive-controller-fake. It keeps its state and
// rejects what the Linux PWM core rejects (pwm_channel.h). Pulse and enable
// changes are logged in verbose mode.

#include "hal/pwm_channel.h"

#include <cstdint>

namespace drive::app {

class SimPwm final : public hal::PwmChannel {
  public:
    hal::Status set_period_ns(std::uint32_t period_ns) override;
    hal::Status set_duty_ns(std::uint32_t duty_ns) override;
    hal::Status set_enabled(bool enabled) override;

  private:
    std::uint32_t period_ns_ = 0;
    std::uint32_t duty_ns_ = 0;
    bool enabled_ = false;
};

} // namespace drive::app
