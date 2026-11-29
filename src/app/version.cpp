#include "app/version.h"

#include "version_info.h"

namespace drive {

const char *version() {
    return DRIVE_VERSION;
}

const char *git_describe() {
    return DRIVE_GIT_DESCRIBE;
}

} // namespace drive
