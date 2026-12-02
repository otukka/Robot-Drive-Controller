#pragma once

// The controller's UDP socket (an Asio socket): bound to one port on all IPv4
// addresses, non-blocking. Replies go to the address and port a packet came
// from.

#include "app/packet_sink.h"
#include "hal/status.h"
#include "protocol/session.h"

#include <asio/io_context.hpp>
#include <asio/ip/udp.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace drive::app {

class UdpSocket final : public PacketSink {
  public:
    // The socket belongs to io, which must outlive it.
    explicit UdpSocket(asio::io_context &io);
    ~UdpSocket() override;
    UdpSocket(const UdpSocket &) = delete;
    UdpSocket &operator=(const UdpSocket &) = delete;

    // Binds to port on `address` (IPv4, host byte order; 0 is every
    // address). Port 0 picks a free port; local_port() tells which. Fails
    // with EADDRINUSE if another process has the port, such as a second
    // controller.
    hal::Status open(std::uint16_t port, std::uint32_t address = 0);
    void close();
    // The file descriptor, or -1 when closed.
    int fd();
    std::uint16_t local_port() const;

    // Calls handler(std::error_code) on the io_context's thread once a
    // datagram is waiting, without reading it. Pending waits end with
    // asio::error::operation_aborted on close().
    template <typename Handler> void async_wait_readable(Handler &&handler) {
        socket_.async_wait(asio::ip::udp::socket::wait_read, std::forward<Handler>(handler));
    }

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
    std::uint32_t send_failures() const;
    hal::Status last_send_error() const;

  private:
    asio::ip::udp::socket socket_;
    std::uint32_t send_failures_ = 0;
    hal::Status last_send_error_;
};

} // namespace drive::app
