// The whole controller against the fakes: FakeClock, FakeI2cBus, FakePwm and
// injected packets, with replies recorded. Covers startup, the lockout and
// RESET, the watchdog, sessions, ESTOP, faults, the feedback stream and a
// malformed-packet flood. The rules are docs/protocol.md; the controller's
// behaviour is docs/controller.md.

#include "app/controller.h"
#include "app/log.h"
#include "drivers/hiwonder_registers.h"
#include "fakes/fake_clock.h"
#include "fakes/fake_i2c_bus.h"
#include "fakes/fake_pwm.h"
#include "fakes/recording_sink.h"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <vector>

using drive::app::Controller;
using drive::config::DriveConfig;
using drive::fakes::FakeClock;
using drive::fakes::FakeI2cBus;
using drive::fakes::FakePwm;
using drive::fakes::I2cTransaction;
using drive::fakes::PwmCall;
using drive::fakes::RecordingSink;
using drive::protocol::Endpoint;
using drive::protocol::Message;
using drive::protocol::MsgType;
using drive::protocol::StatusFlag;
namespace protocol = drive::protocol;
namespace hiwonder = drive::drivers::hiwonder;

using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint8_t kAddr = 0x34;
constexpr Endpoint kPc{0xC0A8000Au, 40000};    // 192.168.0.10
constexpr Endpoint kOther{0xC0A8000Bu, 41000}; // 192.168.0.11
constexpr std::uint32_t kTickMs = 20;          // 50 Hz, the default
constexpr std::uint32_t kCentreNs = 1500000;

constexpr std::uint16_t kTimeout = 0x0001;
constexpr std::uint16_t kNoMotorPower = 0x0002;
constexpr std::uint16_t kMotorDriverError = 0x0004;
constexpr std::uint16_t kServoError = 0x0008;
constexpr std::uint16_t kEstop = 0x0010;
constexpr std::uint16_t kStartup = 0x0020;
constexpr std::uint16_t kSafeState = 0x0100;
constexpr std::uint16_t kLimited = 0x0200;

void no_sleep(std::uint32_t) {
}

using Sent = RecordingSink::Sent;

Bytes le32(std::int32_t v) {
    const auto u = static_cast<std::uint32_t>(v);
    return {static_cast<std::uint8_t>(u), static_cast<std::uint8_t>(u >> 8),
            static_cast<std::uint8_t>(u >> 16), static_cast<std::uint8_t>(u >> 24)};
}

struct Rig {
    explicit Rig(const DriveConfig &c = DriveConfig{})
        : config(c), controller(config, bus, pwm, clock, sink, no_sleep) {
        drive::app::set_log_level(drive::app::LogLevel::Quiet);
        bus.add_device(kAddr);
        set_supply(4222);
    }

    void set_supply(std::uint16_t mv) {
        bus.set_registers(kAddr, hiwonder::kRegSupply,
                          {static_cast<std::uint8_t>(mv), static_cast<std::uint8_t>(mv >> 8)});
    }
    // Raw totals of motors M1 (left, reversed) and M3 (right).
    void set_totals(std::int32_t m1, std::int32_t m3) {
        bus.set_registers(kAddr, hiwonder::kRegEncoderTotal, le32(m1));
        bus.set_registers(kAddr, hiwonder::kRegEncoderTotal + 8, le32(m3));
    }

