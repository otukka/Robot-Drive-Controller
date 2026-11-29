#pragma once

// PWM output interface. Drivers depend only on this, so unit tests can use a
// fake channel (tests/unit/fakes/). The Linux implementation is SysfsPwm.

#include "hal/status.h"

#include <cstdint>

namespace drive::hal {

// One PWM output. Times are in nanoseconds, as in the Linux PWM sysfs API.
//
// The Linux PWM core rejects (EINVAL) a duty cycle longer than the period,
// and enabling with a period of 0. So set the period before the duty cycle,
// and when shortening the period, lower the duty cycle first.
//
// Nothing here changes the output on its own: no call is made on
// construction or destruction. The safe state (steering centred) is up to the
// caller.
class PwmChannel {
  public:
    virtual ~PwmChannel() = default;

    virtual Status set_period_ns(std::uint32_t period_ns) = 0;
    virtual Status set_duty_ns(std::uint32_t duty_ns) = 0;
    virtual Status set_enabled(bool enabled) = 0;
};

} // namespace drive::hal
