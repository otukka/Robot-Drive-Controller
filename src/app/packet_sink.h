#pragma once

// Where the controller's packets go: the UDP socket (udp_socket.h), or a fake
// that records them in unit tests.

#include "protocol/session.h"

#include <cstddef>
#include <cstdint>

namespace drive::app {

class PacketSink {
  public:
    virtual ~PacketSink() = default;
    // Sends one datagram. A failure is the sink's to count; the controller
    // doesn't retry.
    virtual void send_to(const protocol::Endpoint &to, const std::uint8_t *data,
                         std::size_t size) = 0;
};

} // namespace drive::app