    void packet(const Message &msg, const Endpoint &from = kPc) {
        std::uint8_t buffer[protocol::kMaxMessageSize];
        const std::size_t size = protocol::encode(msg, buffer, sizeof buffer);
        REQUIRE(size > 0);
        controller.on_datagram(from, buffer, size);
    }
    void raw(const Bytes &bytes, const Endpoint &from = kPc) {
        controller.on_datagram(from, bytes.data(), bytes.size());
    }
    void drive(int speed, int steering, const Endpoint &from = kPc) {
        packet(protocol::make_drive(seq++, static_cast<std::int16_t>(speed),
                                    static_cast<std::int16_t>(steering)),
               from);
    }
    void stop(const Endpoint &from = kPc) {
        packet(protocol::make_stop(seq++), from);
    }
    void estop(const Endpoint &from = kPc) {
        packet(protocol::make_estop(seq++), from);
    }
    void reset(std::uint16_t lockout_id, const Endpoint &from = kPc) {
        packet(protocol::make_reset(seq++, lockout_id), from);
    }
    void tick(int count = 1) {
        for (int i = 0; i < count; ++i) {
            clock.advance(kTickMs);
            controller.on_tick();
        }
    }
    // Started and not locked out, with nothing recorded yet.
    void ready() {
        controller.start();
        reset(controller.lockout_id());
        REQUIRE_FALSE(controller.locked_out());
        sink.sent.clear();
        bus.clear_transactions();
        pwm.clear_calls();
    }

    // Speed registers of M1 and M3 (left and right wheels, raw).
    std::int8_t m1() const {
        return static_cast<std::int8_t>(bus.registers(kAddr, hiwonder::kRegFixedSpeed, 4)[0]);
    }
    std::int8_t m3() const {
        return static_cast<std::int8_t>(bus.registers(kAddr, hiwonder::kRegFixedSpeed, 4)[2]);
    }
    bool motors_stopped() const {
        return bus.registers(kAddr, hiwonder::kRegFixedSpeed, 4) == Bytes(4, 0);
    }
    std::uint16_t status() const {
        return controller.status().bits();
    }
    const Sent &last() const {
        REQUIRE_FALSE(sink.sent.empty());
        REQUIRE(sink.sent.back().decoded);
        return sink.sent.back();
    }
    std::vector<protocol::Feedback> feedbacks_to(const Endpoint &to) const {
        std::vector<protocol::Feedback> out;
        for (const Sent &s : sink.sent) {
            REQUIRE(s.decoded);
            if (s.to == to && s.msg.type == MsgType::Feedback) {
                out.push_back(s.msg.feedback);
            }
        }
        return out;
    }

    DriveConfig config;
    FakeClock clock{5000};
    FakeI2cBus bus;
    FakePwm pwm;
    RecordingSink sink;
    Controller controller;
    std::uint16_t seq = 100;
};

} // namespace

TEST_CASE("Controller: startup is locked out with STARTUP, outputs safe, driver initialised") {
    Rig r;
    r.controller.start();

    const auto &t = r.bus.transactions();
    REQUIRE_FALSE(t.empty());
    // The first motor write is zero speed, before the setup writes.
    CHECK(t[0].kind == I2cTransaction::Kind::Write);
    CHECK(t[0].reg == hiwonder::kRegFixedSpeed);
    CHECK(t[0].data == Bytes(4, 0));
    bool type_written = false;
    for (const I2cTransaction &x : t) {
        type_written = type_written || (x.reg == hiwonder::kRegMotorType && x.data == Bytes{3});
    }
    CHECK(type_written);
    CHECK(r.controller.motor().initialised());

    CHECK(r.pwm.enabled());
    CHECK(r.pwm.period_ns() == 20000000);
    CHECK(r.pwm.duty_ns() == kCentreNs);

    CHECK(r.status() == (kStartup | kSafeState));
    CHECK(r.controller.lockout_id() == 1);
    CHECK(r.motors_stopped());
}

TEST_CASE("Controller: no FEEDBACK before the first session") {
    Rig r;
    r.controller.start();
    r.tick(50);
    CHECK(r.sink.sent.empty());
}

TEST_CASE("Controller: DRIVE has no effect while locked out, but keeps the session") {
    Rig r;
    r.controller.start();
    for (int i = 0; i < 10; ++i) {
        r.drive(300, 200);
        r.tick();
    }
    CHECK(r.motors_stopped());
    CHECK(r.pwm.duty_ns() == kCentreNs);
    CHECK_FALSE(r.controller.driving());
    CHECK(r.status() == (kStartup | kSafeState));

    const auto fb = r.feedbacks_to(kPc);
    REQUIRE_FALSE(fb.empty());
    CHECK(fb.back().status.bits() == (kStartup | kSafeState));
    CHECK(fb.back().last_rx_seq == static_cast<std::uint16_t>(r.seq - 1));
    CHECK(r.controller.session().peer() == kPc);
}

