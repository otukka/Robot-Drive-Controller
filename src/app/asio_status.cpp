#include "app/asio_status.h"

#include <asio/error.hpp>

#include <cerrno>

namespace drive::app {

hal::Status to_status(const std::error_code &error) {
    if (!error) {
        return hal::Status::success();
    }
    // Asio reports system errors in its own category, not std::system_category().
    const std::error_category &category = error.category();
    if (category == asio::error::get_system_category() || category == std::system_category() ||
        category == std::generic_category()) {
        return hal::Status::from_errno(error.value());
    }
    return hal::Status::from_errno(EIO);
}

} // namespace drive::app
