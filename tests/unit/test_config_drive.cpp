// The drive controller's settings: defaults, the shipped default config,
// every key reaching its field, and bad files.

#include "config/drive_config.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>

using drive::config::DriveConfig;
using drive::config::ErrorList;
using drive::config::load_config;
using drive::config::parse_config;

namespace {

drive::hal::Status parse(const std::string &text, DriveConfig &config, ErrorList &errors) {
    return parse_config(text.data(), text.size(), config, errors);
}

std::string all_errors(const ErrorList &errors) {
    std::string out;
    for (std::size_t i = 0; i < errors.kept(); ++i) {
        out += errors.message(i);
        out += '\n';
    }
    return out;
}

bool contains(const ErrorList &errors, const std::string &text) {
    return all_errors(errors).find(text) != std::string::npos;
}

// Field-by-field equality, so a failure names the field.
void check_same(const DriveConfig &a, const DriveConfig &b) {
    CHECK(a.network.port == b.network.port);
    CHECK(a.network.allowlist_size == b.network.allowlist_size);
    for (std::size_t i = 0; i < a.network.allowlist_size; ++i) {
        CHECK(a.network.allowlist[i] == b.network.allowlist[i]);
    }
    CHECK(a.network.command_timeout_ms == b.network.command_timeout_ms);
    CHECK(a.network.feedback_hz == b.network.feedback_hz);
    CHECK(a.control_hz == b.control_hz);

    CHECK(a.vehicle.wheelbase_mm == b.vehicle.wheelbase_mm);
    CHECK(a.vehicle.track_mm == b.vehicle.track_mm);
    CHECK(a.vehicle.wheel_diameter_mm == b.vehicle.wheel_diameter_mm);
    CHECK(a.vehicle.encoder_ppr == b.vehicle.encoder_ppr);
    CHECK(a.vehicle.gear_ratio == b.vehicle.gear_ratio);
    CHECK(a.vehicle.max_speed_mm_s == b.vehicle.max_speed_mm_s);
    CHECK(a.vehicle.max_accel_mm_s2 == b.vehicle.max_accel_mm_s2);
    CHECK(a.vehicle.max_steer_left_mrad == b.vehicle.max_steer_left_mrad);
    CHECK(a.vehicle.max_steer_right_mrad == b.vehicle.max_steer_right_mrad);
    CHECK(a.vehicle.max_wheel_pulses == b.vehicle.max_wheel_pulses);

    CHECK(a.motor.address == b.motor.address);
    CHECK(a.motor.motor_type == b.motor.motor_type);
    CHECK(a.motor.encoder_polarity == b.motor.encoder_polarity);
    CHECK(a.motor.left_channel == b.motor.left_channel);
    CHECK(a.motor.right_channel == b.motor.right_channel);
    CHECK(a.motor.left_reversed == b.motor.left_reversed);
    CHECK(a.motor.right_reversed == b.motor.right_reversed);
    CHECK(a.motor.max_speed == b.motor.max_speed);
    CHECK(a.motor.min_supply_mv == b.motor.min_supply_mv);
    CHECK(a.motor.retries == b.motor.retries);
    CHECK(a.motor.init_gap_us == b.motor.init_gap_us);

    CHECK(a.servo.period_us == b.servo.period_us);
    CHECK(a.servo.centre_us == b.servo.centre_us);
    CHECK(a.servo.left_limit_mrad == b.servo.left_limit_mrad);
    CHECK(a.servo.left_us == b.servo.left_us);
    CHECK(a.servo.right_limit_mrad == b.servo.right_limit_mrad);
    CHECK(a.servo.right_us == b.servo.right_us);
    CHECK(a.servo.min_pulse_us == b.servo.min_pulse_us);
    CHECK(a.servo.max_pulse_us == b.servo.max_pulse_us);
    CHECK(a.pwm_chip == b.pwm_chip);
    CHECK(a.pwm_channel == b.pwm_channel);
    CHECK(std::string(a.i2c_device) == b.i2c_device);
}

} // namespace

TEST_CASE("An empty config gives the defaults", "[config]") {
    DriveConfig config;
    ErrorList errors;
    REQUIRE(parse("", config, errors).is_ok());
    CHECK(errors.empty());
    check_same(config, DriveConfig{});

    // The defaults are consistent: limits copied from servo and motor.
    CHECK(config.vehicle.max_steer_left_mrad == config.servo.left_limit_mrad);
    CHECK(config.vehicle.max_steer_right_mrad == config.servo.right_limit_mrad);
    CHECK(config.vehicle.max_wheel_pulses == config.motor.max_speed);
}

