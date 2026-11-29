# Version info goes into drive_core, so the tests can check it.
target_sources(drive_core PRIVATE version.cpp)

add_executable(drive-controller main.cpp)
target_link_libraries(drive-controller PRIVATE drive_core drive_warnings)
drive_board_binary(drive-controller)
