#include "drivers/steering_driver.h"

#include <cerrno>

namespace drive::drivers {

namespace {

constexpr std::uint32_t kNsPerUs = 1000;
// Longest period accepted: 100 ms (10 Hz). Servos expect about 20 ms.
constexpr std::uint32_t kMaxPeriodUs = 100000;

// n / d rounded to the nearest integer, halves away from zero. d > 0.
std::int64_t div_round(std::int64_t n, std::int64_t d) {
    return n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d);
}

bool in_range(std::uint32_t value, std::uint32_t lo, std::uint32_t hi) {
    return value >= lo && value <= hi;
}

} // namespace

const char *check_config(const SteeringDriverConfig &config) {
    if (config.period_us == 0 || config.period_us > kMaxPeriodUs) {
        return "servo period must be 1..100000 us";
    }
    if (config.min_pulse_us >= config.max_pulse_us || config.max_pulse_us >= config.period_us) {
        return "servo pulse range must satisfy min < max < period";
    }
    if (!in_range(config.centre_us, config.min_pulse_us, config.max_pulse_us) ||
        !in_range(config.left_us, config.min_pulse_us, config.max_pulse_us) ||
        !in_range(config.right_us, config.min_pulse_us, config.max_pulse_us)) {
        return "servo centre and lock pulses must be within the pulse range";
    }
    if (config.left_limit_mrad == 0 || config.right_limit_mrad == 0) {
        return "servo lock angles must be above 0 mrad";
    }
    // The two locks must be on opposite sides of the centre, or a left command
    // and a right command would steer the same way.
    const bool left_above = config.left_us > config.centre_us;
    const bool right_above = config.right_us > config.centre_us;
    if (config.left_us == config.centre_us || config.right_us == config.centre_us ||
        left_above == right_above) {
        return "servo lock pulses must be on opposite sides of the centre";
    }
    return nullptr;
}

std::uint32_t steering_pulse_ns(const SteeringDriverConfig &config, int angle_mrad, bool &clamped) {
    const std::int64_t left_limit = config.left_limit_mrad;
    const std::int64_t right_limit = config.right_limit_mrad;
    std::int64_t angle = angle_mrad;
    clamped = false;
    if (angle > left_limit) {
        angle = left_limit;
        clamped = true;
    } else if (angle < -right_limit) {
        angle = -right_limit;
        clamped = true;
    }

    const std::int64_t centre_ns = std::int64_t{config.centre_us} * kNsPerUs;
    std::int64_t offset_ns = 0;
    if (angle > 0) {
        const std::int64_t span_ns = std::int64_t{config.left_us} * kNsPerUs - centre_ns;
        offset_ns = div_round(angle * span_ns, left_limit);
    } else if (angle < 0) {
        const std::int64_t span_ns = std::int64_t{config.right_us} * kNsPerUs - centre_ns;
        offset_ns = div_round(-angle * span_ns, right_limit);
    }
    // Between the centre and a lock pulse, so within the pulse range.
    return static_cast<std::uint32_t>(centre_ns + offset_ns);
}

SteeringDriver::SteeringDriver(hal::PwmChannel &pwm, const SteeringDriverConfig &config)
    : pwm_(pwm), config_(config) {
}

hal::Status SteeringDriver::init() {
    ready_ = false;
    if (check_config(config_) != nullptr) {
        return hal::Status::from_errno(EINVAL);
    }
    const std::uint32_t period_ns = config_.period_us * kNsPerUs;
    const std::uint32_t centre_ns = config_.centre_us * kNsPerUs;

    // The PWM core rejects a period below the current duty cycle. That only
    // happens if something left a longer pulse on the channel than our period;
    // then lower the duty cycle first. The centre is below the old period.
    hal::Status status = pwm_.set_period_ns(period_ns);
    bool duty_set = false;
    if (status.error() == EINVAL) {
        status = pwm_.set_duty_ns(centre_ns);
        duty_set = status.is_ok();
        if (status.is_ok()) {
            status = pwm_.set_period_ns(period_ns);
        }
    }
    if (status.is_ok() && !duty_set) {
        status = pwm_.set_duty_ns(centre_ns);
    }
    if (status.is_ok()) {
        duty_ns_ = centre_ns;
        status = pwm_.set_enabled(true);
    }
    if (!status.is_ok()) {
        return fail(status);
    }
    clamped_ = false;
    ready_ = true;
    return status;
}

hal::Status SteeringDriver::set_angle_mrad(int angle_mrad) {
    if (!ready_) {
        return hal::Status::from_errno(ENODEV);
    }
    bool clamped = false;
    const std::uint32_t duty_ns = steering_pulse_ns(config_, angle_mrad, clamped);
    const hal::Status status = write_duty(duty_ns);
    if (status.is_ok()) {
        clamped_ = clamped;
    }
    return status;
}

hal::Status SteeringDriver::centre() {
    if (!ready_) {
        return init();
    }
    const hal::Status status = write_duty(config_.centre_us * kNsPerUs);
    if (status.is_ok()) {
        clamped_ = false;
    }
    return status;
}

hal::Status SteeringDriver::write_duty(std::uint32_t duty_ns) {
    const hal::Status status = pwm_.set_duty_ns(duty_ns);
    if (!status.is_ok()) {
        return fail(status);
    }
    duty_ns_ = duty_ns;
    return status;
}

hal::Status SteeringDriver::fail(hal::Status status) {
    ready_ = false;
    ++failures_;
    last_error_ = status;
    return status;
}

bool SteeringDriver::ready() const {
    return ready_;
}

std::uint32_t SteeringDriver::duty_ns() const {
    return duty_ns_;
}

bool SteeringDriver::last_command_clamped() const {
    return clamped_;
}

std::uint32_t SteeringDriver::failures() const {
    return failures_;
}

hal::Status SteeringDriver::last_error() const {
    return last_error_;
}

const SteeringDriverConfig &SteeringDriver::config() const {
    return config_;
}

} // namespace drive::drivers
