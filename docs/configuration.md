# Configuration

The controller reads its settings from a YAML file, by default
`/etc/drive-controller.yaml`. There is no UCI or `libuci` dependency. The
shipped file, [drive-controller.yaml][conf] in `packaging/`, sets every
setting to its built-in default, with short comments.

[conf]: ../packaging/drive-controller.yaml

The reader is in `src/config/`: `config_file.h` for the file format and
`drive_config.h` for the settings below. It parses with [rapidyaml][ryml]
(a git submodule in `external/rapidyaml`, pinned to a release tag; see
[getting-started.md](getting-started.md)).

[ryml]: https://github.com/biojppm/rapidyaml

## File format

The file is a map of sections, each a map of settings:

```yaml
# comment
network:
  port: 5005
  allowlist: [192.168.4.2]   # comment after a value
vehicle:
  wheel_diameter_mm: 65.5
motor: {left_reversed: true, right_reversed: false}
```

- Sections: `network`, `control`, `vehicle`, `i2c`, `motor`, `servo`. The
  tables below name each setting as `section.setting`, so
  `network.port` is `port` under `network:`.
- Block style (indented) and flow style (`{...}`, `[...]`) both work.
- **Every setting is optional.** One that isn't in the file keeps its
  default. An empty file, or a section with nothing under it, gives the
  defaults.
- Unknown sections and settings are errors, so a typo doesn't silently
  leave a default in place. So is a section or setting that appears twice.
- One YAML document only. Anchors, aliases and tags aren't used.
- At most 16384 bytes.

Value types:

| Type | Accepted | Example |
|------|----------|---------|
| integer | Decimal; unsigned settings also take hex with `0x` | `300`, `0x34` |
| decimal | Digits with an optional `.` and fraction; no exponent | `65`, `172.5` |
| bool | `true` or `false` (also `True`, `TRUE`, ...) | `true` |
| IPv4 list | A list of dotted quads; `[]` or nothing for none | `[192.168.4.2, 10.0.0.5]` |
| text | Anything up to the length limit | `/dev/i2c-0` |

- Booleans follow YAML 1.2: `yes`, `no`, `on` and `off` are not booleans
  and are rejected.
- Quoted values are read the same as unquoted ones: `port: "5005"` is
  5005.
- An empty value (`port:` or `port: ~`) is an error, except for the
  allowlist, where it means an empty list.

## Errors

Loading checks every setting and reports every problem in one go, each
with the file name, line and setting:

```
/etc/drive-controller.yaml:12: servo.centre_us: 30000 is out of range 1..100000
/etc/drive-controller.yaml:20: unknown setting 'servo.centre'
/etc/drive-controller.yaml:7: YAML syntax error (column 14): ...
/etc/drive-controller.yaml: motor settings: left and right motor channels must differ
```