TEST_CASE("Controller: RESET") {
    Rig r;
    r.controller.start();
    REQUIRE(r.controller.lockout_id() == 1);

    SECTION("with the current lockout_id clears the lockout, into the safe state") {
        r.reset(1);
        CHECK_FALSE(r.controller.locked_out());
        CHECK(r.status() == kSafeState);
        // The reply goes to the sender at once and shows the result.
        REQUIRE(r.sink.sent.size() == 1);
        CHECK(r.last().to == kPc);
        CHECK(r.last().msg.type == MsgType::Feedback);
        CHECK(r.last().msg.feedback.status.bits() == kSafeState);
        CHECK(r.last().msg.feedback.lockout_id == 1);
        // Still stopped until a DRIVE.
        r.tick(10);
        CHECK(r.motors_stopped());
        r.drive(200, 0);
        r.tick();
        CHECK(r.controller.driving());
        CHECK(r.m3() > 0);
        CHECK(r.m1() < 0); // left wheel reversed
        CHECK((r.status() & kSafeState) == 0);
    }
    SECTION("with a wrong lockout_id changes nothing, and replies") {
        r.reset(0);
        r.reset(2);
        CHECK(r.controller.locked_out());
        CHECK(r.controller.lockout_id() == 1);
        REQUIRE(r.sink.sent.size() == 2);
        CHECK(r.last().msg.feedback.status.bits() == (kStartup | kSafeState));
    }
    SECTION("with a stale lockout_id can't clear a newer lockout") {
        r.reset(1);
        r.estop(kOther);
        REQUIRE(r.controller.lockout_id() == 2);
        r.reset(1); // delayed duplicate of the first RESET
        CHECK(r.controller.locked_out());
        CHECK(r.status() == (kEstop | kSafeState));
        r.reset(2);
        CHECK_FALSE(r.controller.locked_out());
    }
    SECTION("while not locked out changes nothing, and replies") {
        r.reset(1);
        r.reset(1);
        CHECK_FALSE(r.controller.locked_out());
        CHECK(r.controller.lockout_id() == 1);
        CHECK(r.sink.sent.size() == 2);
    }
}

TEST_CASE("Controller: after a RESET the robot drives only on the next DRIVE") {
    Rig r;
    r.controller.start();
    // A client streams DRIVE through the lockout; another client resets.
    for (int i = 0; i < 5; ++i) {
        r.drive(300, 0);
        r.tick();
    }
    r.reset(1, kOther);
    r.tick(5);
    CHECK(r.motors_stopped());
    CHECK(r.status() == kSafeState);
    r.drive(300, 0);
    r.tick();
    CHECK(r.controller.driving());
    CHECK_FALSE(r.motors_stopped());
}

TEST_CASE("Controller: the watchdog expires at the exact tick and locks out with TIMEOUT") {
    Rig r;
    r.ready();
    r.drive(200, 100); // at T; timeout 300 ms
    r.tick(14);        // T + 280
    CHECK(r.controller.driving());
    CHECK_FALSE(r.motors_stopped());
    CHECK(r.pwm.duty_ns() != kCentreNs);

    r.tick(); // T + 300
    CHECK_FALSE(r.controller.driving());
    CHECK(r.status() == (kTimeout | kSafeState));
    CHECK(r.controller.lockout_id() == 2);
    // In the same tick: motors stopped, steering centred.
    CHECK(r.motors_stopped());
    CHECK(r.pwm.duty_ns() == kCentreNs);

    // DRIVE stays without effect until a RESET.
    r.drive(200, 0);
    r.tick(3);
    CHECK(r.motors_stopped());
    r.reset(2);
    r.drive(200, 0);
    r.tick();
    CHECK_FALSE(r.motors_stopped());
}

