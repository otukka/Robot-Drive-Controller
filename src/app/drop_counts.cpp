#include "app/drop_counts.h"

namespace drive::app {

std::uint32_t DropCounts::total() const {
    return not_allowed + too_short + bad_magic + bad_version + unknown_type + wrong_direction +
           bad_length + other_sender + out_of_order;
}

} // namespace drive::app
