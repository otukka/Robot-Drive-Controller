#include "fake_pwm.h"

#include <cerrno>

namespace drive::fakes {

hal::Status FakePwm::record(PwmCall::Op op, std::uint32_t value, hal::Status status) {
    calls_.push_back(PwmCall{op, value, status.error()});
    return status;
}

hal::Status FakePwm::set_period_ns(std::uint32_t period_ns) {
    hal::Status status = errors_.take();
    if (status.is_ok() && (period_ns == 0 || period_ns < duty_ns_)) {
        status = hal::Status::from_errno(EINVAL);
    }
    if (status.is_ok()) {
        period_ns_ = period_ns;
    }
    return record(PwmCall::Op::Period, period_ns, status);
}

hal::Status FakePwm::set_duty_ns(std::uint32_t duty_ns) {
    hal::Status status = errors_.take();
    if (status.is_ok() && duty_ns > period_ns_) {
        status = hal::Status::from_errno(EINVAL);
    }
    if (status.is_ok()) {
        duty_ns_ = duty_ns;
    }
    return record(PwmCall::Op::Duty, duty_ns, status);
}

hal::Status FakePwm::set_enabled(bool enabled) {
    hal::Status status = errors_.take();
    if (status.is_ok() && enabled && period_ns_ == 0) {
        status = hal::Status::from_errno(EINVAL);
    }
    if (status.is_ok()) {
        enabled_ = enabled;
    }
    return record(PwmCall::Op::Enable, enabled ? 1u : 0u, status);
}

std::uint32_t FakePwm::period_ns() const {
    return period_ns_;
}

std::uint32_t FakePwm::duty_ns() const {
    return duty_ns_;
}

bool FakePwm::enabled() const {
    return enabled_;
}

ErrorInjector &FakePwm::errors() {
    return errors_;
}

const std::vector<PwmCall> &FakePwm::calls() const {
    return calls_;
}

void FakePwm::clear_calls() {
    calls_.clear();
}

} // namespace drive::fakes
