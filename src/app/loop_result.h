#pragma once

// Why the event loop returned (event_loop.h).

#include "hal/status.h"

namespace drive::app {

struct LoopResult {
    enum class Reason {
        Signal, // an exit signal arrived
        Error,  // the io_context, the socket or the timer failed
    };
    Reason reason = Reason::Error;
    int signal = 0;    // with Signal: its number
    hal::Status error; // with Error: what failed
};

} // namespace drive::app
