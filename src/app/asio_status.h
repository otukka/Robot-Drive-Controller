#pragma once

// Asio reports errors as std::error_code; the rest of the controller uses
// hal::Status (an errno value).

#include "hal/status.h"

#include <system_error>

namespace drive::app {

// Success for no error, the errno value for a system error, EIO for any
// other category (Asio's own "misc" and "netdb" errors).
hal::Status to_status(const std::error_code &error);

} // namespace drive::app
