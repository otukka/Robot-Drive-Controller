// The UDP socket and the Asio event loop on loopback: datagrams in and out,
// the control tick, and an exit signal leading to the safe state. The controller
// runs on FakeI2cBus and FakePwm; time is the real monotonic clock.

#include "app/asio_status.h"
#include "app/controller.h"
#include "app/event_loop.h"
#include "app/udp_socket.h"
#include "drivers/hiwonder_registers.h"
#include "fakes/fake_i2c_bus.h"
#include "fakes/fake_pwm.h"
#include "hal/monotonic_clock.h"
#include "protocol/codec.h"

#include <asio/error.hpp>
#include <asio/io_context.hpp>
#include <catch2/catch_test_macros.hpp>
#include <spdlog/spdlog.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <poll.h>
#include <thread>
#include <unistd.h>
#include <vector>

using drive::app::Controller;
using drive::app::EventLoop;
using drive::app::LoopResult;
using drive::app::UdpSocket;
using drive::protocol::Endpoint;
using drive::protocol::Message;
using drive::protocol::MsgType;
namespace protocol = drive::protocol;
namespace hiwonder = drive::drivers::hiwonder;

namespace {

constexpr std::uint32_t kLoopback = 0x7F000001u;

void no_sleep(std::uint32_t) {
}

// Waits up to timeout_ms for one datagram on socket.
bool receive_within(UdpSocket &socket, int timeout_ms, std::vector<std::uint8_t> &data,
                    Endpoint &from) {
    pollfd p{socket.fd(), POLLIN, 0};
    if (::poll(&p, 1, timeout_ms) != 1) {
        return false;
    }
    std::uint8_t buffer[64];
    std::size_t length = 0;
    drive::hal::Status error;
    if (socket.receive(buffer, sizeof buffer, length, from, error) !=
        UdpSocket::Receive::Datagram) {
        return false;
    }
    data.assign(buffer, buffer + (length < sizeof buffer ? length : sizeof buffer));
    return true;
}

// Waits for a message of `type`, skipping others (periodic FEEDBACK).
bool wait_for(UdpSocket &socket, MsgType type, Message &out) {
    for (int i = 0; i < 50; ++i) {
        std::vector<std::uint8_t> data;
        Endpoint from;
        if (!receive_within(socket, 2000, data, from)) {
            return false;
        }
        if (protocol::decode(data.data(), data.size(), out) == protocol::DecodeStatus::Ok &&
            out.type == type) {
            return true;
        }
    }
    return false;
}

void send(UdpSocket &socket, std::uint16_t port, const Message &msg) {
    std::uint8_t buffer[protocol::kMaxMessageSize];
    const std::size_t size = protocol::encode(msg, buffer, sizeof buffer);
    socket.send_to(Endpoint{kLoopback, port}, buffer, size);
}

} // namespace

TEST_CASE("UdpSocket: datagrams both ways on loopback") {
    asio::io_context io;
    UdpSocket a(io);
    UdpSocket b(io);
    REQUIRE(a.open(0, kLoopback).is_ok());
    REQUIRE(b.open(0, kLoopback).is_ok());
    REQUIRE(a.local_port() != 0);

    std::uint8_t buffer[8];
    std::size_t length = 0;
    Endpoint from;
    drive::hal::Status error;
    CHECK(a.receive(buffer, sizeof buffer, length, from, error) == UdpSocket::Receive::Empty);

    const std::uint8_t hello[] = {1, 2, 3};
    b.send_to(Endpoint{kLoopback, a.local_port()}, hello, sizeof hello);
    std::vector<std::uint8_t> data;
    REQUIRE(receive_within(a, 1000, data, from));
    CHECK(data == std::vector<std::uint8_t>{1, 2, 3});
    CHECK(from.address == kLoopback);
    CHECK(from.port == b.local_port());
    CHECK(b.send_failures() == 0);

    // A datagram longer than the buffer reports its real length.
    const std::vector<std::uint8_t> big(100, 0x52);
    b.send_to(Endpoint{kLoopback, a.local_port()}, big.data(), big.size());
    pollfd p{a.fd(), POLLIN, 0};
    REQUIRE(::poll(&p, 1, 1000) == 1);
    REQUIRE(a.receive(buffer, sizeof buffer, length, from, error) == UdpSocket::Receive::Datagram);
    CHECK(length == 100);
}

TEST_CASE("UdpSocket: a port in use can't be bound twice") {
    asio::io_context io;
    UdpSocket a(io);
    UdpSocket b(io);
    REQUIRE(a.open(0, kLoopback).is_ok());
    CHECK(b.open(a.local_port(), kLoopback).error() == EADDRINUSE);
}

