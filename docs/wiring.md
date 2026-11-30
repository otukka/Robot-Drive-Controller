# Wiring

The Hiwonder motor driver drives the motors and reads their encoders, so
the Omega2S needs only I²C to the driver and one PWM output for the servo.

GPIO4/5 (I²C) and GPIO18 (PWM0) have been checked on the dev bed with the
Saleae. The motor driver is wired through a level shifter and answers on
I²C (2026-11-29). The servo is not connected yet. Pin locations:
[Omega2S Eval Board pinout][pinout].

[pinout]: https://onion.io/wp-content/uploads/2025/01/omega2s-eval-board-pinout.svg

| Omega2S pin | Signal | Chassis connection |
|-------------|--------|--------------------|
| GPIO4 | I²C SCL (`/dev/i2c-0`) | Level shifter LV side → motor driver IIC header, SCL |
| GPIO5 | I²C SDA | Level shifter LV side → motor driver IIC header, SDA |
| GPIO18 | Steering PWM, hardware PWM channel 0 | Servo signal (white) |
| GND | Ground | Motor driver IIC GND, servo ground (black), Saleae ground |

The drive motors plug into the motor driver's motor ports: the left rear
wheel on **M1** and the right rear wheel on **M3**. M2 and M4 are unused.

The motor driver's IIC `5V` pin is an **input**: the host supplies 5 V there
for the driver's I²C pull-ups. Hiwonder's [driver introduction PDF][drive]
(p. 4–5) says so, and explains that diodes on this pin make a meter read
the main input voltage there when nothing drives it ("no current actually
passes through it"). So it can't power anything, including the level
shifter's HV side. The pin table in the same PDF still says "5V DC output",
which is wrong. Feed it from the eval board's 5V instead (see the table
below).

[drive]: https://drive.google.com/drive/folders/1ZIbMQo2R2YOgqYN3d9nTgIqJnxlGbR8m

## Logic levels

The Omega2S GPIOs are 3.3 V and **not 5 V tolerant**.

- **I²C: the motor driver pulls its I²C lines up to its IIC `5V` pin.**
  **Never connect the driver directly to the Omega2S.** Wire it through a
  bidirectional I²C level shifter (for example a BSS138 module):

  | From | To |
  |------|----|
  | Eval board 5V | Level shifter HV, and the driver's IIC `5V` pin (its pull-up supply) |
  | Eval board 3.3V | Level shifter LV |
  | Omega SCL (4) / SDA (5) | Level shifter LV side |
  | Level shifter HV side | Driver SCL / SDA (labels swapped on V1.2 boards, see below) |
  | GND | Common |

  Before tying the driver's `5V` pin to the eval board's 5V, check that it
  is only leakage: with the driver powered, load the pin with 10 kΩ to GND.
  The reading should collapse towards 0 V.
- **Servo PWM:** a 3.3 V signal into the servo. _TODO: confirm the LD-1501MG
  accepts a 3.3 V signal level (most digital servos do)._

### Driver board versions

From Hiwonder's driver introduction PDF:

| Version | Notes |
|---------|-------|
| V1.2 | **SDA and SCL silkscreen labels are swapped.** Wire the other way round |
| V1.3 | Labels fixed. PWR LED steadily lit when working normally |
| V1.4 | The serial header's `5V` pin became NC. **PWR LED flickers when working normally** |

The dev-bed board is **V1.4**: the silkscreen labels are correct, and a
flickering PWR LED is normal.

### Bring-up notes (2026-11-25)

Seen on the dev-bed driver before the PDF above was found, with the IIC
`5V` pin unconnected and later feeding the shifter's HV side:

