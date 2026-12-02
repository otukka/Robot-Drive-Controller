#pragma once

// Ackermann control: a vehicle command (speed in mm/s, bicycle-model steering
// angle in mrad) to the steering angle for the servo and the two rear wheel
// speeds in the motor driver's unit (encoder pulses per 10 ms). See
// docs/control.md.
//
// The rear wheels run at different speeds in a turn (electronic
// differential), from the rear-axle rotation about the turn centre:
//
//     v_left  = v * (1 - (T/2) * tan(delta) / L)
//     v_right = v * (1 + (T/2) * tan(delta) / L)
//
// with T the track width and L the wheelbase. A left turn (delta > 0) slows
// the left (inner) wheel.
//
// Floats are used here (the MT7688 has no FPU, but the control rate is low);
// the outputs are integers.

#include "control/ackermann_config.h"
#include "control/ackermann_output.h"
#include "control/rear_wheel_speeds.h"

#include <cstdint>

namespace drive::control {

// nullptr if config is usable, otherwise what is wrong with it.
const char *check_config(const AckermannConfig &config);

// Encoder pulses per mm of wheel travel. config must pass check_config().
float pulses_per_mm(const AckermannConfig &config);

// Wheel speed in mm/s to the motor driver's unit, pulses per 10 ms. Not
// rounded or clamped.
float mm_s_to_pulses_10ms(const AckermannConfig &config, float speed_mm_s);

// A measured wheel speed in mm/s from an encoder total delta over dt_ms,
// rounded to the nearest and saturated to int16. 0 if dt_ms is 0.
std::int16_t pulses_to_mm_s(const AckermannConfig &config, std::int32_t delta_pulses,
                            std::uint32_t dt_ms);

RearWheelSpeeds rear_wheel_speeds(const AckermannConfig &config, float speed_mm_s,
                                  float steering_rad);

// Turns commands into wheel speeds and a steering angle, one control tick at
// a time. It keeps the vehicle speed for the acceleration limit.
class Ackermann {
  public:
    // Longest time step the acceleration limit uses. A late tick doesn't let
    // the speed jump further than this allows.
    static constexpr std::uint32_t kMaxStepMs = 100;

    // The config is copied and must pass check_config(). Starts at speed 0.
    explicit Ackermann(const AckermannConfig &config);

    // Applies a command for one tick. dt_ms is the time since the previous
    // step() (capped at kMaxStepMs). Clamps the speed and the steering angle,
    // moves the vehicle speed toward the command within the acceleration
    // limit, then computes the wheel speeds.
    AckermannOutput step(int speed_mm_s, int steering_mrad, std::uint32_t dt_ms);

    // Sets the vehicle speed to 0, as the safe state leaves the motors. The
    // next step() accelerates from standstill.
    void reset() {
        speed_mm_s_ = 0.0f;
    }

    // The vehicle speed the acceleration limit starts from, mm/s.
    float speed_mm_s() const {
        return speed_mm_s_;
    }
    const AckermannConfig &config() const {
        return config_;
    }

  private:
    AckermannConfig config_;
    float speed_mm_s_ = 0.0f;
};

} // namespace drive::control
