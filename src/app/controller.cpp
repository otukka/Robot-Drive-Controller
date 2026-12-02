#include "app/controller.h"

#include <spdlog/spdlog.h>

#include <cstdio>

namespace drive::app {

using protocol::DecodeStatus;
using protocol::Endpoint;
using protocol::Message;
using protocol::MsgType;
using protocol::StatusFlag;
using WatchdogMode = safety::CommandWatchdog::Mode;

namespace {

constexpr std::uint32_t kNsPerUs = 1000;

// "a.b.c.d:port"
const char *format_endpoint(const Endpoint &e, char *out, std::size_t size) {
    std::snprintf(out, size, "%u.%u.%u.%u:%u", static_cast<unsigned>(e.address >> 24),
                  static_cast<unsigned>((e.address >> 16) & 0xFF),
                  static_cast<unsigned>((e.address >> 8) & 0xFF),
                  static_cast<unsigned>(e.address & 0xFF), static_cast<unsigned>(e.port));
    return out;
}

// a - b for encoder totals that wrap as int32.
std::int32_t wrapping_delta(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

} // namespace

Controller::Controller(const config::DriveConfig &config, hal::I2cBus &bus, hal::PwmChannel &pwm,
                       const hal::Clock &clock, PacketSink &sink, drivers::SleepUsFn sleep)
    : network_(config.network), control_hz_(config.control_hz),
      centre_ns_(config.servo.centre_us * kNsPerUs), clock_(clock), sink_(sink),
      motor_(bus, config.motor, sleep), steering_(pwm, config.servo), ackermann_(config.vehicle),
      session_(config.network.command_timeout_ms), watchdog_(config.network.command_timeout_ms) {
}

// --- Lifecycle ----------------------------------------------------------------

void Controller::start() {
    const std::uint32_t now = clock_.now_ms();
    last_tick_ms_ = now;
    stats_ms_ = now;
    raise(StatusFlag::Startup, nullptr);
    // Safe state first: the motor board may still run a speed from before (a
    // crash leaves it running), and the servo output may be off.
    apply_safe_outputs();
    const hal::Status status = motor_.init();
    if (!status.is_ok()) {
        raise(StatusFlag::MotorDriverError, hal::to_string(status));
    }
    read_inputs(now);
    char reasons[96];
    spdlog::info("started: locked out ({}), lockout_id {}",
                 safety::reason_names(lockout_.reasons(), reasons, sizeof reasons),
                 static_cast<unsigned>(lockout_.lockout_id()));
}

void Controller::shutdown() {
    leave_driving();
    const hal::Status motor = motor_.stop();
    const hal::Status servo = steering_.centre();
    if (motor.is_ok() && servo.is_ok()) {
        spdlog::info("safe state: motors stopped, steering centred");
    } else {
        spdlog::error("safe state on exit incomplete: motors {}, steering {}",
                      hal::to_string(motor), hal::to_string(servo));
    }
    log_drop_counts();
}

// --- Receive ------------------------------------------------------------------

bool Controller::allowed(std::uint32_t address) const {
    if (network_.allowlist_size == 0) {
        return true;
    }
    for (std::size_t i = 0; i < network_.allowlist_size; ++i) {
        if (network_.allowlist[i] == address) {
            return true;
        }
    }
    return false;
}

void Controller::on_datagram(const Endpoint &from, const std::uint8_t *data, std::size_t size) {
    // 1. Sender allowlist.
    if (!allowed(from.address)) {
        ++drops_.not_allowed;
        return;
    }
    // 2. Length, magic, version, type.
    Message msg;
    switch (protocol::decode(data, size, msg)) {
    case DecodeStatus::Ok:
        break;
    case DecodeStatus::TooShort:
        ++drops_.too_short;
        return;
    case DecodeStatus::BadMagic:
        ++drops_.bad_magic;
        return;
    case DecodeStatus::BadVersion:
        ++drops_.bad_version;
        return;
    case DecodeStatus::UnknownType:
        ++drops_.unknown_type;
        return;
    case DecodeStatus::BadLength:
        ++drops_.bad_length;
        return;
    }
    if (!protocol::is_pc_to_controller(msg.type)) {
        ++drops_.wrong_direction;
        return;
    }

    const std::uint32_t now = clock_.now_ms();
    switch (msg.type) {
    case MsgType::Drive:
    case MsgType::Stop:
        // 3. Session and sequence number.
        on_session_command(from, msg, now);
        return;
    case MsgType::Ping: {
        Message pong = protocol::make_pong(tx_seq_, {});
        pong.pong.ping_seq = msg.seq;
        pong.pong.timestamp_ms = now;
        pong.pong.status = status();
        pong.pong.lockout_id = lockout_.lockout_id();
        send(pong, from);
        return;
    }
    case MsgType::Estop: {
        char sender[24];
        raise(StatusFlag::Estop, format_endpoint(from, sender, sizeof sender));
        apply_safe_outputs();
        send_feedback(from, now);
        return;
    }
    case MsgType::Reset:
        on_reset(msg.reset.lockout_id);
        send_feedback(from, now);
        return;
    case MsgType::Feedback:
    case MsgType::Pong:
        return; // dropped above
    }
}

void Controller::on_session_command(const Endpoint &from, const Message &msg, std::uint32_t now) {
    const protocol::SessionVerdict verdict = session_.on_packet(from, msg.seq, now);
    if (verdict == protocol::SessionVerdict::OtherSender) {
        ++drops_.other_sender;
        return;
    }
    if (verdict == protocol::SessionVerdict::OutOfOrder) {
        ++drops_.out_of_order;
        return;
    }
    if (verdict == protocol::SessionVerdict::NewSession) {
        char peer[24];
        spdlog::info("session from {}", format_endpoint(from, peer, sizeof peer));
    }

    if (msg.type == MsgType::Stop) {
        const bool was_driving = driving_;
        leave_driving();
        watchdog_.feed(now, WatchdogMode::Stopped);
        if (was_driving) {
            apply_safe_outputs(); // at once, not at the next tick
        }
        return;
    }
    // DRIVE. While locked out it keeps the session alive and nothing else.
    if (lockout_.locked_out()) {
        watchdog_.feed(now, WatchdogMode::Stopped);
        return;
    }
    command_ = msg.drive;
    driving_ = true;
    watchdog_.feed(now, WatchdogMode::Driving);
}

void Controller::on_reset(std::uint16_t lockout_id) {
    if (!lockout_.reset_matches(lockout_id)) {
        spdlog::debug("RESET with lockout_id {} ignored (current {}, {})",
                      static_cast<unsigned>(lockout_id),
                      static_cast<unsigned>(lockout_.lockout_id()),
                      lockout_.locked_out() ? "locked out" : "not locked out");
        return;
    }
    const std::uint16_t before = lockout_.reasons();
    lockout_.clear(StatusFlag::Timeout);
    lockout_.clear(StatusFlag::Estop);
    lockout_.clear(StatusFlag::Startup);
    if (lockout_.has(StatusFlag::MotorDriverError)) {
        // init() writes zero speed first, then the setup registers.
        if (motor_.init().is_ok()) {
            lockout_.clear(StatusFlag::MotorDriverError);
            have_totals_ = false; // re-baseline the measured speeds
        }
    }
    if (lockout_.has(StatusFlag::ServoError)) {
        // Runs the whole init sequence, as the servo isn't ready.
        if (steering_.centre().is_ok()) {
            lockout_.clear(StatusFlag::ServoError);
        }
    }
    if (lockout_.has(StatusFlag::NoMotorPower)) {
        std::uint16_t mv = 0;
        const hal::Status status = motor_.read_supply_mv(mv);
        if (!status.is_ok()) {
            raise(StatusFlag::MotorDriverError, hal::to_string(status));
        } else if (!motor_.supply_low()) {
            lockout_.clear(StatusFlag::NoMotorPower);
        }
    }
    char cleared[96];
    char remaining[96];
    const auto cleared_bits = static_cast<std::uint16_t>(before & ~lockout_.reasons());
    spdlog::info("RESET of lockout_id {}: cleared {}, remaining {}",
                 static_cast<unsigned>(lockout_id),
                 safety::reason_names(cleared_bits, cleared, sizeof cleared),
                 safety::reason_names(lockout_.reasons(), remaining, sizeof remaining));
}

// --- Tick ---------------------------------------------------------------------

void Controller::on_tick() {
    const std::uint32_t now = clock_.now_ms();
    const std::uint32_t dt_ms = now - last_tick_ms_;
    last_tick_ms_ = now;

    if (driving_ && watchdog_.expired(now)) {
        char detail[48];
        std::snprintf(detail, sizeof detail, "no command for %u ms",
                      static_cast<unsigned>(now - watchdog_.last_feed_ms()));
        raise(StatusFlag::Timeout, detail);
    }

    if (driving_) {
        apply_drive_outputs(dt_ms);
    }
    if (!driving_) {
        apply_safe_outputs();
    }
    const bool was_driving = driving_;
    read_inputs(now);
    if (was_driving && !driving_) {
        apply_safe_outputs(); // a fault found in the reads: stop now
    }

    if (session_.has_peer()) {
        feedback_phase_ += network_.feedback_hz;
        if (feedback_phase_ >= control_hz_) {
            feedback_phase_ -= control_hz_;
            send_feedback(session_.peer(), now);
        }
    }

    if (static_cast<std::uint32_t>(now - stats_ms_) >= kStatsIntervalMs) {
        stats_ms_ = now;
        if (drops_.total() != logged_drops_) {
            log_drop_counts();
            logged_drops_ = drops_.total();
        }
    }
}

void Controller::raise(StatusFlag reason, const char *detail) {
    if (lockout_.raise(reason)) {
        spdlog::info("locked out: {}{}{} (lockout_id {})", safety::flag_name(reason),
                     detail ? ": " : "", detail ? detail : "",
                     static_cast<unsigned>(lockout_.lockout_id()));
    }
    leave_driving();
}

void Controller::leave_driving() {
    driving_ = false;
    limited_ = false;
    watchdog_.deactivate();
    ackermann_.reset();
}

void Controller::apply_safe_outputs() {
    const hal::Status motor = motor_.stop();
    if (!motor.is_ok()) {
        raise(StatusFlag::MotorDriverError, hal::to_string(motor));
    }
    // Write the servo only when its pulse isn't the centre already.
    if (!steering_.ready() || steering_.duty_ns() != centre_ns_) {
        const hal::Status servo = steering_.centre();
        if (!servo.is_ok()) {
            raise(StatusFlag::ServoError, hal::to_string(servo));
        }
    }
}

void Controller::apply_drive_outputs(std::uint32_t dt_ms) {
    const control::AckermannOutput out =
        ackermann_.step(command_.speed_mm_s, command_.steering_mrad, dt_ms);

    // Write the servo only when its pulse changes.
    bool clamped = false;
    const std::uint32_t pulse_ns =
        drivers::steering_pulse_ns(steering_.config(), out.steering_mrad, clamped);
    if (!steering_.ready() || steering_.duty_ns() != pulse_ns) {
        const hal::Status servo = steering_.set_angle_mrad(out.steering_mrad);
        if (!servo.is_ok()) {
            raise(StatusFlag::ServoError, hal::to_string(servo));
            return;
        }
    }
    const hal::Status motor = motor_.set_wheel_speeds(out.left_pulses, out.right_pulses);
    if (!motor.is_ok()) {
        raise(StatusFlag::MotorDriverError, hal::to_string(motor));
        return;
    }
    limited_ = out.limited() || motor_.last_command_clamped() || clamped;
}

void Controller::read_inputs(std::uint32_t now) {
    if (lockout_.has(StatusFlag::MotorDriverError)) {
        // The bus or the board is at fault. Only the stop write is tried each
        // tick: on a stuck bus every transfer blocks for about 1 s.
        inputs_valid_ = false;
        have_totals_ = false;
        speed_left_mm_s_ = 0;
        speed_right_mm_s_ = 0;
        return;
    }
    drivers::EncoderTotals totals;
    hal::Status status = motor_.read_encoder_totals(totals);
    if (status.is_ok()) {
        if (have_totals_) {
            const std::uint32_t dt_ms = now - totals_ms_;
            speed_left_mm_s_ = control::pulses_to_mm_s(
                ackermann_.config(), wrapping_delta(totals.left, totals_.left), dt_ms);
            speed_right_mm_s_ = control::pulses_to_mm_s(
                ackermann_.config(), wrapping_delta(totals.right, totals_.right), dt_ms);
        }
        totals_ = totals;
        totals_ms_ = now;
        have_totals_ = true;
        std::uint16_t mv = 0;
        status = motor_.read_supply_mv(mv);
    }
    if (!status.is_ok()) {
        inputs_valid_ = false;
        speed_left_mm_s_ = 0;
        speed_right_mm_s_ = 0;
        raise(StatusFlag::MotorDriverError, hal::to_string(status));
        return;
    }
    inputs_valid_ = true;
    if (motor_.supply_low()) {
        char detail[32];
        std::snprintf(detail, sizeof detail, "%u mV", static_cast<unsigned>(motor_.supply_mv()));
        raise(StatusFlag::NoMotorPower, detail);
    }
}

// --- Send ---------------------------------------------------------------------

protocol::StatusFlags Controller::status() const {
    protocol::StatusFlags flags(lockout_.reasons());
    if (!driving_) {
        flags.set(StatusFlag::SafeState);
    } else if (limited_) {
        flags.set(StatusFlag::Limited);
    }
    return flags;
}

protocol::Feedback Controller::make_feedback(std::uint32_t now) const {
    protocol::Feedback fb;
    fb.timestamp_ms = now;
    fb.encoder_left = totals_.left;
    fb.encoder_right = totals_.right;
    fb.speed_left_mm_s = speed_left_mm_s_;
    fb.speed_right_mm_s = speed_right_mm_s_;
    fb.supply_mv = inputs_valid_ ? motor_.supply_mv() : 0;
    fb.status = status();
    fb.lockout_id = lockout_.lockout_id();
    fb.last_rx_seq = session_.last_seq();
    return fb;
}

void Controller::send_feedback(const Endpoint &to, std::uint32_t now) {
    send(protocol::make_feedback(tx_seq_, make_feedback(now)), to);
}

void Controller::send(const Message &msg, const Endpoint &to) {
    std::uint8_t buffer[protocol::kMaxMessageSize];
    const std::size_t size = protocol::encode(msg, buffer, sizeof buffer);
    if (size == 0) {
        return; // can't happen: every message built here is a defined type
    }
    sink_.send_to(to, buffer, size);
    tx_seq_ = static_cast<std::uint16_t>(tx_seq_ + 1);
}

void Controller::log_drop_counts() const {
    const DropCounts &d = drops_;
    spdlog::debug("dropped {}: not_allowed {}, too_short {}, bad_magic {}, bad_version {}, "
                  "unknown_type {}, wrong_direction {}, bad_length {}, other_sender {}, "
                  "out_of_order {}",
                  static_cast<unsigned>(d.total()), static_cast<unsigned>(d.not_allowed),
                  static_cast<unsigned>(d.too_short), static_cast<unsigned>(d.bad_magic),
                  static_cast<unsigned>(d.bad_version), static_cast<unsigned>(d.unknown_type),
                  static_cast<unsigned>(d.wrong_direction), static_cast<unsigned>(d.bad_length),
                  static_cast<unsigned>(d.other_sender), static_cast<unsigned>(d.out_of_order));
}

std::uint16_t Controller::lockout_id() const {
    return lockout_.lockout_id();
}

bool Controller::locked_out() const {
    return lockout_.locked_out();
}

bool Controller::driving() const {
    return driving_;
}

const DropCounts &Controller::drops() const {
    return drops_;
}

const protocol::Session &Controller::session() const {
    return session_;
}

const drivers::MotorDriver &Controller::motor() const {
    return motor_;
}

const drivers::SteeringDriver &Controller::steering() const {
    return steering_;
}

std::uint16_t Controller::tx_seq() const {
    return tx_seq_;
}

} // namespace drive::app
