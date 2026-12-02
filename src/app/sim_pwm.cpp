#include "app/sim_pwm.h"

#include "app/log.h"

#include <cerrno>

namespace drive::app {

hal::Status SimPwm::set_period_ns(std::uint32_t period_ns) {
    if (period_ns == 0 || period_ns < duty_ns_) {
        return hal::Status::from_errno(EINVAL);
    }
    period_ns_ = period_ns;
    return hal::Status::success();
}

hal::Status SimPwm::set_duty_ns(std::uint32_t duty_ns) {
    if (duty_ns > period_ns_) {
        return hal::Status::from_errno(EINVAL);
    }
    duty_ns_ = duty_ns;
    log_verbose("sim: servo pulse %u us", static_cast<unsigned>(duty_ns / 1000));
    return hal::Status::success();
}

hal::Status SimPwm::set_enabled(bool enabled) {
    if (enabled && period_ns_ == 0) {
        return hal::Status::from_errno(EINVAL);
    }
    if (enabled != enabled_) {
        log_verbose("sim: servo output %s", enabled ? "enabled" : "disabled");
    }
    enabled_ = enabled;
    return hal::Status::success();
}

} // namespace drive::app
