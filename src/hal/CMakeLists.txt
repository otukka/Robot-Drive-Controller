# HAL interfaces and their Linux implementations.
target_sources(drive_core PRIVATE
    clock.cpp
    linux_i2c_bus.cpp
    status.cpp
    sysfs_pwm.cpp
    text.cpp)