TEST_CASE("Controller: each accepted DRIVE moves the deadline") {
    Rig r;
    r.ready();
    for (int i = 0; i < 50; ++i) { // 1 s at 50 Hz, a DRIVE every 100 ms
        if (i % 5 == 0) {
            r.drive(200, 0);
        }
        r.tick();
    }
    CHECK(r.controller.driving());
    CHECK_FALSE(r.controller.locked_out());
}

TEST_CASE("Controller: no timeout while stopped") {
    Rig r;
    r.ready();
    SECTION("after a STOP") {
        r.drive(200, 0);
        r.tick(5);
        r.stop();
        r.tick(100); // 2 s
    }
    SECTION("after a RESET, with no command at all") {
        r.tick(100);
    }
    CHECK_FALSE(r.controller.locked_out());
    CHECK(r.status() == kSafeState);
    CHECK(r.motors_stopped());
}

TEST_CASE("Controller: STOP stops at once without a lockout") {
    Rig r;
    r.ready();
    r.drive(300, 300);
    r.tick(10);
    REQUIRE_FALSE(r.motors_stopped());
    r.stop(); // no tick
    CHECK(r.motors_stopped());
    CHECK(r.pwm.duty_ns() == kCentreNs);
    CHECK(r.status() == kSafeState);
    CHECK_FALSE(r.controller.locked_out());

    // The next DRIVE starts again from standstill (acceleration limit).
    r.drive(300, 0);
    r.tick();
    CHECK(r.m3() == 1); // 20 mm/s in the first 20 ms: 1.3 pulses per 10 ms
    CHECK(r.controller.driving());
}

TEST_CASE("Controller: ESTOP from a non-peer during a session") {
    Rig r;
    r.ready();
    r.drive(300, 0);
    r.tick(10);
    REQUIRE_FALSE(r.motors_stopped());

    r.estop(kOther); // no tick
    CHECK(r.motors_stopped());
    CHECK(r.status() == (kEstop | kSafeState));
    CHECK(r.controller.lockout_id() == 2);
    CHECK(r.last().to == kOther);
    CHECK(r.last().msg.type == MsgType::Feedback);
    CHECK(r.last().msg.feedback.status.bits() == (kEstop | kSafeState));
    CHECK(r.last().msg.feedback.lockout_id == 2);

    // The peer's DRIVE stream has no effect, the other sender's is dropped.
    r.drive(300, 0);
    r.tick();
    CHECK(r.motors_stopped());
    r.drive(300, 0, kOther);
    CHECK(r.controller.drops().other_sender == 1);

    // Every ESTOP is a lockout event.
    r.estop(kOther);
    CHECK(r.controller.lockout_id() == 3);
}

TEST_CASE("Controller: I2C errors lock out with MOTOR_DRIVER_ERROR and stop") {
    Rig r;
    r.ready();
    r.drive(300, 0);
    r.tick(5);

    SECTION("a speed write that fails after its retries") {
        r.bus.errors().fail_next(EIO, 3); // 1 + 2 retries
        r.tick();
        CHECK(r.status() == (kMotorDriverError | kSafeState));
        CHECK(r.controller.lockout_id() == 2);
        CHECK(r.motors_stopped()); // the stop write after it worked
    }
    SECTION("a bus with SDA held low (the supply reads 0)") {
        r.bus.set_sda(FakeI2cBus::Sda::HeldLow);
        r.tick();
        CHECK(r.status() == (kMotorDriverError | kSafeState));
        r.bus.set_sda(FakeI2cBus::Sda::Released);
    }
    SECTION("no device") {
        r.bus.remove_device(kAddr);
        r.tick();
        CHECK(r.status() == (kMotorDriverError | kSafeState));
        r.bus.add_device(kAddr);
    }
    CHECK_FALSE(r.controller.driving());

    // While locked out with it, only the stop write is tried each tick.
    r.bus.clear_transactions();
    r.tick(3);
    REQUIRE(r.bus.transactions().size() >= 3);
    for (const I2cTransaction &t : r.bus.transactions()) {
        CHECK(t.kind == I2cTransaction::Kind::Write);
        CHECK(t.reg == hiwonder::kRegFixedSpeed);
        CHECK(t.data == Bytes(4, 0));
    }
    // FEEDBACK reports no valid supply reading.
    r.stop();
    r.tick(3);
    REQUIRE_FALSE(r.feedbacks_to(kPc).empty());
    CHECK(r.feedbacks_to(kPc).back().supply_mv == 0);
}

