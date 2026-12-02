// Protocol codec: round trips, golden bytes from docs/protocol.md, malformed
// and truncated packets.

#include "protocol/codec.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using namespace drive::protocol;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes encode_to_bytes(const Message &msg) {
    std::array<std::uint8_t, kMaxMessageSize> buf{};
    const std::size_t n = encode(msg, buf.data(), buf.size());
    return Bytes(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n));
}

Message decode_ok(const Bytes &bytes) {
    Message msg;
    REQUIRE(decode(bytes.data(), bytes.size(), msg) == DecodeStatus::Ok);
    return msg;
}

DecodeStatus decode_status(const Bytes &bytes) {
    Message msg;
    return decode(bytes.data(), bytes.size(), msg);
}

Feedback example_feedback() {
    Feedback f;
    f.timestamp_ms = 123456;
    f.encoder_left = 1000;
    f.encoder_right = -1000;
    f.speed_left_mm_s = 498;
    f.speed_right_mm_s = 502;
    f.supply_mv = 4222;
    f.status.set(StatusFlag::Limited);
    f.lockout_id = 3;
    f.last_rx_seq = 258;
    return f;
}

Pong example_pong() {
    Pong p;
    p.ping_seq = 260;
    p.timestamp_ms = 123500;
    p.status.set(StatusFlag::Estop);
    p.status.set(StatusFlag::SafeState);
    p.lockout_id = 4;
    return p;
}

// The examples in docs/protocol.md, "Examples". Keep both in sync.
const Bytes kGoldenDrive = {0x52, 0x44, 0x01, 0x01, 0x02, 0x01, 0xf4, 0x01, 0x38, 0xff};
const Bytes kGoldenStop = {0x52, 0x44, 0x01, 0x02, 0x03, 0x01};
const Bytes kGoldenPing = {0x52, 0x44, 0x01, 0x03, 0x04, 0x01};
const Bytes kGoldenEstop = {0x52, 0x44, 0x01, 0x04, 0x05, 0x01};
const Bytes kGoldenReset = {0x52, 0x44, 0x01, 0x05, 0x06, 0x01, 0x04, 0x00};
const Bytes kGoldenFeedback = {0x52, 0x44, 0x01, 0x81, 0x07, 0x00, 0x40, 0xe2, 0x01, 0x00,
                               0xe8, 0x03, 0x00, 0x00, 0x18, 0xfc, 0xff, 0xff, 0xf2, 0x01,
                               0xf6, 0x01, 0x7e, 0x10, 0x00, 0x02, 0x03, 0x00, 0x02, 0x01};
const Bytes kGoldenPong = {0x52, 0x44, 0x01, 0x82, 0x08, 0x00, 0x04, 0x01,
                           0x6c, 0xe2, 0x01, 0x00, 0x10, 0x01, 0x04, 0x00};

const Bytes *const kAllGolden[] = {&kGoldenDrive, &kGoldenStop,     &kGoldenPing, &kGoldenEstop,
                                   &kGoldenReset, &kGoldenFeedback, &kGoldenPong};

} // namespace

TEST_CASE("message sizes") {
    CHECK(message_size(MsgType::Drive) == 10);
    CHECK(message_size(MsgType::Stop) == 6);
    CHECK(message_size(MsgType::Ping) == 6);
    CHECK(message_size(MsgType::Estop) == 6);
    CHECK(message_size(MsgType::Reset) == 8);
    CHECK(message_size(MsgType::Feedback) == 30);
    CHECK(message_size(MsgType::Pong) == 16);
    CHECK(message_size(static_cast<MsgType>(0x7f)) == 0);
    CHECK(kMaxMessageSize == 30);
}

TEST_CASE("direction of message types") {
    CHECK(is_pc_to_controller(MsgType::Drive));
    CHECK(is_pc_to_controller(MsgType::Stop));
    CHECK(is_pc_to_controller(MsgType::Ping));
    CHECK(is_pc_to_controller(MsgType::Estop));
    CHECK(is_pc_to_controller(MsgType::Reset));
    CHECK_FALSE(is_pc_to_controller(MsgType::Feedback));
    CHECK_FALSE(is_pc_to_controller(MsgType::Pong));
}

