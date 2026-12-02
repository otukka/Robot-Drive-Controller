# YAML config file reader (on rapidyaml) and the drive controller's settings.
target_sources(drive_core PRIVATE
    config_file.cpp
    drive_config.cpp
    error_list.cpp
    yaml_error_scope.cpp)
target_link_libraries(drive_core PRIVATE ryml)
