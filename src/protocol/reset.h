#pragma once

// The RESET message payload (docs/protocol.md, "RESET").

#include <cstdint>

namespace drive::protocol {

struct Reset {
    std::uint16_t latch_id = 0; // must match the controller's current latch_id
};

} // namespace drive::protocol
