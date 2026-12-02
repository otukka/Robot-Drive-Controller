include(FetchContent)

# Catch2 v3, pinned by tag and hash. Host builds only.
set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
    URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(Catch2)

add_subdirectory(fakes)

add_executable(unit_tests
    test_app_controller.cpp
    test_app_event_loop.cpp
    test_app_options.cpp
    test_config_drive.cpp
    test_config_file.cpp
    test_control_ackermann.cpp
    test_drivers_motor.cpp
    test_drivers_servo.cpp
    test_hal_fakes.cpp
    test_hal_linux.cpp
    test_hal_text.cpp
    test_protocol_codec.cpp
    test_protocol_session.cpp
    test_safety.cpp
    test_version.cpp)
target_link_libraries(unit_tests
    PRIVATE drive_core drive_fakes Catch2::Catch2WithMain drive_warnings)
target_include_directories(unit_tests PRIVATE ${CMAKE_BINARY_DIR}/generated)
# The shipped default config, which a test checks against the built-in defaults.
target_compile_definitions(unit_tests
    PRIVATE DRIVE_DEFAULT_CONF="${PROJECT_SOURCE_DIR}/packaging/drive-controller.yaml")

# Register each TEST_CASE as its own CTest test.
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
catch_discover_tests(unit_tests)
