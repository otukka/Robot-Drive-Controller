# Ackermann control

`src/control/ackermann.h` turns a vehicle command into what the two drivers
take:

- in: speed in mm/s and the bicycle-model steering angle in mrad, as in a
  `DRIVE` packet ([protocol.md](protocol.md#drive))
- out: the steering angle for `SteeringDriver::set_angle_mrad()`, and the
  left and right rear wheel speeds in encoder pulses per 10 ms for
  `MotorDriver::set_wheel_speeds()` ([drivers.md](drivers.md))

It is pure code with no hardware access. The settings come from the
`vehicle` settings and from a few servo and motor settings, see
[configuration.md](configuration.md#vehicle).

## Each control tick

`Ackermann::step(speed, steering, dt_ms)` does, in order:

1. Clamp the speed to ±`max_speed_mm_s`.
2. Clamp the steering angle to the servo's lock angles: up to
   `servo.left_limit_mrad` to the left (positive), `servo.right_limit_mrad`
   to the right (negative). The kinematics use the clamped angle, the one
   the servo actually steers.
3. Apply the acceleration limit (below) to get the vehicle speed `v`.
4. Split `v` into rear wheel speeds (electronic differential, below).
5. Convert both to pulses per 10 ms; if either is beyond
   `motor.max_pulses`, scale both down by the same factor.
6. Round to the nearest integer, halves away from zero.

## Electronic differential

In a turn, both rear wheels turn about the same point, so the outer wheel
covers more ground. With wheelbase `L`, track `T` and steering angle `δ`
(positive left):

```
v_left  = v · (1 − (T/2) · tan δ / L)
v_right = v · (1 + (T/2) · tan δ / L)
```

The mean of the two is `v`. In a left turn the left wheel is the inner,
slower one; reversing keeps the same ratio with both speeds negative.

With the defaults (L = T = 170 mm) at full lock (628 mrad, tan δ = 0.726)
the factor `(T/2) · tan δ / L` is 0.363, so the inner wheel runs at 64 %
and the outer at 136 % of `v`. If `(T/2) · tan δ / L` exceeded 1, the
inner wheel would run backwards; with this chassis' geometry it doesn't.

## Units

The motor driver's speed unit is encoder pulses per 10 ms. One wheel turn
is `encoder_ppr × gear_ratio` pulses and `π × wheel_diameter_mm` mm, so

```
pulses per mm  = encoder_ppr · gear_ratio / (π · wheel_diameter_mm)
pulses / 10 ms = speed_mm_s · pulses_per_mm / 100
```

With the defaults (44 × 30 = 1320 pulses per turn, 65 mm wheel) that is
6.464 pulses per mm, and 500 mm/s is 32.3 pulses per 10 ms. One step of the
driver's unit is 15.5 mm/s.

`pulses_to_mm_s(delta, dt_ms)` is the reverse, for measured wheel speeds:
an encoder total difference over `dt_ms`, in mm/s, rounded and saturated
to int16.

## Limits

| Limit | Setting | On hitting it |
|-------|---------|---------------|
| Speed | `vehicle.max_speed_mm_s` | Clamped; `speed_clamped` |
| Steering | `servo.left_limit_mrad`, `servo.right_limit_mrad` | Clamped; `steering_clamped` |
| Wheel speed | `motor.max_pulses` | Both wheels scaled; `wheels_scaled` |
| Acceleration | `vehicle.max_accel_mm_s2` | Speed ramps up; no flag |

`AckermannOutput::limited()` is true when any of the three flags is set.
That is the protocol's `LIMITED` status flag
([protocol.md](protocol.md#status-flags)). Ramping under the acceleration
limit doesn't set it.

**Wheel scaling** keeps the ratio between the wheels, so the robot still
follows the commanded turn radius, only slower. The vehicle speed in the
output is the one before scaling.

## Acceleration limit

The vehicle speed may grow in magnitude by at most `max_accel_mm_s2 ×
dt`. At the defaults (1000 mm/s², 50 Hz) that is 20 mm/s per tick, so
0 to 500 mm/s takes 0.5 s.

- **Slowing down isn't limited.** A lower speed command takes effect at
  once, and so does a change of direction: the speed drops to 0, then
  ramps up the other way.
- `dt` is capped at 100 ms, so a late tick can't make the speed jump.
- `reset()` sets the speed to 0. The controller calls it when it enters
  the safe state, which stops the motors, so the next drive starts from
  standstill.
- `max_accel_mm_s2 = 0` turns the limit off.

The safe state and STOP don't go through `step()`: the controller stops
the motors at once.

## Floating point

The MT7688 has no FPU, so floats are emulated in software. That is fast
enough at the control rate, and the outputs are integers. The wire format
and the driver interfaces stay integer.
