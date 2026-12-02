#pragma once

// One protocol message: header fields and payload.

#include "protocol/drive.h"
#include "protocol/feedback.h"
#include "protocol/msg_type.h"
#include "protocol/pong.h"
#include "protocol/reset.h"

#include <cstdint>

namespace drive::protocol {

// A decoded message, or one to encode. Only the payload that matches `type` is
// used; the others are ignored by encode() and left default by decode().
struct Message {
    MsgType type = MsgType::Stop;
    std::uint16_t seq = 0;
    Drive drive;
    Reset reset;
    Feedback feedback;
    Pong pong;
};

} // namespace drive::protocol
