#pragma once

// The controller's event loop: one thread, poll() over the UDP socket, a
// timerfd for the control tick and a signalfd for the exit signals. See
// docs/controller.md.

#include "app/controller.h"
#include "app/loop_result.h"
#include "app/udp_socket.h"
#include "hal/status.h"

#include <cstdint>

namespace drive::app {

// Blocks SIGINT, SIGTERM and SIGHUP in the calling thread, so they wait for
// the event loop's signalfd instead of killing the process before the safe
// state. Call it first thing in main(), before any output is touched.
hal::Status block_exit_signals();

class EventLoop {
  public:
    // Most datagrams read per wake-up, so a flood can't hold off the tick.
    static constexpr int kMaxDatagramsPerWake = 64;

    EventLoop() = default;
    ~EventLoop();
    EventLoop(const EventLoop &) = delete;
    EventLoop &operator=(const EventLoop &) = delete;

    // Creates the tick timer (CLOCK_MONOTONIC, control_hz ticks per second,
    // first tick one period from now) and the signalfd for the signals
    // block_exit_signals() blocks.
    hal::Status open(std::uint32_t control_hz);

    // Runs until an exit signal or a fatal error. Datagrams are handled
    // before the tick when both are ready, so a command that arrived in time
    // feeds the watchdog before it is checked. Calls controller.shutdown()
    // before returning, on every path.
    LoopResult run(Controller &controller, UdpSocket &socket);

    // Ticks that came late enough to merge with the next one.
    std::uint64_t missed_ticks() const {
        return missed_ticks_;
    }

  private:
    int timer_fd_ = -1;
    int signal_fd_ = -1;
    std::uint64_t missed_ticks_ = 0;
};

} // namespace drive::app
