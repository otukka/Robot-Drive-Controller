#pragma once

// The controller's UDP socket: bound to one port on all IPv4 addresses,
// non-blocking. Replies go to the address and port a packet came from.

#include "app/packet_sink.h"
#include "hal/status.h"
#include "protocol/session.h"

#include <cstddef>
#include <cstdint>

namespace drive::app {

class UdpSocket final : public PacketSink {
  public:
    UdpSocket() = default;
    ~UdpSocket() override;
    UdpSocket(const UdpSocket &) = delete;
    UdpSocket &operator=(const UdpSocket &) = delete;

    // Binds to port on `address` (IPv4, host byte order; 0 is every
    // address). Port 0 picks a free port; local_port() tells which. Fails
    // with EADDRINUSE if another process has the port, such as a second
    // controller.
    hal::Status open(std::uint16_t port, std::uint32_t address = 0);
    void close();
    int fd() const {
        return fd_;
    }
    std::uint16_t local_port() const;

    enum class Receive {
        Datagram, // one datagram read
        Empty,    // nothing waiting
        Error,    // see `error`
    };
    // Reads one waiting datagram into buffer. `length` is its full length,
    // which may exceed size: then only size bytes were kept, and the length
    // check drops it.
    Receive receive(std::uint8_t *buffer, std::size_t size, std::size_t &length,
                    protocol::Endpoint &from, hal::Status &error);

    // PacketSink. A failed send is counted, not retried.
    void send_to(const protocol::Endpoint &to, const std::uint8_t *data, std::size_t size) override;
    std::uint32_t send_failures() const {
        return send_failures_;
    }
    hal::Status last_send_error() const {
        return last_send_error_;
    }

  private:
    int fd_ = -1;
    std::uint32_t send_failures_ = 0;
    hal::Status last_send_error_;
};

} // namespace drive::app
