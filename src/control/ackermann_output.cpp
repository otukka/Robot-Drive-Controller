#include "control/ackermann_output.h"

namespace drive::control {

bool AckermannOutput::limited() const {
    return speed_clamped || steering_clamped || wheels_scaled;
}

} // namespace drive::control
