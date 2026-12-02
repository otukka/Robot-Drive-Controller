# Controller

`drive-controller` is the program that runs on the Omega2S. It receives
commands over UDP ([protocol.md](protocol.md)), drives the motor driver and
the steering servo ([drivers.md](drivers.md)) through the Ackermann control
([control.md](control.md)), and sends feedback back. This page describes how
it runs: start-up, the control tick, the safe state, the lockout, exit, and the
fake-hardware build for testing without a board.

The code is in `src/app/` (controller, event loop, socket, `main.cpp`
with the options) and `src/safety/` (lockout, command watchdog).

## Running it

```sh
drive-controller [--config FILE] [--verbose]
drive-controller --version
```

| Option | Meaning |
|--------|---------|
| `-c`, `--config FILE` | Config file, default `/etc/drive-controller.yaml` |
| `-v`, `--verbose` | Also log drop counts and late control ticks |
| `--version` | Print the version and `git describe`, then exit |
| `-h`, `--help` | Print the usage, then exit |

The options are parsed with [cxxopts][cxxopts] (a header-only git submodule
in `external/cxxopts`, pinned to a release tag), built without `std::regex`
(`CXXOPTS_NO_REGEX`). An unknown option, a missing or empty value, or a
positional argument prints the reason and the usage and exits with status 2.

[cxxopts]: https://github.com/jarro2783/cxxopts

It runs in the foreground until it gets SIGINT, SIGTERM or SIGHUP, and logs
to stderr, one line per event, each starting with `drive-controller:`.
Logging uses [spdlog][spdlog] (a git submodule in `external/spdlog`, pinned
to a release tag, built as a static library with its bundled fmt). Events
and errors are logged at the `info` and `error` levels; `--verbose` lowers
the level to `debug`, which adds the detail lines.

[spdlog]: https://github.com/gabime/spdlog

Exit status:

| Status | When |
|--------|------|
| 0 | Stopped by a signal, after the safe state |
| 1 | Runtime error: UDP port in use, the event loop or its timer failing |
| 2 | Bad options, or a config file that is missing or has errors |

## Start-up

In this order:

1. Catch the exit signals, so a SIGTERM during start-up waits for the event
   loop and the safe state instead of killing the process half-way.
