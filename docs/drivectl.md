# drivectl

[tools/drivectl.py][drivectl] is a command-line client for the
[drive protocol](protocol.md). It sends DRIVE, STOP, PING, ESTOP and RESET
to the controller and prints the FEEDBACK and PONG it gets back. It is the
reference client for the protocol, a bench tool for driving the robot
without ROS, and the stimulus for the HIL tests.

It needs Python 3.7 or newer and nothing outside the standard library.

[drivectl]: ../tools/drivectl.py

## Commands

```sh
tools/drivectl.py ping [--count N] [--rate HZ]
tools/drivectl.py drive SPEED_MM_S STEERING_MRAD [--rate HZ] [--duration S] [--reset] [--no-stop]
tools/drivectl.py stop [--rate HZ] [--duration S]
tools/drivectl.py estop
tools/drivectl.py reset
```

- `ping`: sends `--count` PINGs (default 4) at `--rate` (default 1 Hz) and
  prints each PONG with its round-trip time, status flags and `lockout_id`.
  Exits with status 1 if no PONG came back.
- `drive`: streams DRIVE at `--rate` (default 20 Hz) for `--duration`
  seconds (default 1), then sends 3 STOPs one period apart. Speed is in mm/s
  (+ forward), steering in mrad (+ left). With `--reset` it first clears the
  controller's lockout, as `reset` does, and exits with status 1 without
  driving if that fails.
- `stop`: sends STOP at `--rate` for `--duration` (default 0.15 s, which is
  3 packets at 20 Hz). A long `--duration` holds the robot stopped while
  printing its feedback.
- `estop`: sends 3 ESTOPs and waits for the controller to confirm the
  `ESTOP` lockout. Works while another client is driving. Exits with status 1
  if no confirmation came back.
- `reset`: clears the controller's lockout. It sends PING, takes the
  `lockout_id` from the PONG, sends RESET with it and checks the reply, up to
  3 times. Exits with status 0 if the controller is no longer locked out (or
  wasn't), and 1 with the remaining reasons if it still is.

Every command sends at least one packet. Sends run on a fixed schedule, and
the tool prints what arrives in between.

Options before the command:

| Option | Meaning |
|--------|---------|
| `--host ADDR` | Controller address |
| `--port N` | UDP port, default 5005 |
| `--json` | One JSON object per line, with a summary object last |
| `-q`, `--quiet` | Don't print FEEDBACK (the summary is still printed) |
| `--seq-start N` | First `seq` to send, default 0 |

Without `--host`, the address comes from `DRIVE_HOST`, or else from the host
part of `DRIVE_BOARD` (`root@192.168.0.229` gives `192.168.0.229`), the same
variable the board scripts use ([dev-bed.md](dev-bed.md)).

## Lockout

The controller starts locked out (reason `STARTUP`), and locks out again on
an ESTOP, on a command timeout while driving, and on a fault. While locked
out it ignores DRIVE. See [protocol.md](protocol.md#lockout-and-reset). So:

- After the controller starts, run `reset` (or `drive --reset`) once before
  driving.
- When a `drive` run ends locked out, drivectl says so after the summary.
- `reset` is the deliberate operator step. Don't script it to run after
  every failure.

## Stopping

- At the normal end, `drive` sends 3 STOPs. With `--no-stop` it just stops
  sending, so the controller's command timeout stops the robot and locks
  it out. The HIL tests use that to measure the timeout.
- Ctrl-C or SIGTERM during `drive` or `stop` sends 3 STOPs before exiting,
  with or without `--no-stop`.
- The controller takes DRIVE and STOP from one sender at a time. While
  another client (the bridge node, teleop or a second drivectl) is driving,
  the controller drops drivectl's DRIVE and STOP until that client has been
  quiet for the command timeout. See [protocol.md](protocol.md#sessions).
  `estop`, `reset` and `ping` work regardless.

## Output

Human-readable, one line per message:

```text
FEEDBACK seq=12 t=123456ms enc=1000/-1000 speed=498/502mm/s supply=4222mV
    last_rx_seq=40 lockout_id=1 flags=-
PONG seq=13 ping_seq=2 t=123460ms rtt=2.3ms lockout_id=1 flags=STARTUP,SAFE_STATE
drivectl: lockout cleared
drivectl: sent 24, received 21, lost 0, last flags SAFE_STATE
```

(The FEEDBACK line is one line; it is wrapped here.) The summary goes to
stderr. `lost` counts packets from the controller that never arrived, found
from gaps in their `seq`.

With `--json`, every line on stdout is a JSON object with a `type` of
`feedback`, `pong`, `estop`, `reset` or `summary`:

- `feedback` and `pong` have the protocol field names plus `flags`, a list
  of flag names. `pong` also has `rtt_ms`.
- `estop` and `reset` have `ok` (true or false), and `lockout_id` and `flags`
  (the remaining lockout reasons) when known.
- `summary` has `sent`, `received`, `lost`, `bad` (undecodable datagrams),
  `pongs`, and `rtt_ms`, `last_flags` and `lockout_id` when there is data for
  them.

## Examples

```sh
export DRIVE_HOST=192.168.0.229

tools/drivectl.py ping
tools/drivectl.py reset                           # once, after the controller starts
tools/drivectl.py drive 200 0 --duration 2        # 0.2 m/s straight for 2 s
tools/drivectl.py drive 150 300 --duration 1      # forward, turning left
tools/drivectl.py --json -q drive 200 0 --duration 0.5 --no-stop
tools/drivectl.py stop --duration 10              # hold stopped, watch feedback
tools/drivectl.py estop                           # lock out stopped, from any terminal
tools/drivectl.py drive 200 0 --reset             # clear the lockout, then drive
```

The controller's UDP port must be reachable from the PC. On the bench board
the Ethernet port is the OpenWrt `wan` interface, and firewall4 drops
incoming UDP there unless a rule allows it ([dev-bed.md](dev-bed.md#ssh)).
