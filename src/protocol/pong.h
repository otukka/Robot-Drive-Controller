#pragma once

// The PONG message payload (docs/protocol.md, "PONG").

#include "protocol/status_flags.h"

#include <cstdint>

namespace drive::protocol {

struct Pong {
    std::uint16_t ping_seq = 0;     // seq of the PING this answers
    std::uint32_t timestamp_ms = 0; // controller monotonic clock, as in FEEDBACK
    StatusFlags status;             // as in FEEDBACK
    std::uint16_t lockout_id = 0;   // as in FEEDBACK
};

} // namespace drive::protocol
