# Drive protocol

The UDP protocol between the PC (the ROS 2 bridge node, `drivectl.py` or
`teleop.py`) and the drive controller on the Omega2S. This document is the
spec. The bridge node lives in a separate repo and implements it from here.

Protocol version: **1**.

Reference implementations in this repo:

- C++, used by the controller: [src/protocol/][src-protocol]
  (`codec.h` for the wire format, `session.h` for the session and sequence
  rules)
- Python, stdlib only: [tools/drivectl.py][drivectl], a command-line client
  ([drivectl.md](drivectl.md))

[src-protocol]: ../src/protocol/
[drivectl]: ../tools/drivectl.py

## Transport

- UDP over IPv4. One message per datagram.
- The controller listens on UDP port **5005** by default (configurable).
- The PC sends from any port. The controller replies to the address and port
  the packets came from.
- All multi-byte fields are **little-endian**. Signed fields are two's
  complement.
- No fragmentation: the largest message is 30 bytes.

## Header

Every message starts with a 6-byte header.

| Offset | Size | Field     | Type | Value |
|--------|------|-----------|------|-------|
| 0      | 2    | `magic`   | 2 × u8 | `"RD"`: `0x52 0x44` |
| 2      | 1    | `version` | u8   | `1` |
| 3      | 1    | `type`    | u8   | Message type, below |
| 4      | 2    | `seq`     | u16  | Sequence number, see [Sequence numbers](#sequence-numbers) |

## Message types

| Type   | Name       | Direction        | Size (bytes) | Payload |
|--------|------------|------------------|--------------|---------|
| `0x01` | `DRIVE`    | PC → controller  | 10 | Speed and steering command |
| `0x02` | `STOP`     | PC → controller  | 6  | None |
| `0x03` | `PING`     | PC → controller  | 6  | None |
| `0x04` | `ESTOP`    | PC → controller  | 6  | None |
| `0x05` | `RESET`    | PC → controller  | 8  | Lockout to clear |
| `0x81` | `FEEDBACK` | controller → PC  | 30 | Encoders, wheel speeds, status |
| `0x82` | `PONG`     | controller → PC  | 16 | Answer to a `PING`, with status |

Types from the PC have the top bit clear, types from the controller have it
set. The size is the whole datagram, header included, and must match
exactly.

DRIVE and STOP are **session commands**: they come from one sender at a time
and go through the sequence-number check ([Sessions](#sessions)). PING, ESTOP
and RESET are accepted from any allowed sender at any time, and each gets an
immediate reply to its sender.

## PC → controller

### DRIVE

| Offset | Size | Field           | Type  | Unit | Meaning |
|--------|------|-----------------|-------|------|---------|
| 6      | 2    | `speed_mm_s`    | int16 | mm/s | Vehicle speed. + forward, − reverse |
| 8      | 2    | `steering_mrad` | int16 | mrad | Steering angle. + left, − right |

- Conventions follow ROS REP 103: forward is +x, a left turn is a positive
  (counter-clockwise) angle.
- `steering_mrad` is the bicycle-model steering angle, the angle of a virtual
  wheel at the centre of the front axle, as in
  `ackermann_msgs/AckermannDrive.steering_angle`. The controller computes the
  servo angle and the left and right rear wheel speeds from it.
- The controller clamps both values to its configured limits (maximum speed,
  maximum steering angle) and applies its acceleration limit. When a value is
  clamped to a limit, FEEDBACK has the `LIMITED` flag set.
- While the controller is [locked out](#lockout-and-reset), DRIVE is accepted
  (it keeps the session alive) but has no effect: the outputs stay in the
  safe state.

### STOP

No payload. Puts the controller in the safe state: motors stopped, steering
centred. It stays there until the next DRIVE. STOP doesn't lockout.

### PING

No payload. The controller answers with a PONG to the sender, carrying the
PING's `seq` and the current status and `lockout_id`. PING has no other effect:
it doesn't start or extend a session.

### ESTOP

No payload. Locks the controller out in the safe state with the `ESTOP`
reason, from any allowed sender, even while another client owns the
session. The controller answers
with a FEEDBACK to the sender. See [Lockout and reset](#lockout-and-reset).

### RESET

| Offset | Size | Field      | Type | Meaning |
|--------|------|------------|------|---------|
| 6      | 2    | `lockout_id` | u16  | The `lockout_id` from the latest FEEDBACK or PONG |

Asks the controller to clear its lockout, from any allowed sender. The
controller answers with a FEEDBACK to the sender that shows the result. See
[Lockout and reset](#lockout-and-reset).

## Controller → PC

### FEEDBACK

| Offset | Size | Field              | Type  | Unit   | Meaning |
|--------|------|--------------------|-------|--------|---------|
| 6      | 4    | `timestamp_ms`     | u32   | ms     | Controller monotonic clock |
| 10     | 4    | `encoder_left`     | int32 | pulses | Left rear wheel, running total |
| 14     | 4    | `encoder_right`    | int32 | pulses | Right rear wheel, running total |
| 18     | 2    | `speed_left_mm_s`  | int16 | mm/s   | Left rear wheel, measured |
| 20     | 2    | `speed_right_mm_s` | int16 | mm/s   | Right rear wheel, measured |
| 22     | 2    | `supply_mv`        | u16   | mV     | Motor driver supply reading |
| 24     | 2    | `status`           | u16   | flags  | [Status flags](#status-flags) |
| 26     | 2    | `lockout_id`       | u16   | –      | Current lockout, see [below](#lockout-id) |
| 28     | 2    | `last_rx_seq`      | u16   | –      | Last DRIVE or STOP `seq` accepted |

- `timestamp_ms` counts from an arbitrary start (the controller's monotonic
  clock) and wraps after about 49.7 days. Use differences between
  timestamps, modulo 2³².
- Encoder totals and wheel speeds are positive when the wheel rolls forward,
  on both sides. The controller applies the motor and encoder polarity.
- Encoder totals are in encoder pulses, as the motor driver counts them. They
  are not reset when a session starts, and they wrap as int32. Compute
  odometry from differences between consecutive totals, modulo 2³².
- Wheel speeds are measured by the controller from the encoder totals.
- `supply_mv` is the motor driver's register 0. On the current V1.4 board
  that reads the driver MCU's own supply (about 4.2 V), not the motor rail,
  so it can't detect a flat or unplugged motor supply. See
  [motor-driver.md](motor-driver.md#supply-voltage). `0` means there is no
  valid reading.
- `last_rx_seq` is the `seq` of the last DRIVE or STOP accepted from the
  session's sender. It lets the PC measure packet loss towards the
  controller.

### PONG

| Offset | Size | Field          | Type | Unit  | Meaning |
|--------|------|----------------|------|-------|---------|
| 6      | 2    | `ping_seq`     | u16  | –     | `seq` of the PING this answers |
| 8      | 4    | `timestamp_ms` | u32  | ms    | Controller clock, as in FEEDBACK |
| 12     | 2    | `status`       | u16  | flags | As in FEEDBACK |
| 14     | 2    | `lockout_id`     | u16  | –     | As in FEEDBACK |

The PC gets the round-trip time by matching `ping_seq` to the time it sent
that PING. `timestamp_ms` lets it relate the controller's clock to its own.
`status` and `lockout_id` let a client that doesn't get the FEEDBACK stream
see whether the controller is locked out, and send a RESET.

## Status flags

The low byte holds the **lockout reasons**. While any of them is set, the
controller is locked out. The high byte holds state flags.

| Bit | Mask     | Name                 | Kind   | Meaning |
|-----|----------|----------------------|--------|---------|
| 0   | `0x0001` | `TIMEOUT`            | reason | The command watchdog expired while driving |
| 1   | `0x0002` | `NO_MOTOR_POWER`     | reason | `supply_mv` fell below the configured threshold |
| 2   | `0x0004` | `MOTOR_DRIVER_ERROR` | reason | An I²C transfer to the motor driver failed |
| 3   | `0x0008` | `SERVO_ERROR`        | reason | A steering PWM write failed |
| 4   | `0x0010` | `ESTOP`              | reason | An ESTOP was received |
| 5   | `0x0020` | `STARTUP`            | reason | The controller has started |
| 8   | `0x0100` | `SAFE_STATE`         | state  | Motors stopped and steering centred |
| 9   | `0x0200` | `LIMITED`            | state  | The current command is clamped to a limit |
| 6–7, 10–15 | – | reserved             | –      | Sent as 0. Receivers ignore them |

- A lockout reason stays set until a RESET clears it, even if its cause has
  gone.
- `MOTOR_DRIVER_ERROR` is set when a transfer still fails after the driver's
  retries.
- `STARTUP` is set at every start of the controller, including a respawn
  after a crash.
- `NO_MOTOR_POWER` can't fire on the V1.4 board, because `supply_mv` doesn't
  follow the motor rail (see above).
- `SAFE_STATE` is set whatever the reason: while locked out, after a STOP, and
  after a RESET until the next DRIVE.

## Lockout and reset

Anything abnormal **locks the controller out** in the safe state: an ESTOP,
a command timeout while driving, a motor driver or servo fault, low supply
voltage, and every start of the controller. While locked out, the motors
stay stopped and the steering centred, and DRIVE has no effect. Only a RESET
clears the lockout.

### Lockout id

`lockout_id` (in FEEDBACK and PONG) is a 16-bit counter. It goes up by 1, and
wraps, on every **lockout event**:

- the controller being locked out from a state without a lockout,
- a lockout reason being set while already locked out,
- every ESTOP, even one with `ESTOP` already set.

It is 1 after startup, when `STARTUP` is the only reason.

### RESET

A RESET clears the lockout only if its `lockout_id` equals the controller's
current `lockout_id`. Then the controller tries to clear each lockout reason:

| Reason | What RESET does |
|--------|-----------------|
| `TIMEOUT`, `ESTOP`, `STARTUP` | Clears it |
| `MOTOR_DRIVER_ERROR` | Re-initialises the motor driver; clears it if that works |
| `SERVO_ERROR` | Re-centres the steering servo; clears it if that works |
| `NO_MOTOR_POWER` | Reads the supply voltage again; clears it if it is above the threshold |

Reasons that can't be cleared stay set, and the controller stays locked
out with the same `lockout_id`. A RESET with any other `lockout_id`, or one
that arrives while the controller isn't locked out, changes nothing.

Every RESET gets a FEEDBACK reply to its sender, showing the result.

After a successful RESET the controller is no longer locked out, but still
in the safe state. It drives on the next DRIVE accepted after the RESET.

Because RESET must name the current `lockout_id`:

- a delayed or duplicated RESET can't clear a newer lockout, such as a second
  ESTOP pressed after the first was reset;
- a client has to read the status (FEEDBACK or PONG) before it can reset, so
  it knows what it is clearing.

### Guidance for clients

- RESET should come from a deliberate operator action (a button, a command
  typed by a person), not from a client retrying on its own.
- While the controller is locked out, send STOP instead of DRIVE. After a RESET,
  go back to DRIVE only on fresh operator or planner input. Any allowed
  client can RESET, so a client that keeps streaming DRIVE through a lockout
  would drive the moment someone else resets.
- To reset: send PING, read `status` and `lockout_id` from the PONG, send
  RESET with that `lockout_id`, and check the FEEDBACK reply. If the reply
  shows a different `lockout_id`, a new lockout event came in between: start
  over.

## Receive rules

The controller checks every datagram it receives, in this order, and drops
it at the first check that fails:

1. **Sender allowlist.** If an allowlist of IPv4 addresses is configured,
   packets from other addresses are dropped. With no allowlist, any address
   is accepted.
2. **Length, magic, version, type.** A datagram shorter than the header,
   without the `"RD"` magic, with a version other than 1, with an unknown
   type or a controller → PC type, or with the wrong size for its type is
   dropped.
3. **Session and sequence number**, for DRIVE and STOP only (below).
   PING, ESTOP and RESET skip this check, and their `seq` is not checked.

The controller counts dropped packets by reason, and logs the counts in
verbose mode. A dropped packet has no effect: it doesn't feed the watchdog,
doesn't start or extend a session, and gets no reply.

### Sessions

The controller takes DRIVE and STOP from **one sender at a time**. A sender
is an IPv4 address and UDP port.

- The first valid DRIVE or STOP starts a session and makes its sender the
  **peer**.
- While the session is active, DRIVE and STOP from any other sender are
  dropped. Other senders can still PING, ESTOP and RESET.
- The session ends when no DRIVE or STOP from the peer has been accepted for
  the command timeout. Then the next valid DRIVE or STOP from any allowed
  sender starts a new session.

So a second client can take over driving only after the first has gone
quiet for the timeout. A restarted client usually gets a new source port, so
it also waits out the timeout. Use the allowlist if more than one PC can
reach the controller.

### Sequence numbers

- The PC keeps one 16-bit counter for all the packets it sends, adds 1 per
  packet and wraps from 65535 to 0. The start value is arbitrary.
- Within a session, the controller accepts a DRIVE or STOP only if its `seq`
  is newer than the last accepted one, in serial-number order: the forward
  distance `(seq − last) mod 65536` must be 1 to 32767. A duplicate or an
  older `seq` is dropped, and so is one exactly 32768 ahead. Gaps (lost
  packets, or PINGs in between) are fine.
- A new session accepts the first packet's `seq` as it is. That is how the
  controller resyncs after the PC restarts and its counter goes back to 0.
- The controller keeps its own 16-bit counter for the packets it sends
  (FEEDBACK and PONG together), adds 1 per packet and wraps. A client that
  gets the FEEDBACK stream detects lost packets from gaps in that sequence.

### Command timeout

The controller runs a command watchdog while it is **driving**: not locked
out, and the last accepted session command was a DRIVE. Every accepted
DRIVE or STOP feeds it. When no command has been accepted for the **command
timeout**, the controller goes to the safe state and locks out with
`TIMEOUT`.

While the robot stands still (after a STOP, after a RESET, or while
locked out), nothing times out. So a link loss while driving needs a RESET
before the robot drives again, but a link loss while stopped doesn't.

The same timeout ends a session. The default is **300 ms**, and it is
configurable ([configuration.md](configuration.md)).

## Rates

- The PC sends commands at **10 Hz or more** while it wants the robot to
  move. 20 Hz is a good default. At 10 Hz and a 300 ms timeout, two lost
  packets in a row are tolerated.
- To stop, the PC sends STOP. It can then keep sending STOP at the same rate
  (to keep the session and the FEEDBACK stream), or stop sending.
- The controller sends FEEDBACK to the peer at the configured feedback rate.
  It keeps sending to the last peer after its session has ended, until
  another sender starts a session. Before the first session it sends none.
- Replies (PONG, and FEEDBACK for ESTOP and RESET) go to their sender right
  away, outside the feedback schedule.

## Examples

Bytes in hex, in wire order. The unit tests encode these same messages and
check the bytes against this section.

DRIVE, `seq` 258, 500 mm/s forward, steering 200 mrad to the right:

```text
52 44 01 01 02 01 f4 01 38 ff
```

STOP, `seq` 259:

```text
52 44 01 02 03 01
```

PING, `seq` 260:

```text
52 44 01 03 04 01
```

ESTOP, `seq` 261:

```text
52 44 01 04 05 01
```

RESET, `seq` 262, clearing `lockout_id` 4:

```text
52 44 01 05 06 01 04 00
```

FEEDBACK, `seq` 7: `timestamp_ms` 123456, encoders 1000 left and −1000
right, wheel speeds 498 and 502 mm/s, `supply_mv` 4222, status `LIMITED`,
`lockout_id` 3, `last_rx_seq` 258:

```text
52 44 01 81 07 00 40 e2 01 00 e8 03 00 00 18 fc ff ff f2 01 f6 01 7e 10 00 02 03 00 02 01
```

The same FEEDBACK split into fields:

```text
52 44 01 81 07 00   header: "RD", version 1, FEEDBACK, seq 7
40 e2 01 00         timestamp_ms      123456
e8 03 00 00         encoder_left        1000
18 fc ff ff         encoder_right      -1000
f2 01               speed_left_mm_s      498
f6 01               speed_right_mm_s     502
7e 10               supply_mv           4222
00 02               status            0x0200 (LIMITED)
03 00               lockout_id               3
02 01               last_rx_seq          258
```

PONG, `seq` 8, answering a PING with `seq` 260, `timestamp_ms` 123500,
locked out by an ESTOP (status `ESTOP` + `SAFE_STATE` = `0x0110`), `lockout_id`
4:

```text
52 44 01 82 08 00 04 01 6c e2 01 00 10 01 04 00
```

## Versioning

The version byte changes whenever the wire format changes: a new field, a
changed size or a new message type. Receivers drop packets with any other
version, so the PC and the controller must run the same version.
