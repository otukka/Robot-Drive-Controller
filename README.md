# Robot-Drive-Controller

Drive controller for a Hiwonder Ackermann steering robot chassis, running on an
Onion Omega2S embedded Linux board.

The controller receives speed and steering commands from a ROS 2 PC over Wi-Fi
or Ethernet. It turns them into signals for the chassis' drive motor driver and
steering servo, and sends wheel encoder feedback and status back to the PC.

## Documentation

- [Hardware](docs/hardware.md): chassis and controller board specs
- [Architecture](docs/architecture.md): system overview, PC link, failsafe
- [Protocol](docs/protocol.md): UDP wire format and rules, the spec for the
  ROS 2 bridge
- [drivectl](docs/drivectl.md): command-line client for driving and testing
  without ROS
- [Wiring](docs/wiring.md): pin assignments and power
- [HAL](docs/hal.md): I²C, PWM and clock interfaces, their Linux
  implementations, the test fakes and the `hal-probe` tool
- [Motor driver](docs/motor-driver.md): Hiwonder I²C register map and
  timeout behaviour
- [Drivers](docs/drivers.md): the motor driver and steering servo drivers,
  their settings and error handling
- [Dev bed](docs/dev-bed.md): SSH, Saleae setup and channel map, hardware
  safety rule
- [Getting started](docs/getting-started.md): build, deploy, run
- [Controller](docs/controller.md): how the program runs: start-up, the
  control tick, faults and the lockout, exit, the fake-hardware build
- [Board setup](docs/board-setup.md): packages the controller needs on the
  Omega2S, and what is installed
- [Configuration](docs/configuration.md): the config file, its format and
  every key
- [Control](docs/control.md): Ackermann kinematics, unit conversion and
  limits
- [Diagrams](docs/diagrams.md): C4 architecture diagrams and how to render
  them

## License

See [LICENSE](LICENSE).
