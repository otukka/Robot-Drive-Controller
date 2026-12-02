#include "error_injector.h"

namespace drive::fakes {

void ErrorInjector::fail_next(int errno_value, int count) {
    errno_ = errno_value;
    remaining_ = count;
}

void ErrorInjector::fail_always(int errno_value) {
    errno_ = errno_value;
    remaining_ = kForever;
}

void ErrorInjector::clear() {
    errno_ = 0;
    remaining_ = 0;
}

hal::Status ErrorInjector::take() {
    if (remaining_ == 0) {
        return hal::Status::success();
    }
    if (remaining_ != kForever) {
        --remaining_;
    }
    return hal::Status::from_errno(errno_);
}

} // namespace drive::fakes
