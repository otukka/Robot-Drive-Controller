// Simulated hardware for drive-controller-fake: a motor board whose encoder
// totals follow the commanded speeds (sim_motor_board.h), and a PWM channel
// that keeps its state (sim_pwm.h). Lets the whole controller run on a PC and
// be driven over real UDP, with no board.

#include "app/hardware.h"
#include "app/sim_motor_board.h"
#include "app/sim_pwm.h"

namespace drive::app {

Hardware open_hardware(const config::DriveConfig &config) {
    static SimMotorBoard bus(config.motor.address);
    static SimPwm pwm;
    Hardware hw;
    hw.bus = &bus;
    hw.pwm = &pwm;
    return hw;
}

const char *hardware_name() {
    return "fake (simulated motor board and servo)";
}

} // namespace drive::app
