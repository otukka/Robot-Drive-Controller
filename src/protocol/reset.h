#pragma once

// The RESET message payload (docs/protocol.md, "RESET").

#include <cstdint>

namespace drive::protocol {

struct Reset {
    std::uint16_t lockout_id = 0; // must match the controller's current lockout_id
};

} // namespace drive::protocol
