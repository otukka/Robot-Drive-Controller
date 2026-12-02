#pragma once

// The network settings: UDP port, sender allowlist, command timeout,
// feedback rate.

#include <cstddef>
#include <cstdint>

namespace drive::config {

struct NetworkConfig {
    static constexpr std::size_t kMaxAllowlist = 8;

    std::uint16_t port = 5005;
    // Allowed sender addresses (IPv4, host byte order). Empty: any sender.
    std::uint32_t allowlist[kMaxAllowlist] = {};
    std::size_t allowlist_size = 0;
    // Command watchdog and session timeout.
    std::uint32_t command_timeout_ms = 300;
    // FEEDBACK packets per second to the peer.
    std::uint32_t feedback_hz = 20;
};

} // namespace drive::config
