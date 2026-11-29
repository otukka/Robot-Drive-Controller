#pragma once

// Result of a HAL call: success, or the errno value of the failure. HAL calls
// return this instead of throwing, so the control loop can handle errors on
// the hot path without exceptions.

namespace drive::hal {

class [[nodiscard]] Status {
  public:
    // Success.
    constexpr Status() = default;

    static constexpr Status success() {
        return Status();
    }
    // A failure with this errno value (EIO, ENXIO, EINVAL, ...). A value of 0
    // or less is stored as EIO, so a failure never reads as success.
    static constexpr Status from_errno(int errno_value) {
        return Status(errno_value > 0 ? errno_value : kFallbackErrno);
    }

    constexpr bool is_ok() const {
        return errno_ == 0;
    }
    // The errno value, or 0 on success.
    constexpr int error() const {
        return errno_;
    }

    constexpr bool operator==(const Status &other) const {
        return errno_ == other.errno_;
    }
    constexpr bool operator!=(const Status &other) const {
        return errno_ != other.errno_;
    }

  private:
    static constexpr int kFallbackErrno = 5; // EIO on Linux
    constexpr explicit Status(int errno_value) : errno_(errno_value) {
    }
    int errno_ = 0;
};

// "ok", or the strerror() text of the error.
const char *to_string(Status status);

} // namespace drive::hal
