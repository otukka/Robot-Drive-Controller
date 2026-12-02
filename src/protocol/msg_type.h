#pragma once

// Message types of the drive protocol and the size of each message
// (docs/protocol.md, "Message types").

#include <cstddef>
#include <cstdint>

namespace drive::protocol {

constexpr std::size_t kHeaderSize = 6;
constexpr std::size_t kDriveSize = kHeaderSize + 4;
constexpr std::size_t kStopSize = kHeaderSize;
constexpr std::size_t kPingSize = kHeaderSize;
constexpr std::size_t kEstopSize = kHeaderSize;
constexpr std::size_t kResetSize = kHeaderSize + 2;
constexpr std::size_t kFeedbackSize = kHeaderSize + 24;
constexpr std::size_t kPongSize = kHeaderSize + 10;
// Largest message. A receive buffer of this size holds any valid packet.
constexpr std::size_t kMaxMessageSize = kFeedbackSize;

// Message types. PC → controller types have the top bit clear, controller →
// PC types have it set.
enum class MsgType : std::uint8_t {
    Drive = 0x01,
    Stop = 0x02,
    Ping = 0x03,
    Estop = 0x04,
    Reset = 0x05,
    Feedback = 0x81,
    Pong = 0x82,
};

// True for the types the PC sends to the controller.
constexpr bool is_pc_to_controller(MsgType type) {
    return type == MsgType::Drive || type == MsgType::Stop || type == MsgType::Ping ||
           type == MsgType::Estop || type == MsgType::Reset;
}

// True for the types that go through the session and seq rules (DRIVE and
// STOP). PING, ESTOP and RESET are accepted from any allowed sender.
constexpr bool is_session_command(MsgType type) {
    return type == MsgType::Drive || type == MsgType::Stop;
}

// Size of a whole message of this type, header included. 0 for an unknown
// type.
constexpr std::size_t message_size(MsgType type) {
    switch (type) {
    case MsgType::Drive:
        return kDriveSize;
    case MsgType::Stop:
        return kStopSize;
    case MsgType::Ping:
        return kPingSize;
    case MsgType::Estop:
        return kEstopSize;
    case MsgType::Reset:
        return kResetSize;
    case MsgType::Feedback:
        return kFeedbackSize;
    case MsgType::Pong:
        return kPongSize;
    }
    return 0;
}

} // namespace drive::protocol
