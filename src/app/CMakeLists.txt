# The controller (logic, event loop, UDP socket) goes into
# drive_core, so the unit tests can link it. The executables add main(), which
# parses the options with cxxopts, and their hardware: hardware_linux.cpp for
# the board, hardware_fake.cpp for a PC without hardware.
target_sources(drive_core PRIVATE
    asio_status.cpp
    controller.cpp
    drop_counts.cpp
    event_loop.cpp
    udp_socket.cpp
    version.cpp)
# Logging is spdlog's default logger, which main() points at stderr. The event
# loop and the socket are built on Asio, whose types are in their headers.
target_link_libraries(drive_core PUBLIC spdlog::spdlog asio)

add_executable(drive-controller main.cpp hardware_linux.cpp)
target_link_libraries(drive-controller PRIVATE drive_core drive_warnings cxxopts::cxxopts)
drive_board_binary(drive-controller)

# The same controller on simulated hardware, for the host end-to-end test and
# for trying clients (drivectl, teleop) without a board. Not shipped.
if(DRIVE_FAKE_HAL)
    add_executable(drive-controller-fake main.cpp hardware_fake.cpp sim_motor_board.cpp sim_pwm.cpp)
    target_link_libraries(drive-controller-fake PRIVATE drive_core drive_warnings
                                                  cxxopts::cxxopts)
endif()
