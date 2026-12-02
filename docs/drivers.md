# Drivers

`src/drivers/` has the two device drivers: `MotorDriver` for the
rear-wheel motors and `SteeringDriver` for the steering. They reach the
hardware only through the [HAL](hal.md) interfaces (`I2cBus`,
`PwmChannel`), so the unit tests run them against the fakes.

Neither driver decides when to go to the safe state or locks anything out.
The controller does that: it calls `stop()` and `centre()`, and turns the
errors the drivers return into lockout reasons (see
[protocol.md](protocol.md#lockout-and-reset)).

Like the HAL, the drivers don't throw. Every call that touches the hardware
returns a `hal::Status`.

## MotorDriver

Header: `drivers/motor_driver.h`. The register map it uses is in
`drivers/hiwonder_registers.h` (shared with `hal-probe`) and described in
[motor-driver.md](motor-driver.md).

| Call | Transfer | Notes |
|------|----------|-------|
| `init()` | 3 writes: `0x33`, `0x14`, `0x15` | Stop, motor type, encoder polarity |
| `set_wheel_speeds(l, r)` | write `0x33`, 4 bytes | Needs a successful `init()` |
| `stop()` | write `0x33`, 4 zero bytes | Allowed at any time |
| `read_encoder_totals()` | read `0x3C`, 16 bytes | Keeps the two wheels' totals |
| `read_supply_mv()` | read `0x00`, 2 bytes | Updates `supply_low()` |

### Init

`init()` writes zero speed to all four motors first, so the board stops
whatever it was doing. Then it writes the motor type and the encoder
polarity. It pauses `init_gap_us` (5 ms) after each write, as Hiwonder's
example does between the motor type and polarity writes. Whether the board
needs the pause is not known.

Until `init()` has succeeded, `set_wheel_speeds()` returns `ENODEV`
without touching the bus, so an unconfigured board is never given a speed.
A failed `init()` clears that state again. `stop()` works without `init()`.

### Speeds

Speeds are in the board's closed-loop unit, encoder pulses per 10 ms,
positive forward on both wheels. The driver:

1. clamps each speed to ±`max_speed` (default 50, at most 127), and
   records whether it clamped (`last_command_clamped()`);
2. negates the speed of a reversed wheel;
3. writes all four motors in one 4-byte transfer, so both wheels change
   together. The two unused motors get 0.

With the defaults (left wheel on M1, reversed; right wheel on M3),
`set_wheel_speeds(10, 20)` writes:

```
S 68 A 33 A f6 A 00 A 14 A 00 A P     reg 0x33: M1 = -10, M2 = 0, M3 = +20, M4 = 0
```

`commanded()` gives the speeds of the last successful write, after
clamping, and 0 after `stop()`. A failed write leaves it unchanged.

### Encoder totals

`read_encoder_totals()` reads all four totals in one transfer and returns
the left and right wheels'. A reversed wheel's total is negated, so both
count up when the wheel rolls forward. The negation wraps as int32
(`INT32_MIN` stays `INT32_MIN`), as the totals themselves do.

All-zero totals are a valid reading (the board starts at 0), so a bus with
SDA held low can't be told apart here. The supply read catches it.

### Supply voltage

`read_supply_mv()` reads register 0. A reading of 0 mV is treated as a
failed attempt with `EBADMSG`: a held-low SDA gives it (see
[motor-driver.md](motor-driver.md#electrical)). On failure, `supply_mv()`
is 0, the protocol's "no valid reading".

`supply_low()` is true when the last good reading was below
`min_supply_mv`. The controller reports it as `NO_MOTOR_POWER`. The check
is off by default (`min_supply_mv = 0`), because on the V1.4 board
register 0 doesn't follow the motor rail (see
[motor-driver.md](motor-driver.md#supply-voltage)). A failed read doesn't
change `supply_low()`.

### Retries and errors

Each transfer is tried up to `1 + retries` times (default 3 in all). These
errors are not retried:

| errno | Why not |
|-------|---------|
| `ETIMEDOUT` | Stuck bus: each attempt blocks about 1 s in `i2c-mt7621` |
| `EINVAL`, `EMSGSIZE` | Bad arguments, the same on every try |
| `EBADF` | Bus not open |

The call returns the error of the last attempt. `errors()` counts every
failed attempt (`failed_attempts`), every call that still failed after
its retries (`failed_operations`), and keeps the last error
(`last_error`). The controller sets `MOTOR_DRIVER_ERROR` when a call
fails.

### Settings

`MotorDriverConfig`, checked by `check_config()` (`init()` returns
`EINVAL` with no bus traffic if it fails):

| Field | Default | Range |
|-------|---------|-------|
| `address` | `0x34` | 0x00–0x7f |
| `motor_type` | 3 (JGB37-520) | see [motor type codes][types] |
| `encoder_polarity` | 0 | 0, 1 |
| `left_channel`, `right_channel` | 0 (M1), 2 (M3) | 0–3, different |
| `left_reversed`, `right_reversed` | true, false | – |
| `max_speed` | 50 pulses per 10 ms | 1–127 |
| `min_supply_mv` | 0 (check off) | 0–65535 |
| `retries` | 2 | 0–10 |
| `init_gap_us` | 5000 | – |

The channel defaults match the robot's wiring: left rear wheel on M1, right
rear wheel on M3 (see [wiring.md](wiring.md)). The sign defaults come from
Hiwonder's Ackermann example, which drives forward with M1 at −23 and M3 at
+23. They are not verified on this robot yet. `max_speed` follows Hiwonder's
"generally within ±50".

[types]: motor-driver.md#motor-type-codes-register-20

## SteeringDriver

Header: `drivers/steering_driver.h`.

| Call | PWM calls | Notes |
|------|-----------|-------|
| `init()` | period, duty (centre), enable | Makes the servo ready |
| `set_angle_mrad(a)` | duty | Needs the servo ready |
| `centre()` | duty, or the whole `init()` if not ready | Allowed at any time |

### Angle to pulse width

The angle is in mrad, positive to the left (REP 103). It maps linearly to
the pulse width on each side of the centre, through two calibration
points: the pulse at full left lock and the pulse at full right lock.

```
a > 0:  pulse = centre + a / left_limit  * (left_pulse  - centre)
a < 0:  pulse = centre + |a| / right_limit * (right_pulse - centre)
```

Angles beyond a lock are clamped to it, and `last_command_clamped()` says
so. Either lock pulse may be the shorter one, depending on how the servo is
mounted, but the two must lie on opposite sides of the centre. The
calculation is in integer ns, rounded to the nearest ns (the MT7688 has no
FPU). `steering_pulse_ns()` is the same mapping as a free function.

With the defaults, 0 gives 1500 µs, +628 mrad gives 1900 µs, −628 mrad
gives 1100 µs, and 1 mrad is about 0.64 µs.

### Init, centre and failures

`init()` sets the period (20 ms), the centre pulse, then enables the output.
If the channel still has a pulse longer than the new period (left there by
something else), the kernel rejects the period with `EINVAL`. Then `init()`
writes the centre pulse first and sets the period again.

Any failed PWM call makes the servo not ready. `set_angle_mrad()` then
returns `ENODEV` without a PWM call, and the next `centre()` runs the whole
`init()` sequence again. So the controller's re-centring, on the safe state
and on a RESET of `SERVO_ERROR`, also recovers the output.
`failures()` counts the failed calls, and `last_error()` keeps the last
error.

Neither driver call disables the output. The safe state is steering
centred, with the servo holding it.

### Settings

`SteeringDriverConfig`, checked by `check_config()` (`init()` and `centre()`
return `EINVAL` with no PWM call if it fails). Times in µs:

| Field | Default | Rule |
|-------|---------|------|
| `period_us` | 20000 (50 Hz) | 1–100000 |
| `centre_us` | 1500 | in the pulse range |
| `left_limit_mrad`, `left_us` | 628, 1900 | limit > 0; pulse in the range |
| `right_limit_mrad`, `right_us` | 628, 1100 | limit > 0; pulse in the range |
| `min_pulse_us`, `max_pulse_us` | 500, 2500 | min < max < period |

The defaults follow Hiwonder's code: ±36° (0.628 rad) mapped 1:1 to servo
angle, on a 500–2500 µs servo over 180° (see
[hardware.md](hardware.md#robot-chassis)). That a longer pulse steers left,
the real locks and the linkage ratio are not measured yet.
