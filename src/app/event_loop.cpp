#include "app/event_loop.h"

#include "app/asio_status.h"
#include "protocol/codec.h"

#include <asio/error.hpp>
#include <spdlog/spdlog.h>

#include <cerrno>
#include <csignal>
#include <cstring>

namespace drive::app {

namespace {

// The io_context runs on one thread only.
constexpr int kConcurrencyHint = 1;

bool aborted(const std::error_code &error) {
    return error == asio::error::operation_aborted;
}

} // namespace

EventLoop::EventLoop() : io_(kConcurrencyHint), signals_(io_), tick_timer_(io_) {
}

asio::io_context &EventLoop::context() {
    return io_;
}

hal::Status EventLoop::catch_exit_signals() {
    for (const int signal : {SIGINT, SIGTERM, SIGHUP}) {
        std::error_code error;
        signals_.add(signal, asio::signal_set::flags::restart, error);
        if (error) {
            return to_status(error);
        }
    }
    return hal::Status::success();
}

hal::Status EventLoop::set_control_rate(std::uint32_t control_hz) {
    if (control_hz == 0) {
        return hal::Status::from_errno(EINVAL);
    }
    period_ = std::chrono::duration_cast<Clock::duration>(
        std::chrono::nanoseconds(1000000000LL / static_cast<long long>(control_hz)));
    return hal::Status::success();
}

LoopResult EventLoop::run(Controller &controller, UdpSocket &socket) {
    controller_ = &controller;
    socket_ = &socket;
    stopped_ = false;
    result_ = LoopResult{};
    if (period_ == Clock::duration::zero() || socket.fd() < 0) {
        stop_with_error(std::make_error_code(std::errc::bad_file_descriptor),
                        "event loop not set up");
        controller.shutdown();
        return result_;
    }

    // Asio's run() and poll() throw std::system_error when the io_context
    // itself fails.
    try {
        // A signal caught before the loop started stops it here, before
        // anything else is read.
        io_.restart();
        wait_for_signal();
        io_.poll();
        if (!stopped_) {
            next_tick_ = Clock::now() + period_;
            wait_for_datagrams();
            wait_for_tick();
            io_.run();
        }
        if (!stopped_) {
            // Out of work, which the waits above rule out.
            stop_with_error(std::make_error_code(std::errc::io_error), "event loop");
        }
    } catch (const std::system_error &e) {
        stop_with_error(e.code(), "event loop");
    }
    controller.shutdown();
    return result_;
}

std::uint64_t EventLoop::missed_ticks() const {
    return missed_ticks_;
}

void EventLoop::wait_for_signal() {
    signals_.async_wait([this](const std::error_code &error, int signal) {
        if (aborted(error)) {
            return;
        }
        if (error) {
            stop_with_error(error, "signal wait");
            return;
        }
        spdlog::info("signal {} ({}): stopping", signal, strsignal(signal));
        result_.reason = LoopResult::Reason::Signal;
        result_.signal = signal;
        stopped_ = true;
        io_.stop();
    });
}

void EventLoop::wait_for_datagrams() {
    socket_->async_wait_readable([this](const std::error_code &error) {
        if (aborted(error)) {
            return;
        }
        if (error) {
            stop_with_error(error, "UDP socket wait");
            return;
        }
        read_datagrams();
        wait_for_datagrams();
    });
}

void EventLoop::wait_for_tick() {
    tick_timer_.expires_at(next_tick_);
    tick_timer_.async_wait([this](const std::error_code &error) { on_tick(error); });
}

void EventLoop::on_tick(const std::error_code &error) {
    if (aborted(error)) {
        return;
    }
    if (error) {
        stop_with_error(error, "tick timer");
        return;
    }
    // Datagrams that came in time go first, so they feed the watchdog before
    // the tick checks it.
    read_datagrams();

    // A tick more than one period late runs once, and the ticks it skipped
    // are counted. The next one stays on the original schedule.
    const Clock::time_point now = Clock::now();
    std::uint64_t expirations = 1;
    if (now >= next_tick_ + period_) {
        expirations += static_cast<std::uint64_t>((now - next_tick_) / period_);
    }
    next_tick_ += period_ * static_cast<Clock::rep>(expirations);
    if (expirations > 1) {
        missed_ticks_ += expirations - 1;
        spdlog::debug("control tick late: {} ticks merged", static_cast<unsigned>(expirations));
    }
    controller_->on_tick();
    wait_for_tick();
}

void EventLoop::read_datagrams() {
    // One byte more than the largest message, so an oversized datagram cut to
    // the buffer size can't pass the length check.
    std::uint8_t buffer[protocol::kMaxMessageSize + 1];
    for (int i = 0; i < kMaxDatagramsPerWake; ++i) {
        std::size_t length = 0;
        protocol::Endpoint from;
        hal::Status error;
        const UdpSocket::Receive r = socket_->receive(buffer, sizeof buffer, length, from, error);
        if (r == UdpSocket::Receive::Empty) {
            break;
        }
        if (r == UdpSocket::Receive::Error) {
            spdlog::debug("receive: {}", hal::to_string(error));
            break;
        }
        // A longer datagram was cut to the buffer size, which is no valid
        // message size, so the length check still drops it.
        controller_->on_datagram(from, buffer, length < sizeof buffer ? length : sizeof buffer);
    }
}

void EventLoop::stop_with_error(const std::error_code &error, const char *what) {
    result_.reason = LoopResult::Reason::Error;
    result_.error = to_status(error);
    spdlog::error("{}: {}", what, hal::to_string(result_.error));
    stopped_ = true;
    io_.stop();
}

} // namespace drive::app