- the PWR LED blinked (normal on V1.4)
- the input voltage (5, 9, 12 V) appeared on the IIC `5V`, SDA and SCL
  pins on a meter (leakage through the `5V` pin's diodes, see above)
- the line labelled SDA was held at 0 V whenever the board was powered,
  with no short to GND (open circuit unpowered), and clock pulses didn't
  free it. The board is V1.4, so it wasn't the V1.2 label swap. The most
  likely cause is the unpowered `5V` pull-up pin (see below)
- through the level shifter, a read "succeeded" but returned `0x0000`,
  because a held-low SDA looks like ACK plus all-zero data
- the Omega2S rebooted once, unexplained, during the rewiring

**Resolved 2026-11-29** with the wiring in the table above (eval board 5V
feeding the shifter's HV side and the driver's `5V` pin). All four lines
idle high: 3.27 V on the Omega side, 4.59 V on the driver side. Reads of
registers 0x00 and 0x3C work, so GPIO4/5 survived. See
[motor-driver.md](motor-driver.md).

## PWM setup on the Omega2S

From Onion's
[PWM docs](https://docs.onioniot.com/omega2-docs/generating-pwm-signals.html):

- The hardware PWM needs a kernel module that the stock firmware doesn't
  have. Install it with `opkg update && opkg install kmod-pwm-mediatek-ramips`
  (from Onion's `onion_core` feed, built for kernel 5.15.150). It then
  loads at boot and creates `pwmchip0` with 4 channels. Installed on the
  dev-bed board on 2026-11-25.
- GPIO18 must be muxed to PWM: `omega2-ctrl gpiomux set pwm0 pwm`. The mux
  setting doesn't survive a reboot, so the init script (Step 9) must set it.
  After a boot, `omega2-ctrl gpiomux get` shows `Group pwm0 - pwm [gpio]`
  (the brackets mark the current setting), and no channel is exported.
- Channels 2 and 3 (GPIO20/21) are spare PWM outputs on the Omega2S.

Muxing a pin doesn't move anything. Enabling the PWM channel under
`/sys/class/pwm/` drives the servo (see [dev-bed.md](dev-bed.md)).

The controller's `SysfsPwm` (see [hal.md](hal.md#pwmchannel)) exports the
channel itself if needed, but doesn't set the mux. Without the mux, the PWM
runs internally and GPIO18 outputs nothing.

Sysfs sequence (values in ns):

```sh
omega2-ctrl gpiomux set pwm0 pwm
P=/sys/class/pwm/pwmchip0
echo 0 > $P/export
echo 20000000 > $P/pwm0/period       # 50 Hz
echo 1500000  > $P/pwm0/duty_cycle   # 1500 µs = centre
echo 1 > $P/pwm0/enable
```

Measured on GPIO18 with the Saleae (2026-11-25, 1 s capture, no servo
attached), requesting 20 ms / 1500 µs:

| Quantity | Measured |
|----------|----------|
| Period | 20003.0–20003.2 µs (49.992 Hz, +0.016 %) |
| High time | 1500.6–1500.8 µs |
| Levels | 3.29 V high, 0.00 V low |

The spread is within the 0.16 µs sample resolution, so the pulse is stable.
Re-checked on 2026-11-29 after a power cycle, with identical results: the
module loads at boot without any manual step.
The small fixed offset comes from the PWM clock divider, and it is well
inside the servo's tolerance.

## I²C pull-ups

The eval board has no pull-ups on GPIO4/5. Without them both lines sit at
0 V, and every transfer times out after 1 s (`i2c-mt7621` waits for SCL to
rise). The bus needs pull-ups to 3.3 V: either the motor driver's own, if
they are at 3.3 V (check before connecting), or resistors from SDA and SCL to
the eval board's 3.3 V. The dev bed has external pull-ups fitted to 3.3 V
(_TODO: resistor value_).

Measured with those pull-ups (2026-11-25, Saleae): idle 3.27 V, low level
0.36–0.40 V, SCL bit period 10.24 µs (97.7 kHz).

Watch the pin order on the upper header's right-hand column: 18 (PWM0),
19 (PWM1), **4 (SCL)**, **5 (SDA)**, GND, 5V, 3.3V. On the dev bed, SCL was
first clipped to 19 by mistake. The symptom was idle-high lines, no edges at
all, and a 1 s timeout on every transfer.

## Power

- Power the motors from the USB-C PD battery through the motor driver's power
  input (12 V on the dev bed). The driver's supply-voltage register doesn't
  read this rail (see [motor-driver.md](motor-driver.md#supply-voltage)).
- Power the servo from its own 6–8.4 V supply, not from the Omega2S.
- Give the Omega2S its own supply, as Hiwonder recommends for the Raspberry Pi.
- Connect all grounds together.
- Use level shifting for any 5 V signal that goes into the Omega2S.
