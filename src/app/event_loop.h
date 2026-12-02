#pragma once

// The controller's event loop: one thread running an Asio io_context, with
// the UDP socket, a steady_timer for the control tick and a signal_set for
// the exit signals. See docs/controller.md.

#include "app/controller.h"
#include "app/loop_result.h"
#include "app/udp_socket.h"
#include "hal/status.h"

#include <asio/io_context.hpp>
#include <asio/signal_set.hpp>
#include <asio/steady_timer.hpp>

#include <chrono>
#include <cstdint>
#include <system_error>

namespace drive::app {

class EventLoop {
  public:
    // Most datagrams read per wake-up, so a flood can't hold off the tick.
    static constexpr int kMaxDatagramsPerWake = 64;

    EventLoop();
    EventLoop(const EventLoop &) = delete;
    EventLoop &operator=(const EventLoop &) = delete;

    // The io_context the UDP socket is made on. It must outlive the socket,
    // so construct the socket after the loop.
    asio::io_context &context();

    // Catches SIGINT, SIGTERM and SIGHUP from now until the loop is
    // destroyed, so they wait for run() and the safe state instead of
    // killing the process. Call it first thing in main(), before any output
    // is touched. Interrupted system calls are restarted (SA_RESTART).
    hal::Status catch_exit_signals();

    // Sets the control tick to control_hz ticks per second. EINVAL for 0.
    hal::Status set_control_rate(std::uint32_t control_hz);

    // Runs until an exit signal or a fatal error; call it once. A signal
    // caught before run() stops it before any datagram is read. The first
    // tick comes one period after the start. Datagrams waiting at a tick are
    // handled before it, so a command that arrived in time feeds the
    // watchdog before it is checked. Calls controller.shutdown() before
    // returning, on every path but an exception from the controller, which
    // it passes on.
    LoopResult run(Controller &controller, UdpSocket &socket);

    // Ticks that came late enough to merge with the next one.
    std::uint64_t missed_ticks() const;

  private:
    using Clock = std::chrono::steady_clock;

    void wait_for_signal();
    void wait_for_datagrams();
    void wait_for_tick();
    void on_tick(const std::error_code &error);
    void read_datagrams();
    void stop_with_error(const std::error_code &error, const char *what);

    asio::io_context io_;
    asio::signal_set signals_;
    asio::steady_timer tick_timer_;
    Clock::duration period_{};
    Clock::time_point next_tick_;
    Controller *controller_ = nullptr;
    UdpSocket *socket_ = nullptr;
    bool stopped_ = false;
    LoopResult result_;
    std::uint64_t missed_ticks_ = 0;
};

} // namespace drive::app
