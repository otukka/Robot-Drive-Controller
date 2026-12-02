#pragma once

// The drive controller's logic: receive rules, sessions, the lockout, the
// command watchdog, and each control tick's outputs and feedback. See
// docs/controller.md; the rules it implements are docs/protocol.md.
//
// It reaches the hardware only through the HAL interfaces and sends packets
// through a PacketSink, so unit tests drive it with fakes and injected
// packets. The event loop (event_loop.h) calls it; it never blocks except in
// HAL calls.

#include "app/drop_counts.h"
#include "app/packet_sink.h"
#include "config/drive_config.h"
#include "control/ackermann.h"
#include "drivers/motor_driver.h"
#include "drivers/steering_driver.h"
#include "hal/clock.h"
#include "hal/i2c_bus.h"
#include "hal/pwm_channel.h"
#include "protocol/codec.h"
#include "protocol/session.h"
#include "safety/command_watchdog.h"
#include "safety/lockout.h"

#include <cstddef>
#include <cstdint>

namespace drive::app {

class Controller {
  public:
    // How often drop counts are logged in verbose mode, when they changed.
    static constexpr std::uint32_t kStatsIntervalMs = 10000;

    // Doesn't touch the hardware. config must have passed the checks in
    // config::apply_config(); it is copied. `sleep` is for the motor
    // driver's init pauses (unit tests pass one that doesn't sleep).
    Controller(const config::DriveConfig &config, hal::I2cBus &bus, hal::PwmChannel &pwm,
               const hal::Clock &clock, PacketSink &sink,
               drivers::SleepUsFn sleep = drivers::sleep_us);

    // Startup: locks out with STARTUP, puts the outputs in the safe state (motors
    // stopped, steering centred, which initialises the servo output), then
    // initialises the motor driver and reads the inputs once. Faults lockout.
    void start();

    // One datagram from `from`. Applies the receive rules, then acts on it.
    void on_datagram(const protocol::Endpoint &from, const std::uint8_t *data, std::size_t size);

    // One control tick: the watchdog check, the outputs (the command or the
    // safe state), the inputs (encoders, supply), and FEEDBACK on schedule.
    void on_tick();

    // Safe state before exit: motors stopped, steering centred. Logs the
    // outcome. The controller can't be used after this.
    void shutdown();

    // Logs the drop counts (verbose mode only).
    void log_drop_counts() const;

    // The status flags as FEEDBACK and PONG report them.
    protocol::StatusFlags status() const;
    std::uint16_t lockout_id() const {
        return lockout_.lockout_id();
    }
    bool locked_out() const {
        return lockout_.locked_out();
    }
    // Not locked out and the last accepted session command was a DRIVE: the
    // command is applied each tick and the watchdog is active.
    bool driving() const {
        return driving_;
    }
    const DropCounts &drops() const {
        return drops_;
    }
    const protocol::Session &session() const {
        return session_;
    }
    const drivers::MotorDriver &motor() const {
        return motor_;
    }
    const drivers::SteeringDriver &steering() const {
        return steering_;
    }
    // Number of packets sent (FEEDBACK and PONG): the next outgoing seq.
    std::uint16_t tx_seq() const {
        return tx_seq_;
    }

  private:
    bool allowed(std::uint32_t address) const;
    void on_session_command(const protocol::Endpoint &from, const protocol::Message &msg,
                            std::uint32_t now);
    void on_reset(std::uint16_t lockout_id);

    // Sets a lockout reason and leaves driving. Logs a lockout event. Doesn't
    // touch the hardware; the caller applies the safe outputs.
    void raise(protocol::StatusFlag reason, const char *detail);
    // Leaves driving: deactivates the watchdog and resets the speed ramp.
    void leave_driving();
    // Motors stopped, steering centred. A failure locks out with its fault.
    void apply_safe_outputs();
    // The command for one tick. A failure locks out with its fault.
    void apply_drive_outputs(std::uint32_t dt_ms);
    // Encoder totals, measured speeds and the supply reading. A failure
    // locks out with MOTOR_DRIVER_ERROR. Skipped while that reason is set.
    void read_inputs(std::uint32_t now);

    protocol::Feedback make_feedback(std::uint32_t now) const;
    void send_feedback(const protocol::Endpoint &to, std::uint32_t now);
    void send(const protocol::Message &msg, const protocol::Endpoint &to);

    config::NetworkConfig network_;
    std::uint32_t control_hz_;
    std::uint32_t centre_ns_;
    const hal::Clock &clock_;
    PacketSink &sink_;

    drivers::MotorDriver motor_;
    drivers::SteeringDriver steering_;
    control::Ackermann ackermann_;
    protocol::Session session_;
    safety::Lockout lockout_;
    safety::CommandWatchdog watchdog_;

    bool driving_ = false;
    protocol::Drive command_;
    bool limited_ = false;
    std::uint32_t last_tick_ms_ = 0;

    // Inputs. inputs_valid_ is false while the reads are skipped or failing.
    bool inputs_valid_ = false;
    bool have_totals_ = false;
    drivers::EncoderTotals totals_;
    std::uint32_t totals_ms_ = 0;
    std::int16_t speed_left_mm_s_ = 0;
    std::int16_t speed_right_mm_s_ = 0;

    // FEEDBACK schedule: adds feedback_hz per tick, sends at control_hz.
    std::uint32_t feedback_phase_ = 0;
    std::uint16_t tx_seq_ = 0;

    DropCounts drops_;
    std::uint32_t stats_ms_ = 0;
    std::uint32_t logged_drops_ = 0;
};

} // namespace drive::app
