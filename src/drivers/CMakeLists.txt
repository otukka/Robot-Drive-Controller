# Device drivers: the Hiwonder motor driver (I2C) and the steering servo (PWM).
# They reach the hardware only through the HAL interfaces.
target_sources(drive_core PRIVATE
    motor_driver.cpp
    steering_driver.cpp)
