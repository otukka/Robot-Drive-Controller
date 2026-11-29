#pragma once

// Wire format of the UDP drive protocol: message types, status flags, encode
// and decode. The spec is docs/protocol.md. Pure code: no sockets, no
// allocation, no exceptions.

#include <cstddef>
#include <cstdint>

namespace drive::protocol {

constexpr std::uint8_t kMagic0 = 'R';
constexpr std::uint8_t kMagic1 = 'D';
constexpr std::uint8_t kVersion = 1;
constexpr std::uint16_t kDefaultPort = 5005;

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

// Status flags, one bit each. The low byte holds the latch reasons: while any
// of them is set, the controller is latched in the safe state and ignores
// DRIVE until a RESET clears them. The high byte holds state flags. Bits not
// listed here are reserved: sent as 0, ignored by receivers.
enum class StatusFlag : std::uint16_t {
    // Latch reasons. Each stays set until a RESET clears it.
    Timeout = 1u << 0,          // the command watchdog expired while driving
    NoMotorPower = 1u << 1,     // supply voltage fell below the configured threshold
    MotorDriverError = 1u << 2, // an I²C transfer to the motor driver failed
    ServoError = 1u << 3,       // a steering PWM write failed
    Estop = 1u << 4,            // an ESTOP was received
    Startup = 1u << 5,          // the controller has started (or restarted)
    // State.
    SafeState = 1u << 8, // motors stopped and steering centred, for any reason
    Limited = 1u << 9,   // the current command was clamped to a speed or steering limit
};

constexpr std::uint16_t kLatchReasons = 0x003F;
// All flags this version defines.
constexpr std::uint16_t kKnownStatusFlags = 0x033F;

// A set of status flags. Keeps unknown bits as they are, so a decoded value
// re-encodes to the same bytes.
class StatusFlags {
  public:
    constexpr StatusFlags() = default;
    constexpr explicit StatusFlags(std::uint16_t bits) : bits_(bits) {
    }

    constexpr bool has(StatusFlag flag) const {
        return (bits_ & static_cast<std::uint16_t>(flag)) != 0;
    }
    constexpr void set(StatusFlag flag, bool on = true) {
        if (on) {
            bits_ = static_cast<std::uint16_t>(bits_ | static_cast<std::uint16_t>(flag));
        } else {
            clear(flag);
        }
    }
    constexpr void clear(StatusFlag flag) {
        bits_ = static_cast<std::uint16_t>(bits_ & ~static_cast<std::uint16_t>(flag));
    }
    constexpr std::uint16_t bits() const {
        return bits_;
    }
    // True if any latch reason is set.
    constexpr bool latched() const {
        return (bits_ & kLatchReasons) != 0;
    }

  private:
    std::uint16_t bits_ = 0;
};

// DRIVE payload. Positive speed is forward, positive steering is left
// (counter-clockwise seen from above), as in ROS REP 103.
struct Drive {
    std::int16_t speed_mm_s = 0;
    std::int16_t steering_mrad = 0;
};

// RESET payload.
struct Reset {
    std::uint16_t latch_id = 0; // must match the controller's current latch_id
};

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

// PONG payload.
struct Pong {
    std::uint16_t ping_seq = 0;     // seq of the PING this answers
    std::uint32_t timestamp_ms = 0; // controller monotonic clock, as in FEEDBACK
    StatusFlags status;             // as in FEEDBACK
    std::uint16_t latch_id = 0;     // as in FEEDBACK
};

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
Message make_reset(std::uint16_t seq, std::uint16_t latch_id);
Message make_feedback(std::uint16_t seq, const Feedback &feedback);
Message make_pong(std::uint16_t seq, const Pong &pong);

} // namespace drive::protocol
