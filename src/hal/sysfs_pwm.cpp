#include "hal/sysfs_pwm.h"

#include "hal/text.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include <fcntl.h>
#include <unistd.h>

namespace drive::hal {

namespace {

constexpr std::size_t kPathSize = 256;

// Formats a path into out. False if it doesn't fit.
template <typename... Args>
bool make_path(char (&out)[kPathSize], const char *format, Args... args) {
    const int n = std::snprintf(out, kPathSize, format, args...);
    return n > 0 && static_cast<std::size_t>(n) < kPathSize;
}

void close_fd(int &fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

// Writes value as a sysfs line ("123\n") to the start of the file.
Status write_value(int fd, std::uint32_t value) {
    if (fd < 0) {
        return Status::from_errno(EBADF);
    }
    char buf[12];
    const std::size_t n = format_u32_line(value, buf, sizeof buf);
    const ssize_t written = ::pwrite(fd, buf, n, 0);
    if (written < 0) {
        return Status::from_errno(errno);
    }
    if (static_cast<std::size_t>(written) != n) {
        return Status::from_errno(EIO);
    }
    return Status::success();
}

Status write_file(const char *path, std::uint32_t value) {
    const int fd = ::open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return Status::from_errno(errno);
    }
    const Status status = write_value(fd, value);
    ::close(fd);
    return status;
}

Status read_file(const char *path, std::uint32_t &value) {
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return Status::from_errno(errno);
    }
    char buf[16];
    const ssize_t n = ::read(fd, buf, sizeof buf - 1);
    const int read_errno = errno;
    ::close(fd);
    if (n < 0) {
        return Status::from_errno(read_errno);
    }
    buf[n] = '\0';
    if (!parse_u32(buf, value)) {
        return Status::from_errno(EIO);
    }
    return Status::success();
}

Status open_attr(const char *dir, const char *name, int &fd) {
    char path[kPathSize];
    if (!make_path(path, "%s/%s", dir, name)) {
        return Status::from_errno(ENAMETOOLONG);
    }
    fd = ::open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return Status::from_errno(errno);
    }
    return Status::success();
}

} // namespace

SysfsPwm::SysfsPwm(const char *root) {
    if (root == nullptr) {
        root = kSysfsPwmRoot;
    }
    const std::size_t len = std::strlen(root);
    root_ok_ = len < kMaxRootSize;
    if (root_ok_) {
        std::memcpy(root_, root, len + 1);
    }
}

SysfsPwm::~SysfsPwm() {
    close();
}

Status SysfsPwm::open(unsigned chip, unsigned channel) {
    close();
    if (!root_ok_) {
        return Status::from_errno(ENAMETOOLONG);
    }

    char path[kPathSize];
    if (!make_path(path, "%s/pwmchip%u/npwm", root_, chip)) {
        return Status::from_errno(ENAMETOOLONG);
    }
    std::uint32_t npwm = 0;
    const Status npwm_status = read_file(path, npwm);
    if (!npwm_status.is_ok()) {
        return npwm_status;
    }
    if (channel >= npwm) {
        return Status::from_errno(EINVAL);
    }

    char dir[kPathSize];
    if (!make_path(dir, "%s/pwmchip%u/pwm%u", root_, chip, channel)) {
        return Status::from_errno(ENAMETOOLONG);
    }
    if (::access(dir, F_OK) != 0) {
        if (errno != ENOENT) {
            return Status::from_errno(errno);
        }
        if (!make_path(path, "%s/pwmchip%u/export", root_, chip)) {
            return Status::from_errno(ENAMETOOLONG);
        }
        // EBUSY: exported in the meantime, which is fine.
        const Status exported = write_file(path, channel);
        if (!exported.is_ok() && exported.error() != EBUSY) {
            return exported;
        }
    }

    // The kernel creates the attributes before the export write returns.
    Status status = open_attr(dir, "period", period_fd_);
    if (status.is_ok()) {
        status = open_attr(dir, "duty_cycle", duty_fd_);
    }
    if (status.is_ok()) {
        status = open_attr(dir, "enable", enable_fd_);
    }
    if (!status.is_ok()) {
        close();
    }
    return status;
}

void SysfsPwm::close() {
    close_fd(period_fd_);
    close_fd(duty_fd_);
    close_fd(enable_fd_);
}

Status SysfsPwm::set_period_ns(std::uint32_t period_ns) {
    return write_value(period_fd_, period_ns);
}

Status SysfsPwm::set_duty_ns(std::uint32_t duty_ns) {
    return write_value(duty_fd_, duty_ns);
}

Status SysfsPwm::set_enabled(bool enabled) {
    return write_value(enable_fd_, enabled ? 1u : 0u);
}

bool SysfsPwm::is_open() const {
    return enable_fd_ >= 0;
}

} // namespace drive::hal
