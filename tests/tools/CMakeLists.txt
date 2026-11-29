# Python tests for tools/ (stdlib unittest). Skipped if there is no Python 3.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
    message(WARNING "Python 3 not found: skipping the tools/ tests")
    return()
endif()

# -B: don't write __pycache__ into the source tree.
add_test(NAME drivectl_unittest
    COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR} -v)