TEST_CASE("EventLoop: packets, ticks, and SIGTERM leading to the safe state") {
    spdlog::set_level(spdlog::level::off);
    EventLoop loop;
    REQUIRE(loop.catch_exit_signals().is_ok());

    drive::fakes::FakeI2cBus bus;
    drive::fakes::FakePwm pwm;
    bus.add_device(hiwonder::kDefaultAddress);
    bus.set_registers(hiwonder::kDefaultAddress, hiwonder::kRegSupply, {0x7e, 0x10});
    drive::hal::MonotonicClock clock;
    drive::config::DriveConfig config;
    config.network.command_timeout_ms = 5000; // don't let a slow test machine time out

    UdpSocket socket(loop.context());
    REQUIRE(socket.open(0, kLoopback).is_ok());
    const std::uint16_t port = socket.local_port();
    Controller controller(config, bus, pwm, clock, socket, no_sleep);
    controller.start();
    REQUIRE(loop.set_control_rate(config.control_hz).is_ok());

    // A client on another thread, with its own io_context: reset, drive, wait
    // for the motors to turn, then send SIGTERM to the process. The loop's
    // signal_set catches it, whichever thread it is delivered to.
    bool client_ok = false;
    std::thread client([&] {
        asio::io_context client_io;
        UdpSocket pc(client_io);
        if (!pc.open(0, kLoopback).is_ok()) {
            ::kill(::getpid(), SIGTERM);
            return;
        }
        Message reply;
        send(pc, port, protocol::make_ping(1));
        const bool pong = wait_for(pc, MsgType::Pong, reply) && reply.pong.ping_seq == 1 &&
                          reply.pong.lockout_id == 1;
        send(pc, port, protocol::make_reset(2, 1));
        const bool reset = wait_for(pc, MsgType::Feedback, reply) &&
                           (reply.feedback.status.bits() & protocol::kLockoutReasons) == 0;
        bool moving = false;
        for (std::uint16_t seq = 3; seq < 100 && !moving; ++seq) {
            send(pc, port, protocol::make_drive(seq, 300, 0));
            // Driving shows as FEEDBACK without SAFE_STATE.
            moving = wait_for(pc, MsgType::Feedback, reply) &&
                     (reply.feedback.status.bits() & 0x0100) == 0;
            ::usleep(20000);
        }
        client_ok = pong && reset && moving;
        ::kill(::getpid(), SIGTERM);
    });

    const LoopResult result = loop.run(controller, socket);
    client.join();

    CHECK(client_ok);
    CHECK(result.reason == LoopResult::Reason::Signal);
    CHECK(result.signal == SIGTERM);
    // The loop called shutdown(): motors stopped, steering centred.
    CHECK(bus.registers(hiwonder::kDefaultAddress, hiwonder::kRegFixedSpeed, 4) ==
          std::vector<std::uint8_t>(4, 0));
    CHECK(pwm.duty_ns() == 1500000);
    CHECK(pwm.enabled());
    // It wrote nonzero speeds before that.
    bool drove = false;
    for (const auto &t : bus.transactions()) {
        drove = drove || (t.reg == hiwonder::kRegFixedSpeed && t.data[2] != 0);
    }
    CHECK(drove);
    CHECK(controller.drops().total() == 0);
}

TEST_CASE("EventLoop: a signal pending at start stops before any datagram") {
    spdlog::set_level(spdlog::level::off);
    EventLoop loop;
    REQUIRE(loop.catch_exit_signals().is_ok());

    drive::fakes::FakeI2cBus bus;
    drive::fakes::FakePwm pwm;
    bus.add_device(hiwonder::kDefaultAddress);
    drive::hal::MonotonicClock clock;
    drive::config::DriveConfig config;
    UdpSocket socket(loop.context());
    REQUIRE(socket.open(0, kLoopback).is_ok());
    Controller controller(config, bus, pwm, clock, socket, no_sleep);
    controller.start();
    REQUIRE(loop.set_control_rate(config.control_hz).is_ok());

    asio::io_context client_io;
    UdpSocket pc(client_io);
    REQUIRE(pc.open(0, kLoopback).is_ok());
    send(pc, socket.local_port(), protocol::make_ping(1));
    REQUIRE(::raise(SIGINT) == 0); // caught, waits for run()

    const LoopResult result = loop.run(controller, socket);
    CHECK(result.reason == LoopResult::Reason::Signal);
    CHECK(result.signal == SIGINT);
    CHECK(socket.send_failures() == 0);
    std::vector<std::uint8_t> data;
    Endpoint from;
    CHECK_FALSE(receive_within(pc, 100, data, from)); // the PING got no PONG
}

TEST_CASE("EventLoop: a control rate of 0 is rejected") {
    EventLoop loop;
    CHECK(loop.set_control_rate(0).error() == EINVAL);
    CHECK(loop.set_control_rate(50).is_ok());
}

TEST_CASE("to_status: errno values from Asio and std, EIO for the rest") {
    CHECK(drive::app::to_status(std::error_code()).is_ok());
    CHECK(drive::app::to_status(asio::error::address_in_use).error() == EADDRINUSE);
    CHECK(drive::app::to_status(std::make_error_code(std::errc::invalid_argument)).error() ==
          EINVAL);
    CHECK(drive::app::to_status(asio::error::eof).error() == EIO);
}
