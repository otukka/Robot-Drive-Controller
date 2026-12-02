# Ackermann kinematics: vehicle command to steering angle and rear wheel speeds.
target_sources(drive_core PRIVATE
    ackermann.cpp
    ackermann_output.cpp)
