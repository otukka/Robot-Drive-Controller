#pragma once

// Receive-side rules of the drive protocol (docs/protocol.md, "Sessions and
// sequence numbers"): one sender at a time, and only packets with a newer seq
// than the last accepted one. Only DRIVE and STOP go through these rules (see
// is_session_command()); PING, ESTOP and RESET bypass them. Pure code; the
// caller supplies the sender and the time.

#include <cstdint>

namespace drive::protocol {

// A UDP sender, as plain numbers so this stays free of socket headers.
struct Endpoint {
    std::uint32_t address = 0; // IPv4, host byte order
    std::uint16_t port = 0;    // host byte order
};

constexpr bool operator==(const Endpoint &a, const Endpoint &b) {
    return a.address == b.address && a.port == b.port;
}

constexpr bool operator!=(const Endpoint &a, const Endpoint &b) {
    return !(a == b);
}

// True if seq comes after last in 16-bit serial-number order: the forward
// distance (seq - last) mod 65536 is 1..32767. A duplicate, an older seq, and
// a seq exactly 32768 away are not newer.
constexpr bool seq_newer(std::uint16_t seq, std::uint16_t last) {
    const auto distance = static_cast<std::uint16_t>(seq - last);
    return distance != 0 && distance < 0x8000;
}

enum class SessionVerdict {
    Accepted,    // newer seq from the session's sender
    NewSession,  // accepted, and it started a new session
    OutOfOrder,  // dropped: same sender, seq not newer than the last accepted
    OtherSender, // dropped: a different sender while a session is active
};

constexpr bool is_accepted(SessionVerdict verdict) {
    return verdict == SessionVerdict::Accepted || verdict == SessionVerdict::NewSession;
}

// Tracks the current sender and its last accepted seq.
//
// A session starts with the first valid DRIVE or STOP and belongs to that
// sender (address and port). It stays active while packets keep being
// accepted, and ends `timeout_ms` after the last accepted one. Then the next
// valid one from any sender starts a new session, whatever its seq. Dropped
// packets don't extend a session.
class Session {
  public:
    explicit Session(std::uint32_t timeout_ms);

    // Applies the rules to one decoded, valid DRIVE or STOP and records it if
    // it is accepted. Times are monotonic ms and may wrap.
    SessionVerdict on_packet(const Endpoint &from, std::uint16_t seq, std::uint32_t now_ms);

    // True while a session is active at now_ms.
    bool active(std::uint32_t now_ms) const;

    // The sender of the current or last session: where FEEDBACK goes. Only
    // meaningful when has_peer() is true. Stays set after a session ends.
    bool has_peer() const {
        return has_peer_;
    }
    const Endpoint &peer() const {
        return peer_;
    }

    // Seq of the last accepted packet (FEEDBACK's last_rx_seq).
    std::uint16_t last_seq() const {
        return last_seq_;
    }

    // Forgets the peer and seq, as at startup.
    void reset();

  private:
    std::uint32_t timeout_ms_;
    bool has_peer_ = false;
    Endpoint peer_;
    std::uint16_t last_seq_ = 0;
    std::uint32_t last_accept_ms_ = 0;
};

} // namespace drive::protocol
