// The board's hardware: /dev/i2c-N for the motor driver and a sysfs PWM
// channel for the servo. Linked into drive-controller only.

#include "app/hardware.h"
#include "hal/linux_i2c_bus.h"
#include "hal/sysfs_pwm.h"

#include <spdlog/spdlog.h>

namespace drive::app {

Hardware open_hardware(const config::DriveConfig &config) {
    static hal::LinuxI2cBus bus;
    static hal::SysfsPwm pwm;

    const hal::Status bus_status = bus.open(config.i2c_device);
    if (!bus_status.is_ok()) {
        spdlog::error("can't open {}: {}", config.i2c_device, hal::to_string(bus_status));
    }
    const hal::Status pwm_status = pwm.open(config.pwm_chip, config.pwm_channel);
    if (!pwm_status.is_ok()) {
        spdlog::error("can't open {}/pwmchip{}/pwm{}: {}", hal::kSysfsPwmRoot,
                      static_cast<unsigned>(config.pwm_chip),
                      static_cast<unsigned>(config.pwm_channel), hal::to_string(pwm_status));
    }
    Hardware hw;
    hw.bus = &bus;
    hw.pwm = &pwm;
    return hw;
}

const char *hardware_name() {
    return "Linux";
}

} // namespace drive::app
