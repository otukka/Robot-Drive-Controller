# drive_core: everything except main(), so unit tests can link the same code.
# Each subdirectory adds its own sources to it; app/ and debug/ also define
# the executables.
add_library(drive_core STATIC)
target_include_directories(drive_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(drive_core PRIVATE drive_warnings)

# Board settings for an executable: static libstdc++ if enabled, and a
# stripped copy next to the unstripped binary (kept for addr2line).
# scripts/deploy.sh ships the stripped controller.
function(drive_board_binary target)
    if(DRIVE_STATIC_LIBSTDCXX)
        target_link_options(${target} PRIVATE -static-libstdc++)
    endif()
    if(CMAKE_STRIP AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_STRIP} --strip-all -o $<TARGET_FILE:${target}>.stripped
                    $<TARGET_FILE:${target}>
            COMMENT "Stripping ${target}"
            VERBATIM)
    endif()
endfunction()

add_subdirectory(hal)
add_subdirectory(protocol)
add_subdirectory(drivers)
add_subdirectory(control)
add_subdirectory(config)
add_subdirectory(safety)
add_subdirectory(app)

# Debug tools: built next to the controller, but not part of a release.
if(DRIVE_BUILD_DEBUG_TOOLS)
    add_subdirectory(debug)
endif()
