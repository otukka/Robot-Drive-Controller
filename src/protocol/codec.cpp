#include "protocol/codec.h"

namespace drive::protocol {

namespace {

// Little-endian field access. Byte by byte, so it works at any alignment and
// on any host byte order.

void put_u16(std::uint8_t *p, std::uint16_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}

void put_u32(std::uint8_t *p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
    p[2] = static_cast<std::uint8_t>(v >> 16);
    p[3] = static_cast<std::uint8_t>(v >> 24);
}

void put_i16(std::uint8_t *p, std::int16_t v) {
    put_u16(p, static_cast<std::uint16_t>(v));
}

void put_i32(std::uint8_t *p, std::int32_t v) {
    put_u32(p, static_cast<std::uint32_t>(v));
}

std::uint16_t get_u16(const std::uint8_t *p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t get_u32(const std::uint8_t *p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::int16_t get_i16(const std::uint8_t *p) {
    return static_cast<std::int16_t>(get_u16(p));
}

std::int32_t get_i32(const std::uint8_t *p) {
    return static_cast<std::int32_t>(get_u32(p));
}

bool is_defined_type(std::uint8_t raw) {
    return message_size(static_cast<MsgType>(raw)) != 0;
}

// Payload offsets, from the start of the message.
constexpr std::size_t kPayload = kHeaderSize;

} // namespace

const char *to_string(DecodeStatus status) {
    switch (status) {
    case DecodeStatus::Ok:
        return "ok";
    case DecodeStatus::TooShort:
        return "too short";
    case DecodeStatus::BadMagic:
        return "bad magic";
    case DecodeStatus::BadVersion:
        return "bad version";
    case DecodeStatus::UnknownType:
        return "unknown type";
    case DecodeStatus::BadLength:
        return "bad length";
    }
    return "?";
}

const char *to_string(MsgType type) {
    switch (type) {
    case MsgType::Drive:
        return "DRIVE";
    case MsgType::Stop:
        return "STOP";
    case MsgType::Ping:
        return "PING";
    case MsgType::Estop:
        return "ESTOP";
    case MsgType::Reset:
        return "RESET";
    case MsgType::Feedback:
        return "FEEDBACK";
    case MsgType::Pong:
        return "PONG";
    }
    return "UNKNOWN";
}

std::size_t encode(const Message &msg, std::uint8_t *out, std::size_t out_size) {
    const std::size_t size = message_size(msg.type);
    if (size == 0 || out == nullptr || out_size < size) {
        return 0;
    }

    out[0] = kMagic0;
    out[1] = kMagic1;
    out[2] = kVersion;
    out[3] = static_cast<std::uint8_t>(msg.type);
    put_u16(out + 4, msg.seq);

    std::uint8_t *p = out + kPayload;
    switch (msg.type) {
    case MsgType::Drive:
        put_i16(p + 0, msg.drive.speed_mm_s);
        put_i16(p + 2, msg.drive.steering_mrad);
        break;
    case MsgType::Stop:
    case MsgType::Ping:
    case MsgType::Estop:
        break;
    case MsgType::Reset:
        put_u16(p + 0, msg.reset.lockout_id);
        break;
    case MsgType::Feedback: {
        const Feedback &f = msg.feedback;
        put_u32(p + 0, f.timestamp_ms);
        put_i32(p + 4, f.encoder_left);
        put_i32(p + 8, f.encoder_right);
        put_i16(p + 12, f.speed_left_mm_s);
        put_i16(p + 14, f.speed_right_mm_s);
        put_u16(p + 16, f.supply_mv);
        put_u16(p + 18, f.status.bits());
        put_u16(p + 20, f.lockout_id);
        put_u16(p + 22, f.last_rx_seq);
        break;
    }
    case MsgType::Pong:
        put_u16(p + 0, msg.pong.ping_seq);
        put_u32(p + 2, msg.pong.timestamp_ms);
        put_u16(p + 6, msg.pong.status.bits());
        put_u16(p + 8, msg.pong.lockout_id);
        break;
    }
    return size;
}

DecodeStatus decode(const std::uint8_t *data, std::size_t size, Message &out) {
    if (data == nullptr || size < kHeaderSize) {
        return DecodeStatus::TooShort;
    }
    if (data[0] != kMagic0 || data[1] != kMagic1) {
        return DecodeStatus::BadMagic;
    }
    if (data[2] != kVersion) {
        return DecodeStatus::BadVersion;
    }
    if (!is_defined_type(data[3])) {
        return DecodeStatus::UnknownType;
    }

    Message msg;
    msg.type = static_cast<MsgType>(data[3]);
    if (size != message_size(msg.type)) {
        return DecodeStatus::BadLength;
    }
    msg.seq = get_u16(data + 4);

    const std::uint8_t *p = data + kPayload;
    switch (msg.type) {
    case MsgType::Drive:
        msg.drive.speed_mm_s = get_i16(p + 0);
        msg.drive.steering_mrad = get_i16(p + 2);
        break;
    case MsgType::Stop:
    case MsgType::Ping:
    case MsgType::Estop:
        break;
    case MsgType::Reset:
        msg.reset.lockout_id = get_u16(p + 0);
        break;
    case MsgType::Feedback: {
        Feedback &f = msg.feedback;
        f.timestamp_ms = get_u32(p + 0);
        f.encoder_left = get_i32(p + 4);
        f.encoder_right = get_i32(p + 8);
        f.speed_left_mm_s = get_i16(p + 12);
        f.speed_right_mm_s = get_i16(p + 14);
        f.supply_mv = get_u16(p + 16);
        f.status = StatusFlags(get_u16(p + 18));
        f.lockout_id = get_u16(p + 20);
        f.last_rx_seq = get_u16(p + 22);
        break;
    }
    case MsgType::Pong:
        msg.pong.ping_seq = get_u16(p + 0);
        msg.pong.timestamp_ms = get_u32(p + 2);
        msg.pong.status = StatusFlags(get_u16(p + 6));
        msg.pong.lockout_id = get_u16(p + 8);
        break;
    }

    out = msg;
    return DecodeStatus::Ok;
}

Message make_drive(std::uint16_t seq, std::int16_t speed_mm_s, std::int16_t steering_mrad) {
    Message msg;
    msg.type = MsgType::Drive;
    msg.seq = seq;
    msg.drive.speed_mm_s = speed_mm_s;
    msg.drive.steering_mrad = steering_mrad;
    return msg;
}

Message make_stop(std::uint16_t seq) {
    Message msg;
    msg.type = MsgType::Stop;
    msg.seq = seq;
    return msg;
}

Message make_ping(std::uint16_t seq) {
    Message msg;
    msg.type = MsgType::Ping;
    msg.seq = seq;
    return msg;
}

Message make_estop(std::uint16_t seq) {
    Message msg;
    msg.type = MsgType::Estop;
    msg.seq = seq;
    return msg;
}

Message make_reset(std::uint16_t seq, std::uint16_t lockout_id) {
    Message msg;
    msg.type = MsgType::Reset;
    msg.seq = seq;
    msg.reset.lockout_id = lockout_id;
    return msg;
}

Message make_feedback(std::uint16_t seq, const Feedback &feedback) {
    Message msg;
    msg.type = MsgType::Feedback;
    msg.seq = seq;
    msg.feedback = feedback;
    return msg;
}

Message make_pong(std::uint16_t seq, const Pong &pong) {
    Message msg;
    msg.type = MsgType::Pong;
    msg.seq = seq;
    msg.pong = pong;
    return msg;
}

} // namespace drive::protocol
