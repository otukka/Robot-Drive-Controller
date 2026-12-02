#pragma once

// The hardware the controller drives. drive-controller links
// hardware_linux.cpp (the I²C bus and the sysfs PWM channel);
// drive-controller-fake links hardware_fake.cpp (a simulated motor board and
// servo output, for running on a PC without hardware).

#include "config/drive_config.h"
#include "hal/i2c_bus.h"
#include "hal/pwm_channel.h"

namespace drive::app {

struct Hardware {
    hal::I2cBus *bus = nullptr;
    hal::PwmChannel *pwm = nullptr;
};

// Opens the motor driver's bus and the servo's PWM channel from config.
// Changes no output. A failure is logged, and the failed device still gets
// an object whose calls fail (EBADF): the controller locks out with that
// fault and keeps the rest in the safe state. Call once.
Hardware open_hardware(const config::DriveConfig &config);

// "Linux" or "fake", for the start-up log line.
const char *hardware_name();

} // namespace drive::app