If anything is wrong, none of the file is applied: the settings stay as
they were. A missing file is reported as such (`ENOENT`), separately from
bad content. In both cases the controller refuses to start and exits with
status 2, without touching the hardware; it doesn't fall back to the
defaults ([controller.md](controller.md#start-up)).

## Network

| Setting | Default | Range | Meaning |
|-----|---------|-------|---------|
| `network.port` | 5005 | 1–65535 | UDP port the controller listens on |
| `network.allowlist` | empty | ≤ 8 addresses | Allowed senders; empty allows any |
| `network.command_timeout_ms` | 300 | 50–5000 | Command watchdog and session timeout |
| `network.feedback_hz` | 20 | 1–100 | FEEDBACK packets per second to the peer |
| `control.rate_hz` | 50 | 10–200 | Control ticks per second |

- `network.feedback_hz` must not exceed `control.rate_hz`.
- `network.command_timeout_ms` must be at least two control ticks (40 ms at
  50 Hz), so one late tick doesn't trip the watchdog.
- How the timeout, sessions and the allowlist work:
  [protocol.md](protocol.md#receive-rules).

## Vehicle

| Setting | Default | Range | Meaning |
|-----|---------|-------|---------|
| `vehicle.wheelbase_mm` | 170 | 10–2000 | Front axle to rear axle |
| `vehicle.track_mm` | 170 | 10–2000 | Rear wheel centre to rear wheel centre |
| `vehicle.wheel_diameter_mm` | 65 | 10–500 | Rear wheel diameter |
| `vehicle.encoder_ppr` | 44 | 1–10000 | Encoder pulses per motor-shaft turn |
| `vehicle.gear_ratio` | 30 | 0.1–1000 | Motor turns per wheel turn |
| `vehicle.max_speed_mm_s` | 500 | 1–10000 | Vehicle speed limit; commands are clamped |
| `vehicle.max_accel_mm_s2` | 1000 | 0–100000 | Speed-up limit in mm/s²; 0 turns it off |

- All decimal except the two limits, which are integers.
- The wheelbase is PX4's figure for this chassis. The track width and the
  wheel diameter are placeholders: neither has been measured yet (see
  [hardware.md](hardware.md#robot-chassis)). The encoder figures are
  Hiwonder's: 44 pulses per motor turn and a 1:30 gearbox.
- The steering limits come from the servo's lock angles
  (`servo.left_limit_mrad`, `servo.right_limit_mrad`), and the largest
  wheel speed from `motor.max_pulses`. They have no settings of their own.
- How these are used: [control.md](control.md).

## Motor driver

| Setting | Default | Range | Meaning |
|-----|---------|-------|---------|
| `i2c.device` | `/dev/i2c-0` | ≤ 63 characters | I²C bus device node |
| `motor.address` | `0x34` | 0x03–0x77 | Motor driver I²C address |
| `motor.type` | 3 | 0–3 | Motor type code (3: JGB37-520) |
| `motor.encoder_polarity` | 0 | 0–1 | Encoder polarity register value |
| `motor.left_channel` | 0 | 0–3 | Left rear wheel's motor port (0–3 for M1–M4) |
| `motor.right_channel` | 2 | 0–3 | Right rear wheel's motor port |
| `motor.left_reversed` | true | bool | Negate the left wheel's speed and encoder |
| `motor.right_reversed` | false | bool | Negate the right wheel's speed and encoder |
| `motor.max_pulses` | 50 | 1–127 | Largest wheel speed, encoder pulses per 10 ms |
| `motor.min_supply_mv` | 0 | 0–65535 | Supply level for `NO_MOTOR_POWER`; 0: off |
| `motor.retries` | 2 | 0–10 | Extra attempts after a failed I²C transfer |

- The two channels must differ.
- The signs (`*_reversed`) follow Hiwonder's example and are not yet
  verified on this robot.
- `motor.min_supply_mv` stays 0 on the V1.4 board, whose supply register
  doesn't follow the motor rail
  ([motor-driver.md](motor-driver.md#supply-voltage)).
- The driver's behaviour behind these settings:
  [drivers.md](drivers.md#motordriver).

## Steering servo

| Setting | Default | Range | Meaning |
|-----|---------|-------|---------|
| `servo.pwm_chip` | 0 | 0–15 | `/sys/class/pwm/pwmchip<N>` |
| `servo.pwm_channel` | 0 | 0–15 | Channel on that chip; 0 is GPIO18 |
| `servo.period_us` | 20000 | 1000–100000 | PWM period (50 Hz) |
| `servo.centre_us` | 1500 | 1–100000 | Pulse for straight ahead |
| `servo.left_limit_mrad` | 628 | 1–1500 | Steering angle at full left lock |
| `servo.left_us` | 1900 | 1–100000 | Pulse at full left lock |
| `servo.right_limit_mrad` | 628 | 1–1500 | Steering angle at full right lock |
| `servo.right_us` | 1100 | 1–100000 | Pulse at full right lock |
| `servo.min_pulse_us` | 500 | 1–100000 | Shortest pulse the servo accepts |
| `servo.max_pulse_us` | 2500 | 1–100000 | Longest pulse the servo accepts |

The pulse settings must also fit together:

- `min_pulse_us < max_pulse_us < period_us`
- the centre and both lock pulses lie within the pulse range
- the two lock pulses lie on opposite sides of the centre

The lock values are Hiwonder's ±36° and not measured on this robot yet. The
pin mux for GPIO18 is not a config setting; see [wiring.md](wiring.md). How
the angle maps to a pulse: [drivers.md](drivers.md#steeringdriver).