2. Load the config. A missing or bad file is fatal (status 2), and every
   problem is printed ([configuration.md](configuration.md#errors)). The
   built-in defaults aren't used in its place, because they may not fit the
   robot (servo pulses, motor signs). Nothing has been touched yet.
3. Bind the UDP port. If it is in use, for example by a controller that is
   already running, the program exits with status 1 before touching the
   hardware, so it can't re-centre the servo under the running one.
4. Open the I²C bus and the PWM channel. Opening changes no output. If one
   can't be opened, that is logged, and its calls fail with `EBADF` from
   then on. The controller keeps running, locked out with
   `MOTOR_DRIVER_ERROR` or `SERVO_ERROR`, and the other output stays in the
   safe state. A restart is needed to open the device again.
5. Lock out with `STARTUP` (`lockout_id` 1).
6. **Safe state first:** write zero speed to the motor driver (the board
   may still run a speed left by a crashed controller), then set up the
   servo output and centre it.
7. Initialise the motor driver (zero speed, motor type, encoder polarity),
   and read the encoders and the supply once.
8. Run the event loop.

So the controller always starts locked out, and a client must RESET it before
the robot drives ([protocol.md](protocol.md#lockout-and-reset)).

## Event loop

One thread running an [Asio][asio] `io_context` (standalone Asio, a
header-only git submodule in `external/asio`, pinned to a release tag) with
three event sources:

| Source | What it delivers |
|--------|------------------|
| `asio::signal_set` | SIGINT, SIGTERM, SIGHUP |
| UDP socket | Commands from the PC |
| `asio::steady_timer` | The control tick, `control.rate_hz` times a second |

The signal set is registered first thing in `main()`, with `SA_RESTART`. A
signal that arrives before the loop runs is kept, and the loop stops on it
before it reads any datagram. Once running, the loop stops at the next
signal, at the latest after the datagrams it is handling at that moment.

Datagrams are read at most 64 per wake-up, so a flood can't hold off the
tick. Each tick first reads the datagrams that are already waiting, so a
command that arrived in time feeds the watchdog before the tick checks it.
The ticks follow a fixed schedule on the monotonic clock: a late tick (more
than one period) runs once, with the real elapsed time, and the ticks it
skipped are counted.

[asio]: https://think-async.com/Asio/

## Each datagram

The receive rules are in [protocol.md](protocol.md#receive-rules): the
allowlist, then the decode checks, then the session and sequence check for
DRIVE and STOP. A dropped datagram changes nothing and gets no reply. Drops
are counted by reason and, with `--verbose`, logged every 10 s when the
counts change, and on exit.

What each accepted message does:

- DRIVE, not locked out: stores the command, starts driving and feeds the
  watchdog. The outputs follow at the next tick.
- DRIVE, locked out: keeps the session alive, nothing else.
- STOP: leaves driving. If it was driving, the safe outputs are written at
  once, not at the next tick.
- PING: a PONG to the sender at once.
- ESTOP: locks out with `ESTOP`, writes the safe outputs at once, and sends a
  FEEDBACK to the sender.
- RESET: tries to clear the lockout ([below](#reset)), and sends a FEEDBACK
  to the sender.

The controller is **driving** when it isn't locked out and the last accepted
session command was a DRIVE. Otherwise it is in the safe state, and
FEEDBACK has `SAFE_STATE` set.

## Each control tick

1. **Watchdog.** If driving and no DRIVE or STOP has been accepted for
   `network.command_timeout_ms`, lock out with `TIMEOUT`.
2. **Outputs.** If driving: run the Ackermann step with the time since the
   last tick, write the servo angle if its pulse changed, then write both
   wheel speeds. Otherwise: write zero speed, and centre the servo if it
   isn't centred.
3. **Inputs.** Read the encoder totals and the supply. Measured wheel
   speeds come from the change in the totals since the last read. If a
   read finds a fault while driving, the safe outputs are written in the
   same tick.
4. **Feedback.** If a peer exists, send FEEDBACK on schedule.

The motor speed is written every tick, in the safe state too, so the board
gets zero speed again even if something else changed it. The servo is
written only when its pulse changes.

FEEDBACK goes out `network.feedback_hz` times a second on average, on
control ticks. When the rates don't divide (20 Hz from 50 Hz ticks), the
gaps alternate between 2 and 3 ticks.

With the defaults (50 Hz), the watchdog trips on the first tick at or after
300 ms since the last command, so the motors stop at most 320 ms after it.

## Faults and the lockout

What sets each lockout reason (the rules for `lockout_id` are in
[protocol.md](protocol.md#lockout-id)):

| Reason | Set when |
|--------|----------|
| `STARTUP` | At start-up |
| `TIMEOUT` | The watchdog expires while driving |
| `ESTOP` | An ESTOP arrives (each one is a new lockout event) |
| `MOTOR_DRIVER_ERROR` | `init()`, a speed or stop write, or an encoder or supply read fails |
| `SERVO_ERROR` | Setting up, centring or steering the servo fails |
| `NO_MOTOR_POWER` | A supply reading is below `motor.min_supply_mv` (off by default) |

A motor driver call fails only after its retries
([drivers.md](drivers.md#retries-and-errors)). On entering the lockout the
controller leaves driving, resets the speed ramp and writes the safe outputs
at once.

While `MOTOR_DRIVER_ERROR` is set, each tick only writes zero speed; the
encoder and supply reads are skipped. FEEDBACK then has measured speeds of
0, the last good encoder totals and `supply_mv` 0. On a stuck bus each
transfer blocks for about 1 s in the kernel driver
([hal.md](hal.md#errors)), so the loop slows to about one tick a second,
and replies come late, until the bus recovers.

While `SERVO_ERROR` is set, each tick tries to set up and centre the servo
again.

## RESET

A RESET with the current `lockout_id`, while locked out, works through the
reasons:

| Reason | Action |
|--------|--------|
| `TIMEOUT`, `ESTOP`, `STARTUP` | Cleared |
| `MOTOR_DRIVER_ERROR` | `MotorDriver::init()` again; cleared if it works |
| `SERVO_ERROR` | `SteeringDriver::centre()`, which sets the output up again; cleared if it works |
| `NO_MOTOR_POWER` | Supply read again; cleared if not below the threshold |

A reason that stays set keeps the same `lockout_id`. A supply read that fails
during the RESET locks out with `MOTOR_DRIVER_ERROR`, a new lockout event. The
FEEDBACK reply shows the result, and the log line names what was cleared
and what remains. After a successful RESET the controller stays in the safe
state until the next DRIVE.

## Exit

On SIGINT, SIGTERM or SIGHUP, and when the event loop fails: write zero
speed, centre the servo, log the result, then exit. The servo output stays
enabled, so the servo holds the centre. An uncaught exception takes the same
path.

SIGKILL or a crash skips all of this: the motor board keeps its last speed
([motor-driver.md](motor-driver.md#command-timeout)). After a restart the
controller writes zero speed first and starts locked out, so a client still
streaming DRIVE can't move the robot until someone RESETs it.

## Fake hardware

`drive-controller-fake` is the same program built with simulated hardware
in place of the I²C bus and the sysfs PWM (`src/app/hardware_fake.cpp`).
The simulated motor board reads 4200 mV and advances its encoder totals
from the speeds it is given, as an ideal closed loop would, so FEEDBACK
shows moving wheels. With `--verbose` it logs every motor speed and servo
pulse change. It ignores `i2c.device` and the PWM chip and channel, and
uses everything else in the config.

It is built on the host by default (CMake option `DRIVE_FAKE_HAL`, on when
the unit tests are on, off for the board) and is never deployed. Run it to
try a client without a board:

```sh
printf 'network:\n  port: 5005\n' > /tmp/fake.yaml
build/host/bin/drive-controller-fake --config /tmp/fake.yaml --verbose
tools/drivectl.py --host 127.0.0.1 reset
tools/drivectl.py --host 127.0.0.1 drive 200 100 --duration 2
```

## Tests

- Unit tests (`tests/unit/test_app_*.cpp`, `test_safety.cpp`) run the
  controller against the fakes with injected packets and a fake clock:
  start-up, RESET with the current, a stale and a wrong `lockout_id`, the
  watchdog at the exact tick, sessions, ESTOP from a second sender, I²C and
  PWM faults, the feedback stream and a malformed-packet flood. The event
  loop tests use real UDP on loopback and a real SIGTERM.
- The end-to-end test (`tests/e2e/test_fake_hal.py`) starts
  `drive-controller-fake` and drives it with `drivectl.py` over UDP. It
  checks the start-up lockout, driving and stopping, the timeout, an ESTOP
  from a second client, dropped packets, the safe state on SIGTERM, a
  second instance and a bad config.

`ctest --preset host` runs both.
