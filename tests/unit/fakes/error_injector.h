#pragma once

// Error injection shared by the fakes: fail the next N calls, or every call
// until cleared, with a given errno.

#include "hal/status.h"

namespace drive::fakes {

class ErrorInjector {
  public:
    // Fails the next `count` calls with errno_value. Replaces any earlier
    // injection.
    void fail_next(int errno_value, int count = 1) {
        errno_ = errno_value;
        remaining_ = count;
    }
    // Fails every call with errno_value until clear().
    void fail_always(int errno_value) {
        errno_ = errno_value;
        remaining_ = kForever;
    }
    void clear() {
        errno_ = 0;
        remaining_ = 0;
    }

    // Called once per operation: the injected error, or success. Uses up one
    // of the `fail_next` failures.
    hal::Status take() {
        if (remaining_ == 0) {
            return hal::Status::success();
        }
        if (remaining_ != kForever) {
            --remaining_;
        }
        return hal::Status::from_errno(errno_);
    }

  private:
    static constexpr int kForever = -1;
    int errno_ = 0;
    int remaining_ = 0;
};

} // namespace drive::fakes
