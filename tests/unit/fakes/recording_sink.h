#pragma once

// RecordingSink: a PacketSink for unit tests. It decodes and keeps every
// packet the controller sends, with where it went.

#include "app/packet_sink.h"
#include "protocol/codec.h"
#include "protocol/endpoint.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace drive::fakes {

class RecordingSink final : public app::PacketSink {
  public:
    // One packet sent. decoded is false if it didn't decode as a valid
    // message; then msg is default.
    struct Sent {
        protocol::Endpoint to;
        protocol::Message msg;
        bool decoded = false;
    };

    void send_to(const protocol::Endpoint &to, const std::uint8_t *data, std::size_t size) override;

    std::vector<Sent> sent;
};

} // namespace drive::fakes
