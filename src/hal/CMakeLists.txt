# HAL interfaces and their Linux implementations.
target_sources(drive_core PRIVATE
    linux_i2c_bus.cpp
    monotonic_clock.cpp
    status.cpp
    sysfs_pwm.cpp
    text.cpp)
