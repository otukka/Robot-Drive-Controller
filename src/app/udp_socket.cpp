#include "app/udp_socket.h"

#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace drive::app {

UdpSocket::~UdpSocket() {
    close();
}

hal::Status UdpSocket::open(std::uint16_t port, std::uint32_t address) {
    close();
    const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return hal::Status::from_errno(errno);
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(address);
    if (::bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) != 0) {
        const int error = errno;
        ::close(fd);
        return hal::Status::from_errno(error);
    }
    fd_ = fd;
    return hal::Status::success();
}

void UdpSocket::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

std::uint16_t UdpSocket::local_port() const {
    sockaddr_in addr{};
    socklen_t len = sizeof addr;
    if (fd_ < 0 || ::getsockname(fd_, reinterpret_cast<sockaddr *>(&addr), &len) != 0) {
        return 0;
    }
    return ntohs(addr.sin_port);
}

UdpSocket::Receive UdpSocket::receive(std::uint8_t *buffer, std::size_t size, std::size_t &length,
                                      protocol::Endpoint &from, hal::Status &error) {
    sockaddr_in addr{};
    socklen_t len = sizeof addr;
    // MSG_TRUNC: return the real length of a datagram longer than buffer.
    const ssize_t n =
        ::recvfrom(fd_, buffer, size, MSG_TRUNC, reinterpret_cast<sockaddr *>(&addr), &len);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return Receive::Empty;
        }
        // An ICMP error from an earlier send can show up here; it isn't fatal.
        error = hal::Status::from_errno(errno);
        return Receive::Error;
    }
    length = static_cast<std::size_t>(n);
    from.address = ntohl(addr.sin_addr.s_addr);
    from.port = ntohs(addr.sin_port);
    return Receive::Datagram;
}

void UdpSocket::send_to(const protocol::Endpoint &to, const std::uint8_t *data, std::size_t size) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(to.port);
    addr.sin_addr.s_addr = htonl(to.address);
    const ssize_t n = ::sendto(fd_, data, size, MSG_DONTWAIT,
                               reinterpret_cast<const sockaddr *>(&addr), sizeof addr);
    if (n != static_cast<ssize_t>(size)) {
        ++send_failures_;
        last_send_error_ = hal::Status::from_errno(n < 0 ? errno : EMSGSIZE);
    }
}

int UdpSocket::fd() const {
    return fd_;
}

std::uint32_t UdpSocket::send_failures() const {
    return send_failures_;
}

hal::Status UdpSocket::last_send_error() const {
    return last_send_error_;
}

} // namespace drive::app