TEST_CASE("only DRIVE and STOP go through the session rules") {
    CHECK(is_session_command(MsgType::Drive));
    CHECK(is_session_command(MsgType::Stop));
    CHECK_FALSE(is_session_command(MsgType::Ping));
    CHECK_FALSE(is_session_command(MsgType::Estop));
    CHECK_FALSE(is_session_command(MsgType::Reset));
    CHECK_FALSE(is_session_command(MsgType::Feedback));
    CHECK_FALSE(is_session_command(MsgType::Pong));
}

TEST_CASE("golden bytes match docs/protocol.md") {
    CHECK(encode_to_bytes(make_drive(258, 500, -200)) == kGoldenDrive);
    CHECK(encode_to_bytes(make_stop(259)) == kGoldenStop);
    CHECK(encode_to_bytes(make_ping(260)) == kGoldenPing);
    CHECK(encode_to_bytes(make_estop(261)) == kGoldenEstop);
    CHECK(encode_to_bytes(make_reset(262, 4)) == kGoldenReset);
    CHECK(encode_to_bytes(make_feedback(7, example_feedback())) == kGoldenFeedback);
    CHECK(encode_to_bytes(make_pong(8, example_pong())) == kGoldenPong);
}

TEST_CASE("DRIVE round trip") {
    const auto [speed, steer] = GENERATE(table<std::int16_t, std::int16_t>({
        {0, 0},
        {500, -200},
        {-500, 200},
        {INT16_MAX, INT16_MIN},
        {INT16_MIN, INT16_MAX},
    }));
    const Message msg = decode_ok(encode_to_bytes(make_drive(0xbeef, speed, steer)));
    CHECK(msg.type == MsgType::Drive);
    CHECK(msg.seq == 0xbeef);
    CHECK(msg.drive.speed_mm_s == speed);
    CHECK(msg.drive.steering_mrad == steer);
}

TEST_CASE("STOP, PING and ESTOP round trip") {
    Message msg = decode_ok(encode_to_bytes(make_stop(0)));
    CHECK(msg.type == MsgType::Stop);
    CHECK(msg.seq == 0);

    msg = decode_ok(encode_to_bytes(make_ping(65535)));
    CHECK(msg.type == MsgType::Ping);
    CHECK(msg.seq == 65535);

    msg = decode_ok(encode_to_bytes(make_estop(0x1234)));
    CHECK(msg.type == MsgType::Estop);
    CHECK(msg.seq == 0x1234);
}

TEST_CASE("RESET round trip") {
    const std::uint16_t lockout_id = GENERATE(0, 1, 0x8000, 0xffff);
    const Message msg = decode_ok(encode_to_bytes(make_reset(77, lockout_id)));
    CHECK(msg.type == MsgType::Reset);
    CHECK(msg.seq == 77);
    CHECK(msg.reset.lockout_id == lockout_id);
}

TEST_CASE("FEEDBACK round trip") {
    Feedback f;
    f.timestamp_ms = 0xfffffffe;
    f.encoder_left = INT32_MIN;
    f.encoder_right = INT32_MAX;
    f.speed_left_mm_s = -1234;
    f.speed_right_mm_s = 1234;
    f.supply_mv = 65535;
    f.status = StatusFlags(0xffff); // reserved bits survive too
    f.lockout_id = 0xfffe;
    f.last_rx_seq = 0x8001;

    const Message msg = decode_ok(encode_to_bytes(make_feedback(42, f)));
    CHECK(msg.type == MsgType::Feedback);
    CHECK(msg.seq == 42);
    CHECK(msg.feedback.timestamp_ms == f.timestamp_ms);
    CHECK(msg.feedback.encoder_left == f.encoder_left);
    CHECK(msg.feedback.encoder_right == f.encoder_right);
    CHECK(msg.feedback.speed_left_mm_s == f.speed_left_mm_s);
    CHECK(msg.feedback.speed_right_mm_s == f.speed_right_mm_s);
    CHECK(msg.feedback.supply_mv == f.supply_mv);
    CHECK(msg.feedback.status.bits() == 0xffff);
    CHECK(msg.feedback.lockout_id == f.lockout_id);
    CHECK(msg.feedback.last_rx_seq == f.last_rx_seq);
}

TEST_CASE("PONG round trip") {
    Pong p;
    p.ping_seq = 0x1234;
    p.timestamp_ms = 0x89abcdef;
    p.status = StatusFlags(0x8001);
    p.lockout_id = 0xbeef;
    const Message msg = decode_ok(encode_to_bytes(make_pong(9, p)));
    CHECK(msg.type == MsgType::Pong);
    CHECK(msg.seq == 9);
    CHECK(msg.pong.ping_seq == 0x1234);
    CHECK(msg.pong.timestamp_ms == 0x89abcdef);
    CHECK(msg.pong.status.bits() == 0x8001);
    CHECK(msg.pong.lockout_id == 0xbeef);
}

