#include "drivers/motor_driver.h"

#include "drivers/hiwonder_registers.h"

#include <cerrno>
#include <ctime>

namespace drive::drivers {

namespace {

constexpr std::uint8_t kMaxRetries = 10;

// Errors a retry can't fix. ETIMEDOUT is a stuck bus: each attempt blocks for
// about 1 s in i2c-mt7621, so retrying would stall the control loop for
// seconds. The others are argument or setup errors, the same on every try.
bool is_retryable(hal::Status status) {
    switch (status.error()) {
    case ETIMEDOUT:
    case EINVAL:
    case EMSGSIZE:
    case EBADF:
        return false;
    default:
        return true;
    }
}

std::int16_t clamp_speed(int value, int limit, bool &clamped) {
    if (value > limit) {
        clamped = true;
        return static_cast<std::int16_t>(limit);
    }
    if (value < -limit) {
        clamped = true;
        return static_cast<std::int16_t>(-limit);
    }
    return static_cast<std::int16_t>(value);
}

// Two's complement negation that wraps INT32_MIN to itself instead of
// overflowing.
std::int32_t negate_wrapping(std::int32_t value) {
    return static_cast<std::int32_t>(0u - static_cast<std::uint32_t>(value));
}

} // namespace

void sleep_us(std::uint32_t us) {
    timespec ts{};
    ts.tv_sec = static_cast<time_t>(us / 1000000u);
    ts.tv_nsec = static_cast<long>(us % 1000000u) * 1000L;
    while (::nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

const char *check_config(const MotorDriverConfig &config) {
    if (config.address > hal::kMaxI2cAddress) {
        return "I2C address must be 0x00..0x7f";
    }
    if (config.encoder_polarity > 1) {
        return "encoder polarity must be 0 or 1";
    }
    if (config.left_channel >= hiwonder::kChannels || config.right_channel >= hiwonder::kChannels) {
        return "motor channels must be 0..3 (M1..M4)";
    }
    if (config.left_channel == config.right_channel) {
        return "left and right motor channels must differ";
    }
    if (config.max_speed < 1 || config.max_speed > 127) {
        return "max speed must be 1..127 pulses per 10 ms";
    }
    if (config.retries > kMaxRetries) {
        return "retries must be 0..10";
    }
    return nullptr;
}

MotorDriver::MotorDriver(hal::I2cBus &bus, const MotorDriverConfig &config, SleepUsFn sleep)
    : bus_(bus), config_(config), sleep_(sleep) {
}

hal::Status MotorDriver::init() {
    initialised_ = false;
    if (check_config(config_) != nullptr) {
        return hal::Status::from_errno(EINVAL);
    }

    // Safe state first: whatever the board was doing, stop it.
    hal::Status status = stop();
    if (!status.is_ok()) {
        return status;
    }
    pause();

    status = write_with_retries(hiwonder::kRegMotorType, &config_.motor_type, 1);
    if (!status.is_ok()) {
        return status;
    }
    pause();

    status = write_with_retries(hiwonder::kRegEncoderPolarity, &config_.encoder_polarity, 1);
    if (!status.is_ok()) {
        return status;
    }
    pause();

    initialised_ = true;
    return status;
}

hal::Status MotorDriver::set_wheel_speeds(int left, int right) {
    if (!initialised_) {
        return hal::Status::from_errno(ENODEV);
    }
    bool clamped = false;
    const std::int16_t l = clamp_speed(left, config_.max_speed, clamped);
    const std::int16_t r = clamp_speed(right, config_.max_speed, clamped);
    const hal::Status status = write_speeds(l, r);
    if (status.is_ok()) {
        clamped_ = clamped;
    }
    return status;
}

hal::Status MotorDriver::stop() {
    const hal::Status status = write_speeds(0, 0);
    if (status.is_ok()) {
        clamped_ = false;
    }
    return status;
}

hal::Status MotorDriver::write_speeds(std::int16_t left, std::int16_t right) {
    std::uint8_t bytes[hiwonder::kSpeedSize] = {};
    // |left|, |right| <= 127 here, so the negation and the int8 fit.
    const int l = config_.left_reversed ? -left : left;
    const int r = config_.right_reversed ? -right : right;
    bytes[config_.left_channel] = static_cast<std::uint8_t>(static_cast<std::int8_t>(l));
    bytes[config_.right_channel] = static_cast<std::uint8_t>(static_cast<std::int8_t>(r));

    const hal::Status status = write_with_retries(hiwonder::kRegFixedSpeed, bytes, sizeof bytes);
    if (status.is_ok()) {
        commanded_.left = left;
        commanded_.right = right;
    }
    return status;
}

hal::Status MotorDriver::read_encoder_totals(EncoderTotals &out) {
    std::uint8_t bytes[hiwonder::kEncoderTotalSize];
    const hal::Status status =
        read_with_retries(hiwonder::kRegEncoderTotal, bytes, sizeof bytes, false);
    if (!status.is_ok()) {
        return status;
    }
    const std::int32_t left = hiwonder::decode_i32_le(bytes + 4 * config_.left_channel);
    const std::int32_t right = hiwonder::decode_i32_le(bytes + 4 * config_.right_channel);
    out.left = config_.left_reversed ? negate_wrapping(left) : left;
    out.right = config_.right_reversed ? negate_wrapping(right) : right;
    return status;
}

hal::Status MotorDriver::read_supply_mv(std::uint16_t &out) {
    std::uint8_t bytes[hiwonder::kSupplySize];
    const hal::Status status = read_with_retries(hiwonder::kRegSupply, bytes, sizeof bytes, true);
    if (!status.is_ok()) {
        supply_mv_ = 0;
        return status;
    }
    supply_mv_ = hiwonder::decode_u16_le(bytes);
    supply_low_ = config_.min_supply_mv > 0 && supply_mv_ < config_.min_supply_mv;
    out = supply_mv_;
    return status;
}

hal::Status MotorDriver::write_with_retries(std::uint8_t reg, const std::uint8_t *data,
                                            std::size_t size) {
    hal::Status status;
    for (unsigned attempt = 0; attempt <= config_.retries; ++attempt) {
        status = bus_.write_register(config_.address, reg, data, size);
        if (!record_attempt(status)) {
            break;
        }
    }
    if (!status.is_ok()) {
        ++errors_.failed_operations;
    }
    return status;
}

hal::Status MotorDriver::read_with_retries(std::uint8_t reg, std::uint8_t *out, std::size_t size,
                                           bool zero_is_error) {
    hal::Status status;
    for (unsigned attempt = 0; attempt <= config_.retries; ++attempt) {
        status = bus_.read_register(config_.address, reg, out, size);
        if (status.is_ok() && zero_is_error) {
            bool all_zero = true;
            for (std::size_t i = 0; i < size; ++i) {
                all_zero = all_zero && out[i] == 0;
            }
            if (all_zero) {
                status = hal::Status::from_errno(EBADMSG);
            }
        }
        if (!record_attempt(status)) {
            break;
        }
    }
    if (!status.is_ok()) {
        ++errors_.failed_operations;
    }
    return status;
}

// Counts a failed attempt. Returns true if the caller should try again.
bool MotorDriver::record_attempt(hal::Status status) {
    if (status.is_ok()) {
        return false;
    }
    ++errors_.failed_attempts;
    errors_.last_error = status;
    return is_retryable(status);
}

void MotorDriver::pause() {
    if (sleep_ != nullptr && config_.init_gap_us > 0) {
        sleep_(config_.init_gap_us);
    }
}

bool MotorDriver::initialised() const {
    return initialised_;
}

WheelSpeeds MotorDriver::commanded() const {
    return commanded_;
}

bool MotorDriver::last_command_clamped() const {
    return clamped_;
}

std::uint16_t MotorDriver::supply_mv() const {
    return supply_mv_;
}

bool MotorDriver::supply_low() const {
    return supply_low_;
}

const I2cErrorCounts &MotorDriver::errors() const {
    return errors_;
}

const MotorDriverConfig &MotorDriver::config() const {
    return config_;
}

} // namespace drive::drivers
