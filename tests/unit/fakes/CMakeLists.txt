# Fakes of the HAL interfaces, for unit tests. Step 6's fake-HAL host build
# may link them too. Tests include them as "fakes/<name>.h", so the include
# directory is the parent, tests/unit/.
add_library(drive_fakes STATIC
    fake_i2c_bus.cpp
    fake_pwm.cpp)
target_include_directories(drive_fakes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(drive_fakes PUBLIC drive_core PRIVATE drive_warnings)
