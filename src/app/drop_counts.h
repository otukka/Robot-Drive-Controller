#pragma once

// Counts of datagrams the controller dropped, by reason.

#include <cstdint>

namespace drive::app {

// Dropped datagrams by reason, in the order docs/protocol.md checks them.
struct DropCounts {
    std::uint32_t not_allowed = 0;     // sender not in the allowlist
    std::uint32_t too_short = 0;       // shorter than the header
    std::uint32_t bad_magic = 0;       // not "RD"
    std::uint32_t bad_version = 0;     // not version 1
    std::uint32_t unknown_type = 0;    // type not defined
    std::uint32_t wrong_direction = 0; // a controller → PC type (FEEDBACK, PONG)
    std::uint32_t bad_length = 0;      // size doesn't match the type
    std::uint32_t other_sender = 0;    // DRIVE or STOP from a non-peer during a session
    std::uint32_t out_of_order = 0;    // DRIVE or STOP with a seq not newer than the last

    std::uint32_t total() const {
        return not_allowed + too_short + bad_magic + bad_version + unknown_type + wrong_direction +
               bad_length + other_sender + out_of_order;
    }
};

} // namespace drive::app
