# Fakes of the HAL interfaces, for unit tests. (drive-controller-fake doesn't
# use them: it has its own simulated hardware in src/app/hardware_fake.cpp.)
# Tests include them as "fakes/<name>.h", so the include directory is the
# parent, tests/unit/.
add_library(drive_fakes STATIC
    error_injector.cpp
    fail_one_register.cpp
    fake_clock.cpp
    fake_i2c_bus.cpp
    fake_pwm.cpp
    recording_sink.cpp)
target_include_directories(drive_fakes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(drive_fakes PUBLIC drive_core PRIVATE drive_warnings)
