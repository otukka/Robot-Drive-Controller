# drive_core: everything except main(), so unit tests can link the same code.
add_library(drive_core STATIC
    app/version.cpp
    protocol/codec.cpp
    protocol/session.cpp)
target_include_directories(drive_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(drive_core PRIVATE drive_warnings)

add_executable(drive-controller app/main.cpp)
target_link_libraries(drive-controller PRIVATE drive_core drive_warnings)

if(DRIVE_STATIC_LIBSTDCXX)
    target_link_options(drive-controller PRIVATE -static-libstdc++)
endif()

# Keep the unstripped binary for addr2line, and write a stripped copy next to
# it for deployment (scripts/deploy.sh ships the stripped one).
if(CMAKE_STRIP AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_custom_command(TARGET drive-controller POST_BUILD
        COMMAND ${CMAKE_STRIP} --strip-all -o $<TARGET_FILE:drive-controller>.stripped
                $<TARGET_FILE:drive-controller>
        COMMENT "Stripping drive-controller"
        VERBATIM)
endif()
