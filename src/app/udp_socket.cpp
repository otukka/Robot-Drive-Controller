#include "app/udp_socket.h"

#include "app/asio_status.h"

#include <asio/buffer.hpp>
#include <asio/error.hpp>

#include <cerrno>
#include <sys/socket.h>

namespace drive::app {

namespace {

asio::ip::udp::endpoint to_asio(const protocol::Endpoint &endpoint) {
    return asio::ip::udp::endpoint(asio::ip::address_v4(endpoint.address), endpoint.port);
}

} // namespace

UdpSocket::UdpSocket(asio::io_context &io) : socket_(io) {
}

UdpSocket::~UdpSocket() {
    close();
}

hal::Status UdpSocket::open(std::uint16_t port, std::uint32_t address) {
    close();
    std::error_code error;
    socket_.open(asio::ip::udp::v4(), error);
    if (!error) {
        socket_.bind(to_asio(protocol::Endpoint{address, port}), error);
    }
    if (!error) {
        socket_.non_blocking(true, error);
    }
    if (error) {
        close();
    }
    return to_status(error);
}

void UdpSocket::close() {
    std::error_code ignored;
    socket_.close(ignored);
}

int UdpSocket::fd() {
    return socket_.is_open() ? socket_.native_handle() : -1;
}

std::uint16_t UdpSocket::local_port() const {
    std::error_code error;
    const asio::ip::udp::endpoint local = socket_.local_endpoint(error);
    return error ? 0 : local.port();
}

UdpSocket::Receive UdpSocket::receive(std::uint8_t *buffer, std::size_t size, std::size_t &length,
                                      protocol::Endpoint &from, hal::Status &error) {
    asio::ip::udp::endpoint sender;
    std::error_code ec;
    // MSG_TRUNC: return the real length of a datagram longer than buffer.
    const std::size_t n = socket_.receive_from(asio::buffer(buffer, size), sender, MSG_TRUNC, ec);
    if (ec == asio::error::would_block || ec == asio::error::try_again ||
        ec == asio::error::interrupted) {
        return Receive::Empty;
    }
    if (ec) {
        // An ICMP error from an earlier send can show up here; it isn't fatal.
        error = to_status(ec);
        return Receive::Error;
    }
    length = n;
    from.address = sender.address().to_v4().to_uint();
    from.port = sender.port();
    return Receive::Datagram;
}

void UdpSocket::send_to(const protocol::Endpoint &to, const std::uint8_t *data, std::size_t size) {
    std::error_code ec;
    const std::size_t n = socket_.send_to(asio::buffer(data, size), to_asio(to), 0, ec);
    if (ec || n != size) {
        ++send_failures_;
        last_send_error_ = ec ? to_status(ec) : hal::Status::from_errno(EMSGSIZE);
    }
}

std::uint32_t UdpSocket::send_failures() const {
    return send_failures_;
}

hal::Status UdpSocket::last_send_error() const {
    return last_send_error_;
}

} // namespace drive::app