TEST_CASE("decoding the golden bytes gives the example values") {
    const Message drive = decode_ok(kGoldenDrive);
    CHECK(drive.seq == 258);
    CHECK(drive.drive.speed_mm_s == 500);
    CHECK(drive.drive.steering_mrad == -200);

    const Message fb = decode_ok(kGoldenFeedback);
    const Feedback want = example_feedback();
    CHECK(fb.seq == 7);
    CHECK(fb.feedback.timestamp_ms == want.timestamp_ms);
    CHECK(fb.feedback.encoder_left == want.encoder_left);
    CHECK(fb.feedback.encoder_right == want.encoder_right);
    CHECK(fb.feedback.speed_left_mm_s == want.speed_left_mm_s);
    CHECK(fb.feedback.speed_right_mm_s == want.speed_right_mm_s);
    CHECK(fb.feedback.supply_mv == want.supply_mv);
    CHECK(fb.feedback.status.bits() == want.status.bits());
    CHECK(fb.feedback.lockout_id == want.lockout_id);
    CHECK(fb.feedback.last_rx_seq == want.last_rx_seq);

    const Message reset = decode_ok(kGoldenReset);
    CHECK(reset.seq == 262);
    CHECK(reset.reset.lockout_id == 4);

    const Message pong = decode_ok(kGoldenPong);
    CHECK(pong.pong.ping_seq == 260);
    CHECK(pong.pong.status.has(StatusFlag::Estop));
    CHECK(pong.pong.status.has(StatusFlag::SafeState));
    CHECK(pong.pong.status.locked_out());
    CHECK(pong.pong.lockout_id == 4);
}

TEST_CASE("encode refuses a short buffer or an unknown type") {
    std::array<std::uint8_t, kMaxMessageSize> buf{};
    CHECK(encode(make_drive(1, 2, 3), buf.data(), kDriveSize - 1) == 0);
    CHECK(encode(make_drive(1, 2, 3), buf.data(), kDriveSize) == kDriveSize);
    CHECK(encode(make_stop(1), nullptr, 0) == 0);

    Message bad = make_stop(1);
    bad.type = static_cast<MsgType>(0x00);
    CHECK(encode(bad, buf.data(), buf.size()) == 0);
}

TEST_CASE("truncated packets are rejected") {
    // Every prefix of every golden message is invalid.
    for (const Bytes *golden : kAllGolden) {
        for (std::size_t n = 0; n < golden->size(); ++n) {
            const Bytes prefix(golden->begin(), golden->begin() + static_cast<std::ptrdiff_t>(n));
            const DecodeStatus want =
                n < kHeaderSize ? DecodeStatus::TooShort : DecodeStatus::BadLength;
            CAPTURE(n, golden->size());
            CHECK(decode_status(prefix) == want);
        }
    }
    Message msg;
    CHECK(decode(nullptr, 10, msg) == DecodeStatus::TooShort);
}

TEST_CASE("packets with extra bytes are rejected") {
    Bytes longer = kGoldenDrive;
    longer.push_back(0x00);
    CHECK(decode_status(longer) == DecodeStatus::BadLength);

    // A STOP with a DRIVE-sized payload.
    Bytes stop = kGoldenDrive;
    stop[3] = static_cast<std::uint8_t>(MsgType::Stop);
    CHECK(decode_status(stop) == DecodeStatus::BadLength);

    // A RESET without its lockout_id, and an ESTOP with one.
    Bytes reset = kGoldenEstop;
    reset[3] = static_cast<std::uint8_t>(MsgType::Reset);
    CHECK(decode_status(reset) == DecodeStatus::BadLength);
    Bytes estop = kGoldenReset;
    estop[3] = static_cast<std::uint8_t>(MsgType::Estop);
    CHECK(decode_status(estop) == DecodeStatus::BadLength);
}

