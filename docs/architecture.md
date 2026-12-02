# Architecture

![System context](diagrams/context.svg)

![Containers](diagrams/container.svg)

The internals of the controller are in the
[component diagram](diagrams/component.svg), and how it runs is in
[controller.md](controller.md). Diagram sources and how to render
them: [diagrams.md](diagrams.md).

The Omega2S doesn't run a full ROS 2 stack. With a MIPS CPU and 128 MB of RAM it
is too small. ROS 2 runs on the PC, and the controller talks to it over the
network. Either link can be used: Wi-Fi (client or AP mode) or the eval board's
Ethernet port.

## Transport

The controller speaks a lightweight custom protocol. A bridge node on the PC
translates between that protocol and ROS 2 topics, so the controller has no ROS
dependencies. micro-ROS on the Omega2S is not an option.

The protocol runs over UDP, by default on port 5005. The spec is
[protocol.md](protocol.md), and [drivectl.md](drivectl.md) describes the
reference command-line client.

## Messages

**PC → controller:** `DRIVE` (speed in mm/s and steering angle in mrad, e.g.
from `cmd_vel` or `ackermann_msgs/AckermannDrive`), `STOP`, `PING`, `ESTOP`
and `RESET`.

**Controller → PC:** `FEEDBACK` (encoder totals, measured wheel speeds,
supply reading, status flags) and `PONG`. The PC computes odometry from the
encoder totals.

## Failsafe

The controller stops the motors and centres the steering when commands stop
arriving within a timeout (default 300 ms). This also covers a dropped Wi-Fi
link. See [protocol.md](protocol.md#command-timeout). A timeout, an ESTOP, a
hardware fault and every start lock the controller out in this safe state
until a client sends
a RESET ([protocol.md](protocol.md#lockout-and-reset)).
