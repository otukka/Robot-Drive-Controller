#include "app/event_loop.h"

#include "protocol/codec.h"

#include <spdlog/spdlog.h>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <poll.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

namespace drive::app {

namespace {

sigset_t exit_signals() {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGHUP);
    return set;
}

void close_fd(int &fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

LoopResult stop_with_error(Controller &controller, int errno_value, const char *what) {
    LoopResult result;
    result.reason = LoopResult::Reason::Error;
    result.error = hal::Status::from_errno(errno_value);
    spdlog::error("{}: {}", what, hal::to_string(result.error));
    controller.shutdown();
    return result;
}

} // namespace

hal::Status block_exit_signals() {
    const sigset_t set = exit_signals();
    const int error = pthread_sigmask(SIG_BLOCK, &set, nullptr);
    return error == 0 ? hal::Status::success() : hal::Status::from_errno(error);
}

EventLoop::~EventLoop() {
    close_fd(timer_fd_);
    close_fd(signal_fd_);
}

hal::Status EventLoop::open(std::uint32_t control_hz) {
    close_fd(timer_fd_);
    close_fd(signal_fd_);
    if (control_hz == 0) {
        return hal::Status::from_errno(EINVAL);
    }
    const sigset_t set = exit_signals();
    signal_fd_ = ::signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC);
    if (signal_fd_ < 0) {
        return hal::Status::from_errno(errno);
    }
    timer_fd_ = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (timer_fd_ < 0) {
        const int error = errno;
        close_fd(signal_fd_);
        return hal::Status::from_errno(error);
    }
    const long period_ns = 1000000000L / static_cast<long>(control_hz);
    itimerspec spec{};
    spec.it_interval.tv_sec = period_ns / 1000000000L;
    spec.it_interval.tv_nsec = period_ns % 1000000000L;
    spec.it_value = spec.it_interval;
    if (::timerfd_settime(timer_fd_, 0, &spec, nullptr) != 0) {
        const int error = errno;
        close_fd(timer_fd_);
        close_fd(signal_fd_);
        return hal::Status::from_errno(error);
    }
    return hal::Status::success();
}

LoopResult EventLoop::run(Controller &controller, UdpSocket &socket) {
    if (timer_fd_ < 0 || signal_fd_ < 0 || socket.fd() < 0) {
        return stop_with_error(controller, EBADF, "event loop not set up");
    }
    enum { kSignal, kSocket, kTimer, kCount };
    pollfd fds[kCount] = {};
    fds[kSignal].fd = signal_fd_;
    fds[kSocket].fd = socket.fd();
    fds[kTimer].fd = timer_fd_;
    for (pollfd &p : fds) {
        p.events = POLLIN;
    }

    // One byte more than the largest message, so an oversized datagram cut to
    // the buffer size can't pass the length check.
    std::uint8_t buffer[protocol::kMaxMessageSize + 1];

    for (;;) {
        if (::poll(fds, kCount, -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return stop_with_error(controller, errno, "poll");
        }
        for (const pollfd &p : fds) {
            if ((p.revents & (POLLERR | POLLNVAL)) != 0 && (p.revents & POLLIN) == 0) {
                return stop_with_error(controller, EIO, "poll: fd error");
            }
        }

        // 1. Exit signals: safe state, then out.
        if ((fds[kSignal].revents & POLLIN) != 0) {
            signalfd_siginfo info{};
            const ssize_t n = ::read(signal_fd_, &info, sizeof info);
            if (n == static_cast<ssize_t>(sizeof info)) {
                spdlog::info("signal {} ({}): stopping", static_cast<int>(info.ssi_signo),
                             strsignal(static_cast<int>(info.ssi_signo)));
                controller.shutdown();
                LoopResult result;
                result.reason = LoopResult::Reason::Signal;
                result.signal = static_cast<int>(info.ssi_signo);
                return result;
            }
            if (n < 0 && errno != EAGAIN && errno != EINTR) {
                return stop_with_error(controller, errno, "signalfd read");
            }
        }

        // 2. Datagrams, before the tick.
        if ((fds[kSocket].revents & POLLIN) != 0) {
            for (int i = 0; i < kMaxDatagramsPerWake; ++i) {
                std::size_t length = 0;
                protocol::Endpoint from;
                hal::Status error;
                const UdpSocket::Receive r =
                    socket.receive(buffer, sizeof buffer, length, from, error);
                if (r == UdpSocket::Receive::Empty) {
                    break;
                }
                if (r == UdpSocket::Receive::Error) {
                    spdlog::debug("receive: {}", hal::to_string(error));
                    break;
                }
                // A longer datagram was cut to the buffer size, which is no
                // valid message size, so the length check still drops it.
                controller.on_datagram(from, buffer,
                                       length < sizeof buffer ? length : sizeof buffer);
            }
        }

        // 3. Control tick.
        if ((fds[kTimer].revents & POLLIN) != 0) {
            std::uint64_t expirations = 0;
            const ssize_t n = ::read(timer_fd_, &expirations, sizeof expirations);
            if (n == static_cast<ssize_t>(sizeof expirations)) {
                if (expirations > 1) {
                    missed_ticks_ += expirations - 1;
                    spdlog::debug("control tick late: {} ticks merged",
                                  static_cast<unsigned>(expirations));
                }
                controller.on_tick();
            } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
                return stop_with_error(controller, errno, "timerfd read");
            }
        }
    }
}

std::uint64_t EventLoop::missed_ticks() const {
    return missed_ticks_;
}

} // namespace drive::app
