#include "config/drive_config.h"

#include <cerrno>

namespace drive::config {

namespace {

// Getters for fields narrower than 32 bits.
void get_u8(ConfigFile &file, const char *key, std::uint32_t min, std::uint32_t max,
            std::uint8_t &value) {
    std::uint32_t v = value;
    if (file.get_u32(key, min, max, v)) {
        value = static_cast<std::uint8_t>(v);
    }
}

void get_u16(ConfigFile &file, const char *key, std::uint32_t min, std::uint32_t max,
             std::uint16_t &value) {
    std::uint32_t v = value;
    if (file.get_u32(key, min, max, v)) {
        value = static_cast<std::uint16_t>(v);
    }
}

void read_network(ConfigFile &file, DriveConfig &c) {
    get_u16(file, "network.port", 1, 65535, c.network.port);
    file.get_ipv4_list("network.allowlist", c.network.allowlist, NetworkConfig::kMaxAllowlist,
                       c.network.allowlist_size);
    file.get_u32("network.command_timeout_ms", 50, 5000, c.network.command_timeout_ms);
    file.get_u32("network.feedback_hz", 1, 100, c.network.feedback_hz);
    file.get_u32("control.rate_hz", 10, 200, c.control_hz);
}

void read_vehicle(ConfigFile &file, DriveConfig &c) {
    control::AckermannConfig &v = c.vehicle;
    file.get_decimal("vehicle.wheelbase_mm", 10.0f, 2000.0f, v.wheelbase_mm);
    file.get_decimal("vehicle.track_mm", 10.0f, 2000.0f, v.track_mm);
    file.get_decimal("vehicle.wheel_diameter_mm", 10.0f, 500.0f, v.wheel_diameter_mm);
    file.get_decimal("vehicle.encoder_ppr", 1.0f, 10000.0f, v.encoder_ppr);
    file.get_decimal("vehicle.gear_ratio", 0.1f, 1000.0f, v.gear_ratio);
    file.get_i32("vehicle.max_speed_mm_s", 1, 10000, v.max_speed_mm_s);
    file.get_i32("vehicle.max_accel_mm_s2", 0, 100000, v.max_accel_mm_s2);
}

void read_motor(ConfigFile &file, DriveConfig &c) {
    drivers::MotorDriverConfig &m = c.motor;
    file.get_string("i2c.device", c.i2c_device, sizeof c.i2c_device);
    get_u8(file, "motor.address", 0x03, 0x77, m.address);
    get_u8(file, "motor.type", 0, 3, m.motor_type);
    get_u8(file, "motor.encoder_polarity", 0, 1, m.encoder_polarity);
    get_u8(file, "motor.left_channel", 0, 3, m.left_channel);
    get_u8(file, "motor.right_channel", 0, 3, m.right_channel);
    file.get_bool("motor.left_reversed", m.left_reversed);
    file.get_bool("motor.right_reversed", m.right_reversed);
    get_u8(file, "motor.max_pulses", 1, 127, m.max_speed);
    get_u16(file, "motor.min_supply_mv", 0, 65535, m.min_supply_mv);
    get_u8(file, "motor.retries", 0, 10, m.retries);
}

void read_servo(ConfigFile &file, DriveConfig &c) {
    drivers::SteeringDriverConfig &s = c.servo;
    file.get_u32("servo.pwm_chip", 0, 15, c.pwm_chip);
    file.get_u32("servo.pwm_channel", 0, 15, c.pwm_channel);
    file.get_u32("servo.period_us", 1000, 100000, s.period_us);
    file.get_u32("servo.centre_us", 1, 100000, s.centre_us);
    get_u16(file, "servo.left_limit_mrad", 1, 1500, s.left_limit_mrad);
    file.get_u32("servo.left_us", 1, 100000, s.left_us);
    get_u16(file, "servo.right_limit_mrad", 1, 1500, s.right_limit_mrad);
    file.get_u32("servo.right_us", 1, 100000, s.right_us);
    file.get_u32("servo.min_pulse_us", 1, 100000, s.min_pulse_us);
    file.get_u32("servo.max_pulse_us", 1, 100000, s.max_pulse_us);
}

// Rules that involve more than one key.
void check_together(DriveConfig &c, ErrorList &errors) {
    // The kinematics steer within the servo's locks and keep the wheels
    // within the motor driver's limit.
    c.vehicle.max_steer_left_mrad = c.servo.left_limit_mrad;
    c.vehicle.max_steer_right_mrad = c.servo.right_limit_mrad;
    c.vehicle.max_wheel_pulses = c.motor.max_speed;

    if (const char *problem = drivers::check_config(c.motor)) {
        errors.add(0, "motor settings: %s", problem);
    }
    if (const char *problem = drivers::check_config(c.servo)) {
        errors.add(0, "servo settings: %s", problem);
    }
    if (const char *problem = control::check_config(c.vehicle)) {
        errors.add(0, "vehicle settings: %s", problem);
    }
    if (c.network.feedback_hz > c.control_hz) {
        errors.add(0, "network.feedback_hz (%u) must not exceed control.rate_hz (%u)",
                   static_cast<unsigned>(c.network.feedback_hz),
                   static_cast<unsigned>(c.control_hz));
    }
    // At least two control ticks, so one late tick doesn't trip the watchdog.
    const std::uint32_t min_timeout_ms = 2 * ((1000 + c.control_hz - 1) / c.control_hz);
    if (c.network.command_timeout_ms < min_timeout_ms) {
        errors.add(0, "network.command_timeout_ms (%u) must be at least two control ticks (%u ms)",
                   static_cast<unsigned>(c.network.command_timeout_ms),
                   static_cast<unsigned>(min_timeout_ms));
    }
}

} // namespace

hal::Status apply_config(ConfigFile &file, DriveConfig &config, ErrorList &errors) {
    const std::size_t errors_before = errors.count();
    DriveConfig c = config;
    read_network(file, c);
    read_vehicle(file, c);
    read_motor(file, c);
    read_servo(file, c);
    file.check_unused();
    check_together(c, errors);
    if (errors.count() != errors_before) {
        return hal::Status::from_errno(EINVAL);
    }
    config = c;
    return hal::Status::success();
}

namespace {

hal::Status finish(ConfigFile &file, hal::Status read_status, DriveConfig &config,
                   ErrorList &errors) {
    // A malformed line still lets the other keys be checked, so one run
    // reports every problem. Other read failures leave nothing to check.
    if (!read_status.is_ok() && read_status.error() != EINVAL) {
        return read_status;
    }
    if (!read_status.is_ok()) {
        DriveConfig scratch = config; // checked, but never handed back
        (void)apply_config(file, scratch, errors);
        return read_status;
    }
    return apply_config(file, config, errors);
}

} // namespace

hal::Status load_config(const char *path, DriveConfig &config, ErrorList &errors) {
    ConfigFile file(errors);
    const hal::Status read_status = file.load_file(path);
    return finish(file, read_status, config, errors);
}

hal::Status parse_config(const char *text, std::size_t size, DriveConfig &config,
                         ErrorList &errors) {
    errors.set_source("config");
    ConfigFile file(errors);
    const hal::Status read_status = file.parse(text, size);
    return finish(file, read_status, config, errors);
}

} // namespace drive::config
