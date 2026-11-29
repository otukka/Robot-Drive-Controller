// Protocol receive rules: seq ordering with wraparound, one sender per session,
// session timeout.

#include "protocol/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace drive::protocol;

namespace {

constexpr std::uint32_t kTimeout = 300;
constexpr Endpoint kPc{0xc0a80064, 40000}; // 192.168.0.100:40000
constexpr Endpoint kOtherPort{0xc0a80064, 40001};
constexpr Endpoint kOtherPc{0xc0a80065, 40000};

} // namespace

TEST_CASE("seq_newer in serial-number order") {
    CHECK(seq_newer(1, 0));
    CHECK(seq_newer(100, 1));
    CHECK(seq_newer(32767, 0));
    CHECK_FALSE(seq_newer(32768, 0)); // exactly half way: not newer
    CHECK_FALSE(seq_newer(0, 0));     // duplicate
    CHECK_FALSE(seq_newer(0, 1));     // older
    CHECK_FALSE(seq_newer(65535, 0)); // one behind, across the wrap

    // Across the wrap.
    CHECK(seq_newer(0, 65535));
    CHECK(seq_newer(5, 65530));
    CHECK(seq_newer(32766, 65535));
    CHECK_FALSE(seq_newer(65530, 5));
}

TEST_CASE("the first packet starts a session") {
    Session s(kTimeout);
    CHECK_FALSE(s.has_peer());
    CHECK_FALSE(s.active(0));

    CHECK(s.on_packet(kPc, 1234, 1000) == SessionVerdict::NewSession);
    CHECK(s.has_peer());
    CHECK(s.peer() == kPc);
    CHECK(s.last_seq() == 1234);
    CHECK(s.active(1000));
}

TEST_CASE("newer seqs are accepted, duplicates and older ones dropped") {
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 10, 0) == SessionVerdict::NewSession);

    CHECK(s.on_packet(kPc, 11, 10) == SessionVerdict::Accepted);
    CHECK(s.on_packet(kPc, 11, 20) == SessionVerdict::OutOfOrder); // duplicate
    CHECK(s.on_packet(kPc, 9, 30) == SessionVerdict::OutOfOrder);  // older
    CHECK(s.last_seq() == 11);

    // A gap (lost packets) is fine.
    CHECK(s.on_packet(kPc, 20, 40) == SessionVerdict::Accepted);
    CHECK(s.on_packet(kPc, 15, 50) == SessionVerdict::OutOfOrder); // late arrival
    CHECK(s.last_seq() == 20);
}

TEST_CASE("seq wraparound within a session") {
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 65534, 0) == SessionVerdict::NewSession);
    CHECK(s.on_packet(kPc, 65535, 10) == SessionVerdict::Accepted);
    CHECK(s.on_packet(kPc, 0, 20) == SessionVerdict::Accepted);
    CHECK(s.on_packet(kPc, 1, 30) == SessionVerdict::Accepted);
    CHECK(s.on_packet(kPc, 65535, 40) == SessionVerdict::OutOfOrder);
    CHECK(s.last_seq() == 1);
}

TEST_CASE("a seq half the space ahead is dropped") {
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 0, 0) == SessionVerdict::NewSession);
    CHECK(s.on_packet(kPc, 32768, 10) == SessionVerdict::OutOfOrder);
    CHECK(s.on_packet(kPc, 32767, 20) == SessionVerdict::Accepted);
}

TEST_CASE("other senders are dropped while a session is active") {
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 1, 0) == SessionVerdict::NewSession);

    CHECK(s.on_packet(kOtherPc, 100, 10) == SessionVerdict::OtherSender);
    CHECK(s.on_packet(kOtherPort, 100, 20) == SessionVerdict::OtherSender);
    CHECK(s.peer() == kPc);
    CHECK(s.last_seq() == 1);

    // Dropped packets don't extend the session: it still ends 300 ms after
    // the last accepted packet at t=0.
    CHECK(s.on_packet(kOtherPc, 101, kTimeout - 1) == SessionVerdict::OtherSender);
    CHECK(s.on_packet(kOtherPc, 102, kTimeout) == SessionVerdict::NewSession);
    CHECK(s.peer() == kOtherPc);
    CHECK(s.last_seq() == 102);

    // Now the first PC is the other sender.
    CHECK(s.on_packet(kPc, 2, kTimeout + 10) == SessionVerdict::OtherSender);
}

TEST_CASE("the session ends exactly at the timeout") {
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 1, 1000) == SessionVerdict::NewSession);
    CHECK(s.active(1000 + kTimeout - 1));
    CHECK_FALSE(s.active(1000 + kTimeout));

    // Accepted packets extend it.
    REQUIRE(s.on_packet(kPc, 2, 1200) == SessionVerdict::Accepted);
    CHECK(s.active(1200 + kTimeout - 1));
    CHECK_FALSE(s.active(1200 + kTimeout));

    // The peer stays known after the session ends, for feedback.
    CHECK(s.has_peer());
    CHECK(s.peer() == kPc);
}

TEST_CASE("a restarted client resyncs after the timeout") {
    // Same address and port, seq back at 0: dropped until the old session
    // has timed out, then accepted as a new session.
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 5000, 0) == SessionVerdict::NewSession);
    CHECK(s.on_packet(kPc, 0, 100) == SessionVerdict::OutOfOrder);
    CHECK(s.on_packet(kPc, 1, 200) == SessionVerdict::OutOfOrder);
    CHECK(s.on_packet(kPc, 2, kTimeout) == SessionVerdict::NewSession);
    CHECK(s.last_seq() == 2);
    CHECK(s.on_packet(kPc, 3, kTimeout + 50) == SessionVerdict::Accepted);
}

TEST_CASE("session timing survives a wrapped clock") {
    Session s(kTimeout);
    const std::uint32_t t0 = 0xffffff80; // 128 ms before the wrap
    REQUIRE(s.on_packet(kPc, 1, t0) == SessionVerdict::NewSession);
    const std::uint32_t later = t0 + 200; // wraps past zero
    CHECK(later < t0);
    CHECK(s.active(later));
    CHECK(s.on_packet(kPc, 2, later) == SessionVerdict::Accepted);
    CHECK(s.on_packet(kOtherPc, 1, later + 10) == SessionVerdict::OtherSender);
    CHECK_FALSE(s.active(later + kTimeout));
}

TEST_CASE("reset forgets the peer") {
    Session s(kTimeout);
    REQUIRE(s.on_packet(kPc, 9, 0) == SessionVerdict::NewSession);
    s.reset();
    CHECK_FALSE(s.has_peer());
    CHECK_FALSE(s.active(1));
    CHECK(s.on_packet(kOtherPc, 0, 1) == SessionVerdict::NewSession);
}

TEST_CASE("is_accepted") {
    CHECK(is_accepted(SessionVerdict::Accepted));
    CHECK(is_accepted(SessionVerdict::NewSession));
    CHECK_FALSE(is_accepted(SessionVerdict::OutOfOrder));
    CHECK_FALSE(is_accepted(SessionVerdict::OtherSender));
}
