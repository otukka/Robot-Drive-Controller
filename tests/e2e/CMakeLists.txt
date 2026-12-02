# Host end-to-end test: drive-controller-fake (the controller on simulated
# hardware) driven over real UDP on loopback by tools/drivectl.py, and its
# command-line options.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
    message(WARNING "Python 3 not found: skipping the end-to-end test")
    return()
endif()

add_test(NAME e2e_fake_hal
    COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR} -v)
set_tests_properties(e2e_fake_hal PROPERTIES
    ENVIRONMENT "DRIVE_CONTROLLER_FAKE=$<TARGET_FILE:drive-controller-fake>"
    TIMEOUT 120)