TEST_CASE("The shipped default config matches the built-in defaults", "[config]") {
    DriveConfig config;
    ErrorList errors;
    const auto status = load_config(DRIVE_DEFAULT_CONF, config, errors);
    INFO(all_errors(errors));
    REQUIRE(status.is_ok());
    check_same(config, DriveConfig{});
}

TEST_CASE("Every setting reaches its field", "[config]") {
    const std::string text = R"(
network:
  port: 6000
  allowlist: [192.168.4.2, 192.168.3.20]
  command_timeout_ms: 250
  feedback_hz: 25
control:
  rate_hz: 100
vehicle:
  wheelbase_mm: 172.5
  track_mm: 155
  wheel_diameter_mm: 64.5
  encoder_ppr: 11
  gear_ratio: 30.5
  max_speed_mm_s: 800
  max_accel_mm_s2: 0
i2c:
  device: /dev/i2c-1
motor:
  address: 0x35
  type: 2
  encoder_polarity: 1
  left_channel: 1
  right_channel: 3
  left_reversed: false
  right_reversed: true
  max_pulses: 80
  min_supply_mv: 9000
  retries: 0
servo:
  pwm_chip: 1
  pwm_channel: 2
  period_us: 10000
  centre_us: 1520
  left_limit_mrad: 600
  left_us: 1100
  right_limit_mrad: 550
  right_us: 1950
  min_pulse_us: 900
  max_pulse_us: 2100
)";
    DriveConfig config;
    ErrorList errors;
    const auto status = parse(text, config, errors);
    INFO(all_errors(errors));
    REQUIRE(status.is_ok());

    DriveConfig expected;
    expected.network.port = 6000;
    expected.network.allowlist[0] = 0xC0A80402u;
    expected.network.allowlist[1] = 0xC0A80314u;
    expected.network.allowlist_size = 2;
    expected.network.command_timeout_ms = 250;
    expected.network.feedback_hz = 25;
    expected.control_hz = 100;
    expected.vehicle.wheelbase_mm = 172.5f;
    expected.vehicle.track_mm = 155.0f;
    expected.vehicle.wheel_diameter_mm = 64.5f;
    expected.vehicle.encoder_ppr = 11.0f;
    expected.vehicle.gear_ratio = 30.5f;
    expected.vehicle.max_speed_mm_s = 800;
    expected.vehicle.max_accel_mm_s2 = 0;
    expected.vehicle.max_steer_left_mrad = 600; // from the servo locks
    expected.vehicle.max_steer_right_mrad = 550;
    expected.vehicle.max_wheel_pulses = 80; // from motor.max_pulses
    std::strcpy(expected.i2c_device, "/dev/i2c-1");
    expected.motor.address = 0x35;
    expected.motor.motor_type = 2;
    expected.motor.encoder_polarity = 1;
    expected.motor.left_channel = 1;
    expected.motor.right_channel = 3;
    expected.motor.left_reversed = false;
    expected.motor.right_reversed = true;
    expected.motor.max_speed = 80;
    expected.motor.min_supply_mv = 9000;
    expected.motor.retries = 0;
    expected.pwm_chip = 1;
    expected.pwm_channel = 2;
    expected.servo.period_us = 10000;
    expected.servo.centre_us = 1520;
    expected.servo.left_limit_mrad = 600;
    expected.servo.left_us = 1100;
    expected.servo.right_limit_mrad = 550;
    expected.servo.right_us = 1950;
    expected.servo.min_pulse_us = 900;
    expected.servo.max_pulse_us = 2100;
    check_same(config, expected);
}
TEST_CASE("A block-style allowlist works too", "[config]") {
    DriveConfig config;
    ErrorList errors;
    REQUIRE(
        parse("network:\n  allowlist:\n    - 10.0.0.1\n    - 10.0.0.2\n", config, errors).is_ok());
    CHECK(config.network.allowlist_size == 2);
    CHECK(config.network.allowlist[1] == 0x0A000002u);
}

