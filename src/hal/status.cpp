#include "hal/status.h"

#include <cerrno>
#include <cstring>

namespace drive::hal {

static_assert(EIO == 5, "Status::kFallbackErrno assumes EIO is 5");

const char *to_string(Status status) {
    if (status.is_ok()) {
        return "ok";
    }
    return std::strerror(status.error());
}

} // namespace drive::hal
