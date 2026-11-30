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

#include <cstdint>

namespace drive::control {

struct AckermannConfig {
    // Geometry, in mm. Wheelbase: front axle to rear axle. Track: rear wheel
    // centre to rear wheel centre.
    float wheelbase_mm = 170.0f;
    float track_mm = 170.0f;
    float wheel_diameter_mm = 65.0f;
    // Encoder pulses per motor-shaft revolution, as the motor driver counts
    // them, and the gearbox reduction (motor turns per wheel turn).
    float encoder_ppr = 44.0f;
    float gear_ratio = 30.0f;
    // Vehicle speed limit, mm/s (1..32767). Commands are clamped to it.
    std::int32_t max_speed_mm_s = 500;
    // How fast the vehicle speed may grow in magnitude, mm/s per second.
    // Slowing down isn't limited. 0 turns the limit off.
    std::int32_t max_accel_mm_s2 = 1000;
    // Steering limits, mrad, both positive (1..1500). Set from the servo's
    // lock angles, so the kinematics use the angle the servo really steers.
    std::int32_t max_steer_left_mrad = 628;
    std::int32_t max_steer_right_mrad = 628;
    // Largest wheel speed, pulses per 10 ms (1..127). Set from the motor
    // driver's limit. If a wheel would go faster, both wheels are scaled down
    // together, which keeps the turn radius.
    std::int32_t max_wheel_pulses = 50;
};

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

// Rear wheel speeds (mm/s) for a vehicle speed and steering angle, from the
// formula above. No clamping.
struct RearWheelSpeeds {
    float left = 0.0f;
    float right = 0.0f;
};
RearWheelSpeeds rear_wheel_speeds(const AckermannConfig &config, float speed_mm_s,
                                  float steering_rad);

// One control tick's result.
struct AckermannOutput {
    // Steering angle for SteeringDriver::set_angle_mrad(), clamped to the
    // steering limits. + left.
    std::int16_t steering_mrad = 0;
    // Vehicle speed after the speed limit and the acceleration limit, mm/s,
    // rounded. Before any wheel scaling.
    std::int16_t speed_mm_s = 0;
    // Wheel speeds for MotorDriver::set_wheel_speeds(), pulses per 10 ms,
    // positive forward, within ±max_wheel_pulses.
    std::int16_t left_pulses = 0;
    std::int16_t right_pulses = 0;
    // What was limited. The acceleration limit isn't counted.
    bool speed_clamped = false;    // command beyond max_speed_mm_s
    bool steering_clamped = false; // command beyond a steering limit
    bool wheels_scaled = false;    // a wheel would have exceeded max_wheel_pulses
    // The protocol's LIMITED flag: the command was clamped to a limit.
    bool limited() const {
        return speed_clamped || steering_clamped || wheels_scaled;
    }
};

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