TEST_CASE("A bad file reports every problem and leaves the config unchanged", "[config]") {
    const std::string text = "network:\n"                 // 1
                             "  port: 0\n"                // 2: range
                             "  allowlist: [192.168.4]\n" // 3: bad address
                             "vehicle:\n"                 // 4
                             "  track_mm: wide\n"         // 5: not a number
                             "  max_speed_mm_s: 600\n"    // 6: fine on its own
                             "servo:\n"                   // 7
                             "  centre: 1500\n"           // 8: unknown setting (typo)
                             "motor:\n"                   // 9
                             "  left_reversed: maybe\n"   // 10: not a bool
                             "netwrok:\n"                 // 11: unknown section
                             "  port: 1\n";
    DriveConfig config;
    config.vehicle.max_speed_mm_s = 123; // must survive
    ErrorList errors;
    CHECK(parse(text, config, errors).error() == EINVAL);
    INFO(all_errors(errors));
    CHECK(errors.count() == 6);
    CHECK(contains(errors, "config:2: network.port: 0 is out of range 1..65535"));
    CHECK(contains(errors, "config:3: network.allowlist: '192.168.4' is not an IPv4 address"));
    CHECK(contains(errors, "config:5: vehicle.track_mm: 'wide' is not a decimal number"));
    CHECK(contains(errors, "config:8: unknown setting 'servo.centre'"));
    CHECK(contains(errors, "config:10: motor.left_reversed: 'maybe' is not true or false"));
    CHECK(contains(errors, "config:11: unknown section 'netwrok'"));
    CHECK(config.vehicle.max_speed_mm_s == 123);
}

TEST_CASE("A layout error fails the load but the settings are still checked", "[config]") {
    DriveConfig config;
    ErrorList errors;
    // A setting given twice, and a bad value elsewhere: both reported.
    CHECK(parse("network:\n  port: 6000\n  port: 6001\nvehicle:\n  gear_ratio: 0\n", config, errors)
              .error() == EINVAL);
    INFO(all_errors(errors));
    CHECK(errors.count() == 2);
    CHECK(contains(errors, "config:3: network.port is set again (first on line 2)"));
    CHECK(contains(errors, "config:5: vehicle.gear_ratio: 0 is out of range"));
    CHECK(config.network.port == 5005); // nothing applied
}

TEST_CASE("A YAML syntax error is reported with its line", "[config]") {
    DriveConfig config;
    ErrorList errors;
    CHECK(parse("network:\n  port: 6000\n  allowlist: [1.2.3.4\n", config, errors).error() ==
          EINVAL);
    INFO(all_errors(errors));
    REQUIRE(errors.count() >= 1);
    CHECK(contains(errors, "config:"));
    CHECK(contains(errors, "YAML syntax error"));
    CHECK(config.network.port == 5005);
}

TEST_CASE("Settings that conflict are reported", "[config]") {
    DriveConfig config;
    ErrorList errors;

    CHECK(parse("motor: {left_channel: 2}\n", config, errors).error() == EINVAL);
    CHECK(contains(errors, "config: motor settings: left and right motor channels must differ"));

    errors.clear();
    CHECK(parse("servo: {left_us: 1400}\n", config, errors).error() == EINVAL);
    CHECK(contains(errors, "config: servo settings: servo lock pulses must be on opposite sides"));

    errors.clear();
    CHECK(parse("servo: {max_pulse_us: 25000}\n", config, errors).error() == EINVAL);
    CHECK(contains(errors, "servo settings: servo pulse range must satisfy min < max < period"));

    errors.clear();
    CHECK(parse("network: {feedback_hz: 60}\n", config, errors).error() == EINVAL);
    CHECK(contains(errors, "network.feedback_hz (60) must not exceed control.rate_hz (50)"));

    errors.clear();
    CHECK(parse("control: {rate_hz: 10}\nnetwork: {command_timeout_ms: 150, feedback_hz: 10}\n",
                config, errors)
              .error() == EINVAL);
    CHECK(contains(errors, "must be at least two control ticks (200 ms)"));
    CHECK(parse("control: {rate_hz: 10}\nnetwork: {command_timeout_ms: 200, feedback_hz: 10}\n",
                config, errors)
              .is_ok());

    CHECK(config.control_hz == 10);
}

TEST_CASE("Loading a missing config file", "[config]") {
    DriveConfig config;
    config.network.port = 7000;
    ErrorList errors;
    CHECK(load_config("/nonexistent/drive-controller.yaml", config, errors).error() == ENOENT);
    CHECK(errors.count() == 1);
    CHECK(config.network.port == 7000);
}
