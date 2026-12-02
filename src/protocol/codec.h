#pragma once

// Wire format of the UDP drive protocol: message types, status flags, encode
// and decode. The spec is docs/protocol.md. Pure code: no sockets, no
// allocation, no exceptions.

#include "protocol/message.h"
#include "protocol/msg_type.h"
#include "protocol/status_flags.h"

#include <cstddef>
#include <cstdint>

namespace drive::protocol {

constexpr std::uint8_t kMagic0 = 'R';
constexpr std::uint8_t kMagic1 = 'D';
constexpr std::uint8_t kVersion = 1;
constexpr std::uint16_t kDefaultPort = 5005;

enum class DecodeStatus {
    Ok,
    TooShort,    // shorter than the header
    BadMagic,    // first two bytes aren't "RD"
    BadVersion,  // version isn't kVersion
    UnknownType, // message type not defined in this version
    BadLength,   // length doesn't match the message type
};

const char *to_string(DecodeStatus status);
const char *to_string(MsgType type); // "UNKNOWN" for undefined values

// Writes msg to out. Returns the number of bytes written, or 0 if out_size is
// too small or msg.type is not a defined type.
std::size_t encode(const Message &msg, std::uint8_t *out, std::size_t out_size);

// Parses one datagram. On Ok, out holds the message; otherwise out is left
// unchanged. Checks run in the order of the DecodeStatus values, and the
// first failing check is returned.
DecodeStatus decode(const std::uint8_t *data, std::size_t size, Message &out);

// Builders for the common cases.
Message make_drive(std::uint16_t seq, std::int16_t speed_mm_s, std::int16_t steering_mrad);
Message make_stop(std::uint16_t seq);
Message make_ping(std::uint16_t seq);
Message make_estop(std::uint16_t seq);
Message make_reset(std::uint16_t seq, std::uint16_t lockout_id);
Message make_feedback(std::uint16_t seq, const Feedback &feedback);
Message make_pong(std::uint16_t seq, const Pong &pong);

} // namespace drive::protocol