TEST_CASE("bad magic, version and type are rejected") {
    Bytes b = kGoldenDrive;
    b[0] = 'r';
    CHECK(decode_status(b) == DecodeStatus::BadMagic);

    b = kGoldenDrive;
    b[1] = 'X';
    CHECK(decode_status(b) == DecodeStatus::BadMagic);

    for (std::uint8_t version : {0, 2, 0xff}) {
        b = kGoldenDrive;
        b[2] = version;
        CHECK(decode_status(b) == DecodeStatus::BadVersion);
    }

    for (std::uint8_t type : {0x00, 0x06, 0x7f, 0x80, 0x83, 0xff}) {
        b = kGoldenDrive;
        b[3] = type;
        CAPTURE(type);
        CHECK(decode_status(b) == DecodeStatus::UnknownType);
    }
}

TEST_CASE("checks run in order: magic before version before type before length") {
    // All wrong at once: the first check wins.
    CHECK(decode_status({'X', 'X', 9, 0xee, 0, 0, 0}) == DecodeStatus::BadMagic);
    CHECK(decode_status({'R', 'D', 9, 0xee, 0, 0, 0}) == DecodeStatus::BadVersion);
    CHECK(decode_status({'R', 'D', 1, 0xee, 0, 0, 0}) == DecodeStatus::UnknownType);
    CHECK(decode_status({'R', 'D', 1, 0x01, 0, 0, 0}) == DecodeStatus::BadLength);
}

TEST_CASE("a failed decode leaves the output unchanged") {
    Message msg = make_drive(77, 11, 22);
    Bytes b = kGoldenDrive;
    b[2] = 2;
    REQUIRE(decode(b.data(), b.size(), msg) == DecodeStatus::BadVersion);
    CHECK(msg.type == MsgType::Drive);
    CHECK(msg.seq == 77);
    CHECK(msg.drive.speed_mm_s == 11);
    CHECK(msg.drive.steering_mrad == 22);
}

TEST_CASE("status flags") {
    StatusFlags s;
    CHECK(s.bits() == 0);
    CHECK_FALSE(s.locked_out());
    s.set(StatusFlag::Timeout);
    s.set(StatusFlag::SafeState);
    CHECK(s.has(StatusFlag::Timeout));
    CHECK(s.has(StatusFlag::SafeState));
    CHECK_FALSE(s.has(StatusFlag::NoMotorPower));
    CHECK(s.locked_out());
    CHECK(s.bits() == 0x0101);
    s.set(StatusFlag::Timeout, false);
    CHECK(s.bits() == 0x0100);
    CHECK_FALSE(s.locked_out()); // state flags aren't lockout reasons
    s.set(StatusFlag::Limited);
    CHECK_FALSE(s.locked_out());
    s.clear(StatusFlag::SafeState);
    s.clear(StatusFlag::Limited);
    CHECK(s.bits() == 0);

    // Every lockout reason locks out.
    for (StatusFlag reason :
         {StatusFlag::Timeout, StatusFlag::NoMotorPower, StatusFlag::MotorDriverError,
          StatusFlag::ServoError, StatusFlag::Estop, StatusFlag::Startup}) {
        StatusFlags one;
        one.set(reason);
        CHECK(one.locked_out());
    }

    // The documented bit positions.
    CHECK(static_cast<std::uint16_t>(StatusFlag::Timeout) == 0x0001);
    CHECK(static_cast<std::uint16_t>(StatusFlag::NoMotorPower) == 0x0002);
    CHECK(static_cast<std::uint16_t>(StatusFlag::MotorDriverError) == 0x0004);
    CHECK(static_cast<std::uint16_t>(StatusFlag::ServoError) == 0x0008);
    CHECK(static_cast<std::uint16_t>(StatusFlag::Estop) == 0x0010);
    CHECK(static_cast<std::uint16_t>(StatusFlag::Startup) == 0x0020);
    CHECK(static_cast<std::uint16_t>(StatusFlag::SafeState) == 0x0100);
    CHECK(static_cast<std::uint16_t>(StatusFlag::Limited) == 0x0200);
    CHECK(kLockoutReasons == 0x003f);
    CHECK(kKnownStatusFlags == 0x033f);
}

TEST_CASE("names") {
    CHECK(std::string(to_string(MsgType::Feedback)) == "FEEDBACK");
    CHECK(std::string(to_string(MsgType::Estop)) == "ESTOP");
    CHECK(std::string(to_string(MsgType::Reset)) == "RESET");
    CHECK(std::string(to_string(static_cast<MsgType>(0x55))) == "UNKNOWN");
    CHECK(std::string(to_string(DecodeStatus::BadLength)) == "bad length");
}
