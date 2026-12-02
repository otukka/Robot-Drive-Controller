# Safety: the lockout of the safe state and the command watchdog (pure code).
target_sources(drive_core PRIVATE
    command_watchdog.cpp
    lockout.cpp)
