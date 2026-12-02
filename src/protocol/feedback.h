#pragma once

// The FEEDBACK message payload (docs/protocol.md, "FEEDBACK").

#include "protocol/status_flags.h"

#include <cstdint>

namespace drive::protocol {

// FEEDBACK payload. Encoder totals and wheel speeds are positive when the
// wheel rolls forward.
struct Feedback {
    std::uint32_t timestamp_ms = 0; // controller monotonic clock, wraps
    std::int32_t encoder_left = 0;  // encoder pulses, running total, wraps
    std::int32_t encoder_right = 0;
    std::int16_t speed_left_mm_s = 0; // measured
    std::int16_t speed_right_mm_s = 0;
    std::uint16_t supply_mv = 0; // motor driver register 0; 0 = no valid reading
    StatusFlags status;
    std::uint16_t latch_id = 0;    // changes on every latching event
    std::uint16_t last_rx_seq = 0; // seq of the last DRIVE or STOP accepted from the peer
};

} // namespace drive::protocol