TEST_CASE("Controller: RESET while a fault persists") {
    Rig r;
    r.ready();
    r.bus.errors().fail_always(EIO);
    r.tick();
    REQUIRE(r.status() == (kMotorDriverError | kSafeState));
    r.estop();
    REQUIRE(r.controller.lockout_id() == 3);

    r.reset(3); // the re-init fails: the fault stays, ESTOP goes
    CHECK(r.status() == (kMotorDriverError | kSafeState));
    CHECK(r.controller.lockout_id() == 3);
    CHECK(r.last().msg.feedback.status.bits() == (kMotorDriverError | kSafeState));
    CHECK_FALSE(r.controller.motor().initialised());

    r.bus.errors().clear();
    r.reset(3);
    CHECK_FALSE(r.controller.locked_out());
    CHECK(r.controller.motor().initialised());
    r.tick();
    CHECK_FALSE(r.controller.locked_out()); // the reads work again
}

TEST_CASE("Controller: PWM errors lock out with SERVO_ERROR; RESET re-initialises the servo") {
    Rig r;
    r.ready();
    r.drive(0, 300);
    r.pwm.errors().fail_always(EIO);
    r.tick();
    CHECK(r.status() == (kServoError | kSafeState));
    CHECK(r.controller.lockout_id() == 2);
    CHECK(r.motors_stopped());
    CHECK_FALSE(r.controller.steering().ready());

    r.reset(2);
    CHECK(r.controller.locked_out());

    r.pwm.errors().clear();
    r.reset(2);
    CHECK_FALSE(r.controller.locked_out());
    CHECK(r.controller.steering().ready());
    CHECK(r.pwm.duty_ns() == kCentreNs);
    CHECK(r.pwm.enabled());
}

TEST_CASE("Controller: low supply locks out with NO_MOTOR_POWER until it recovers") {
    DriveConfig c;
    c.motor.min_supply_mv = 5000;
    Rig r(c);
    r.controller.start(); // reads 4222 mV
    CHECK(r.status() == (kStartup | kNoMotorPower | kSafeState));
    CHECK(r.controller.lockout_id() == 2);

    r.reset(2);
    CHECK(r.status() == (kNoMotorPower | kSafeState));
    CHECK(r.controller.lockout_id() == 2);

    r.set_supply(6000);
    r.reset(2);
    CHECK_FALSE(r.controller.locked_out());
}

TEST_CASE("Controller: the allowlist drops other senders, ESTOP and RESET included") {
    DriveConfig c;
    c.network.allowlist[0] = kPc.address;
    c.network.allowlist_size = 1;
    Rig r(c);
    r.controller.start();

    r.packet(protocol::make_ping(1), kOther);
    r.estop(kOther);
    r.reset(1, kOther);
    CHECK(r.sink.sent.empty());
    CHECK(r.controller.drops().not_allowed == 3);
    CHECK(r.status() == (kStartup | kSafeState));

    r.packet(protocol::make_ping(2), kPc);
    CHECK(r.sink.sent.size() == 1);
}

TEST_CASE("Controller: PING gets a PONG and starts no session") {
    Rig r;
    r.controller.start();
    r.packet(protocol::make_ping(77), kOther);
    REQUIRE(r.sink.sent.size() == 1);
    const Sent &s = r.last();
    CHECK(s.to == kOther);
    CHECK(s.msg.type == MsgType::Pong);
    CHECK(s.msg.seq == 0);
    CHECK(s.msg.pong.ping_seq == 77);
    CHECK(s.msg.pong.timestamp_ms == 5000);
    CHECK(s.msg.pong.status.bits() == (kStartup | kSafeState));
    CHECK(s.msg.pong.lockout_id == 1);

    r.tick(10);
    CHECK(r.sink.sent.size() == 1);
    CHECK_FALSE(r.controller.session().has_peer());
}

