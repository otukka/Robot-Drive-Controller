# hal-probe: read-only I²C check tool. Not shipped (docs/hal.md).
add_executable(hal-probe hal_probe.cpp)
target_link_libraries(hal-probe PRIVATE drive_core drive_warnings)
drive_board_binary(hal-probe)
