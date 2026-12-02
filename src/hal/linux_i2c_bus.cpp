#include "hal/linux_i2c_bus.h"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace drive::hal {

namespace {

Status transfer(int fd, i2c_msg *msgs, unsigned count) {
    i2c_rdwr_ioctl_data request{};
    request.msgs = msgs;
    request.nmsgs = count;
    // On success the ioctl returns the number of messages transferred.
    const int rc = ::ioctl(fd, I2C_RDWR, &request);
    if (rc < 0) {
        return Status::from_errno(errno);
    }
    if (static_cast<unsigned>(rc) != count) {
        return Status::from_errno(EIO);
    }
    return Status::success();
}

} // namespace

LinuxI2cBus::~LinuxI2cBus() {
    close();
}

Status LinuxI2cBus::open(const char *device) {
    close();
    if (device == nullptr) {
        return Status::from_errno(EINVAL);
    }
    const int fd = ::open(device, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        return Status::from_errno(errno);
    }
    fd_ = fd;
    return Status::success();
}

void LinuxI2cBus::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

Status LinuxI2cBus::write_register(std::uint8_t address, std::uint8_t reg, const std::uint8_t *data,
                                   std::size_t size) {
    const Status args = check_i2c_write_args(address, data, size);
    if (!args.is_ok()) {
        return args;
    }
    if (fd_ < 0) {
        return Status::from_errno(EBADF);
    }

    std::uint8_t buf[1 + kMaxI2cTransferSize];
    buf[0] = reg;
    if (size > 0) {
        std::memcpy(buf + 1, data, size);
    }

    i2c_msg msg{};
    msg.addr = address;
    msg.flags = 0;
    msg.len = static_cast<__u16>(1 + size);
    msg.buf = buf;
    return transfer(fd_, &msg, 1);
}

Status LinuxI2cBus::read_register(std::uint8_t address, std::uint8_t reg, std::uint8_t *out,
                                  std::size_t size) {
    const Status args = check_i2c_read_args(address, out, size);
    if (!args.is_ok()) {
        return args;
    }
    if (fd_ < 0) {
        return Status::from_errno(EBADF);
    }

    std::uint8_t reg_buf = reg;
    i2c_msg msgs[2]{};
    msgs[0].addr = address;
    msgs[0].flags = 0;
    msgs[0].len = 1;
    msgs[0].buf = &reg_buf;
    msgs[1].addr = address;
    msgs[1].flags = I2C_M_RD;
    msgs[1].len = static_cast<__u16>(size);
    msgs[1].buf = out;
    return transfer(fd_, msgs, 2);
}

bool LinuxI2cBus::is_open() const {
    return fd_ >= 0;
}

} // namespace drive::hal