TEST_CASE("Controller: FEEDBACK at the feedback rate, to the last peer") {
    Rig r;
    r.ready();
    r.stop();
    r.tick(50); // 1 s
    auto fb = r.feedbacks_to(kPc);
    CHECK(fb.size() == 20);
    // One seq counter for everything sent, without gaps.
    for (std::size_t i = 1; i < r.sink.sent.size(); ++i) {
        CHECK(r.sink.sent[i].msg.seq == static_cast<std::uint16_t>(r.sink.sent[i - 1].msg.seq + 1));
    }
    // The session has ended, but FEEDBACK still goes to the last peer.
    REQUIRE_FALSE(r.controller.session().active(r.clock.now_ms()));
    r.sink.sent.clear();
    r.tick(5);
    CHECK(r.feedbacks_to(kPc).size() == 2);
    // A new sender's session takes the stream over.
    r.stop(kOther);
    r.sink.sent.clear();
    r.tick(5);
    CHECK(r.feedbacks_to(kPc).empty());
    CHECK(r.feedbacks_to(kOther).size() == 2);
}

TEST_CASE("Controller: FEEDBACK fields") {
    DriveConfig c;
    c.network.feedback_hz = 50; // one per tick
    Rig r(c);
    r.ready();
    r.set_totals(-1000, 2000); // M1 is the reversed left wheel
    r.stop();
    r.tick();
    auto fb = r.feedbacks_to(kPc).back();
    CHECK(fb.timestamp_ms == r.clock.now_ms());
    CHECK(fb.encoder_left == 1000);
    CHECK(fb.encoder_right == 2000);
    CHECK(fb.supply_mv == 4222);
    CHECK(fb.status.bits() == kSafeState);
    CHECK(fb.lockout_id == 1);
    CHECK(fb.last_rx_seq == static_cast<std::uint16_t>(r.seq - 1));

    // 13 pulses in 20 ms: 13 / 6.464 pulses per mm / 0.02 s = 100.6 mm/s.
    r.set_totals(-1013, 2013);
    r.tick();
    fb = r.feedbacks_to(kPc).back();
    CHECK(fb.speed_left_mm_s == 101);
    CHECK(fb.speed_right_mm_s == 101);
    // Totals wrap as int32.
    r.set_totals(-1013, INT32_MAX);
    r.tick();
    r.set_totals(-1013, INT32_MIN + 12);
    r.tick();
    fb = r.feedbacks_to(kPc).back();
    CHECK(fb.encoder_right == INT32_MIN + 12);
    CHECK(fb.speed_right_mm_s == 101);
}

TEST_CASE("Controller: sessions and sequence numbers") {
    Rig r;
    r.ready();

    SECTION("another sender is dropped until the session times out") {
        r.stop(kPc);
        r.stop(kOther);
        CHECK(r.controller.drops().other_sender == 1);
        r.tick(15); // 300 ms
        r.stop(kOther);
        CHECK(r.controller.session().peer() == kOther);
        CHECK(r.controller.drops().other_sender == 1);
    }
    SECTION("a seq that isn't newer is dropped") {
        r.packet(protocol::make_stop(10));
        r.packet(protocol::make_stop(10));
        r.packet(protocol::make_stop(9));
        r.packet(protocol::make_drive(9, 300, 0));
        CHECK(r.controller.drops().out_of_order == 3);
        CHECK_FALSE(r.controller.driving());
        r.packet(protocol::make_stop(11));
        CHECK(r.controller.session().last_seq() == 11);
    }
}

TEST_CASE("Controller: LIMITED while a driving command is clamped") {
    Rig r;
    r.ready();
    r.drive(2000, 0); // above max_speed_mm_s (500)
    r.tick();
    CHECK(r.status() == kLimited);
    r.drive(200, 0);
    r.tick();
    CHECK(r.status() == 0);
    r.drive(200, 1000); // beyond the steering lock
    r.tick();
    CHECK(r.status() == kLimited);
    r.stop();
    CHECK(r.status() == kSafeState);
}

