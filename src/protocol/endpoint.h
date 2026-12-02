#pragma once

// A UDP sender or receiver, as plain numbers so the protocol code stays free
// of socket headers.

#include <cstdint>

namespace drive::protocol {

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

} // namespace drive::protocol
