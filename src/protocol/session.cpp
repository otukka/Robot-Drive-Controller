#include "protocol/session.h"

namespace drive::protocol {

Session::Session(std::uint32_t timeout_ms) : timeout_ms_(timeout_ms) {
}

bool Session::active(std::uint32_t now_ms) const {
    // Unsigned subtraction handles a wrapped clock.
    return has_peer_ && static_cast<std::uint32_t>(now_ms - last_accept_ms_) < timeout_ms_;
}

SessionVerdict Session::on_packet(const Endpoint &from, std::uint16_t seq, std::uint32_t now_ms) {
    SessionVerdict verdict = SessionVerdict::Accepted;
    if (!active(now_ms)) {
        verdict = SessionVerdict::NewSession;
    } else if (from != peer_) {
        return SessionVerdict::OtherSender;
    } else if (!seq_newer(seq, last_seq_)) {
        return SessionVerdict::OutOfOrder;
    }

    has_peer_ = true;
    peer_ = from;
    last_seq_ = seq;
    last_accept_ms_ = now_ms;
    return verdict;
}

void Session::reset() {
    has_peer_ = false;
    peer_ = Endpoint{};
    last_seq_ = 0;
    last_accept_ms_ = 0;
}

bool Session::has_peer() const {
    return has_peer_;
}

const Endpoint &Session::peer() const {
    return peer_;
}

std::uint16_t Session::last_seq() const {
    return last_seq_;
}

} // namespace drive::protocol