TEST_CASE("Controller: the servo is written only when its pulse changes") {
    Rig r;
    r.ready();
    r.drive(0, 314); // half of the left lock: 1500 + 200 us
    r.tick();
    CHECK(r.pwm.duty_ns() == 1700000);
    r.pwm.clear_calls();
    for (int i = 0; i < 5; ++i) {
        r.drive(0, 314);
        r.tick();
    }
    CHECK(r.pwm.calls().empty());
    r.drive(0, -314);
    r.tick();
    REQUIRE(r.pwm.calls().size() == 1);
    CHECK(r.pwm.calls()[0].op == PwmCall::Op::Duty);
    CHECK(r.pwm.duty_ns() == 1300000);
}

TEST_CASE("Controller: a malformed-packet flood leaves the outputs alone") {
    Rig r;
    r.ready();
    for (int i = 0; i < 25; ++i) { // up to speed
        r.drive(300, 100);
        r.tick();
    }
    const std::int8_t m1 = r.m1();
    const std::int8_t m3 = r.m3();
    const std::uint32_t duty = r.pwm.duty_ns();
    REQUIRE(m3 > 0);
    r.bus.clear_transactions();
    r.pwm.clear_calls();
    r.sink.sent.clear();

    const Bytes good = {0x52, 0x44, 0x01, 0x01, 0x00, 0x00, 0xf4, 0x01, 0x00, 0x00};
    auto flood = [&] {
        for (int i = 0; i < 100; ++i) {
            r.raw({});                                                           // too short
            r.raw({0x52, 0x44, 0x01});                                           // too short
            r.raw({0x58, 0x58, 0x01, 0x01, 0, 0, 0, 0, 0, 0});                   // bad magic
            r.raw({0x52, 0x44, 0x02, 0x01, 0, 0, 0, 0, 0, 0});                   // bad version
            r.raw({0x52, 0x44, 0x01, 0x7e, 0, 0, 0, 0, 0, 0});                   // unknown type
            r.raw({0x52, 0x44, 0x01, 0x01, 0, 0, 0xf4, 0x01});                   // bad length
            r.raw({0x52, 0x44, 0x01, 0x04, 0, 0, 0});                            // ESTOP + 1
            r.raw({0x52, 0x44, 0x01, 0x82, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}); // a PONG
            r.raw(good, kOther);                                                 // other sender
            r.raw(good);                                                         // old seq
        }
    };
    flood();
    CHECK(r.bus.transactions().empty());
    CHECK(r.pwm.calls().empty());
    CHECK(r.sink.sent.empty());
    CHECK(r.m1() == m1);
    CHECK(r.m3() == m3);
    CHECK(r.pwm.duty_ns() == duty);
    CHECK_FALSE(r.controller.locked_out());

    const auto &d = r.controller.drops();
    CHECK(d.too_short == 200);
    CHECK(d.bad_magic == 100);
    CHECK(d.bad_version == 100);
    CHECK(d.unknown_type == 100);
    CHECK(d.bad_length == 200);
    CHECK(d.wrong_direction == 100);
    CHECK(d.other_sender == 100);
    CHECK(d.out_of_order == 100);
    CHECK(d.total() == 1000);

    // Dropped packets don't feed the watchdog.
    for (int i = 0; i < 14; ++i) { // 20 + 14 × 20 = 300 ms after the last DRIVE
        flood();
        r.tick();
    }
    CHECK(r.status() == (kTimeout | kSafeState));
}

TEST_CASE("Controller: shutdown leaves the safe state") {
    Rig r;
    r.ready();
    r.drive(300, 300);
    r.tick(10);
    REQUIRE_FALSE(r.motors_stopped());
    REQUIRE(r.pwm.duty_ns() != kCentreNs);
    r.controller.shutdown();
    CHECK(r.motors_stopped());
    CHECK(r.pwm.duty_ns() == kCentreNs);
    CHECK(r.pwm.enabled());
    CHECK_FALSE(r.controller.driving());
}
