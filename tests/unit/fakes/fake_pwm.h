#pragma once

// FakePwm: a PwmChannel for unit tests. Keeps the output state, records every
// call (failed ones included) and can inject errors. Like the Linux PWM core,
// it rejects with EINVAL a duty cycle above the period, a period below the
// duty cycle, and enabling with a period of 0.

#include "error_injector.h"
#include "hal/pwm_channel.h"

#include <cstdint>
#include <vector>

namespace drive::fakes {

struct PwmCall {
    enum class Op { Period, Duty, Enable };

    Op op = Op::Period;
    std::uint32_t value = 0; // ns, or 0/1 for Enable
    int error = 0;           // errno of the result, 0 on success
};

class FakePwm final : public hal::PwmChannel {
  public:
    // The state after the last successful calls. Starts at 0 / 0 / disabled,
    // as a freshly exported sysfs channel.
    std::uint32_t period_ns() const {
        return period_ns_;
    }
    std::uint32_t duty_ns() const {
        return duty_ns_;
    }
    bool enabled() const {
        return enabled_;
    }

    // Injected errors take precedence over the range checks. A failed call
    // changes no state.
    ErrorInjector &errors() {
        return errors_;
    }

    const std::vector<PwmCall> &calls() const {
        return calls_;
    }
    void clear_calls() {
        calls_.clear();
    }

    hal::Status set_period_ns(std::uint32_t period_ns) override;
    hal::Status set_duty_ns(std::uint32_t duty_ns) override;
    hal::Status set_enabled(bool enabled) override;

  private:
    hal::Status record(PwmCall::Op op, std::uint32_t value, hal::Status status);

    std::uint32_t period_ns_ = 0;
    std::uint32_t duty_ns_ = 0;
    bool enabled_ = false;
    std::vector<PwmCall> calls_;
    ErrorInjector errors_;
};

} // namespace drive::fakes
