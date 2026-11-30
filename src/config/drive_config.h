#pragma once

// The drive controller's settings, and loading them from its YAML config file
// (default /etc/drive-controller.yaml). Every setting is optional; one that
// is absent keeps the default below. The settings, units and ranges are
// listed in docs/configuration.md, and packaging/drive-controller.yaml sets
// each one to its default.

#include "config/config_file.h"
#include "control/ackermann.h"
#include "drivers/motor_driver.h"
#include "drivers/steering_driver.h"
#include "hal/status.h"

#include <cstddef>
#include <cstdint>

namespace drive::config {

constexpr const char *kDefaultConfigPath = "/etc/drive-controller.yaml";

struct NetworkConfig {
    static constexpr std::size_t kMaxAllowlist = 8;

    std::uint16_t port = 5005;
    // Allowed sender addresses (IPv4, host byte order). Empty: any sender.
    std::uint32_t allowlist[kMaxAllowlist] = {};
    std::size_t allowlist_size = 0;
    // Command watchdog and session timeout.
    std::uint32_t command_timeout_ms = 300;
    // FEEDBACK packets per second to the peer.
    std::uint32_t feedback_hz = 20;
};

struct DriveConfig {
    NetworkConfig network;
    // Control ticks per second.
    std::uint32_t control_hz = 50;
    // Vehicle geometry and limits. The steering limits and max_wheel_pulses
    // aren't settings of their own: they are copied from the servo lock angles
    // and the motor driver's limit.
    control::AckermannConfig vehicle;
    drivers::MotorDriverConfig motor;
    drivers::SteeringDriverConfig servo;
    // Servo output: /sys/class/pwm/pwmchip<pwm_chip>/pwm<pwm_channel>.
    std::uint32_t pwm_chip = 0;
    std::uint32_t pwm_channel = 0;
    // Motor driver bus.
    char i2c_device[64] = "/dev/i2c-0";
};

// Reads the settings from file into config, then checks them together. Adds
// an error for each bad value, unknown section or setting and failed check.
// Returns ok, or EINVAL if errors gained any entry; then config is left
// unchanged.
hal::Status apply_config(ConfigFile &file, DriveConfig &config, ErrorList &errors);

// Loads the file at path into config. Returns ok; the errno of a failed open
// or read (ENOENT for a missing file); EFBIG for an oversized file; or
// EINVAL for bad content (YAML syntax, layout or values). On any failure,
// config is unchanged and errors says why.
hal::Status load_config(const char *path, DriveConfig &config, ErrorList &errors);

// The same for text in memory. errors names the source "config".
hal::Status parse_config(const char *text, std::size_t size, DriveConfig &config,
                         ErrorList &errors);

} // namespace drive::config
