# Motor driver

The drive motors are run by the Hiwonder
[4-Channel Encoder Motor Driver][product], an I²C slave that drives up to
four DC motors, reads their Hall encoders and runs its own closed-loop speed
control. This robot uses two channels (the rear wheels). Board specs are in
[hardware.md](hardware.md).

Hiwonder's resources for the board are in a [Google Drive folder][drive]
(linked from the product page). Its "Introduction to 4-Ch Encoder Motor
Driver" PDF has a short register table, the board versions, and the power
and LED behaviour. The map below combines three sources, and each entry says
which:

- **PDF**: that introduction PDF (section 2, "Introduction to the
  Register").
- **HW**: Hiwonder's Ackermann chassis [Arduino tutorial][hw-arduino]
  (section 3.5). It gives register numbers and comments, but no byte widths
  or byte order.
- **PX4**: the PX4 [`hiwonder_emm` driver][px4-driver] (`HiwonderEMM.hpp`,
  `HiwonderEMM.cpp`). It is working code, so it settles transfer sizes and
  byte order for the registers it uses.

Entries marked *unverified* must be confirmed with a Saleae capture before
code relies on them. The controller's driver for the board is described in
[drivers.md](drivers.md#motordriver).

**Checked on the dev bed (2026-11-29)**, through the level shifter and
decoded on both sides: the driver ACKs at 0x34. Register 0x00 returned
2 bytes `7a 10` (0x107a = 4218, read as mV: 4.22 V), and 4216 mV on a
second run. Register 0x3C returned 16 bytes, all zero after power-up.

Those reads were taken with the main input unpowered. Read again with
12 V on the main input (metered, 2026-11-29), register 0x00 gave `7e 10`,
`81 10` and `7e 10` (4222–4225 mV). So the value doesn't change with the
main input. See [Supply voltage](#supply-voltage).

[product]: https://www.hiwonder.com/products/4-channel-encoder-motor-driver
[drive]: https://drive.google.com/drive/folders/1ZIbMQo2R2YOgqYN3d9nTgIqJnxlGbR8m
[hw-arduino]: https://wiki.hiwonder.com/projects/Ackermann-Chassis/en/latest/docs/3_Arduino_Version_formatted.html
[px4-driver]: https://github.com/PX4/PX4-Autopilot/tree/main/src/drivers/hiwonder_emm

## Bus

| Item       | Value | Source |
|------------|-------|--------|
| Address    | `0x34` (7-bit) | HW, PX4 |
| Bus speed  | 400 kHz in PX4, 100 kHz (`Wire` default) in Hiwonder's code | PX4, HW |
| Byte order | Little-endian | PX4 |
| Write      | `[reg, data...]` | PX4 |
| Read       | Write `[reg]`, then a repeated start and read N bytes | PX4 |

## Registers

| Reg | Hex  | Name                     | Dir | Format       | Meaning |
|-----|------|--------------------------|-----|--------------|---------|
| 0   | 0x00 | `ADC_BAT`                | R   | u16 LE       | Motor rail voltage, mV |
| 20  | 0x14 | `MOTOR_TYPE`             | W   | u8           | Motor type |
| 21  | 0x15 | `MOTOR_ENCODER_POLARITY` | W   | u8, 0 or 1   | Encoder polarity |
| 31  | 0x1F | `MOTOR_FIXED_PWM`        | W   | 4 × int8     | Open-loop duty |
| 40  | 0x28 | `SERVOS_ADDR_CMD`        | ?   | ?            | Unused |
| 51  | 0x33 | `MOTOR_FIXED_SPEED`      | W   | 4 × int8     | Closed-loop speed |
| 60  | 0x3C | `MOTOR_ENCODER_TOTAL`    | R/W | 4 × int32 LE | Running encoder totals |

The four-value registers hold one value per motor, M1..M4 in order.

- **0 `ADC_BAT`:** "battery voltage" in mV, per the sources. On the dev
  bed it doesn't follow the main input. See
  [Supply voltage](#supply-voltage). Sources: PX4 (size, unit), PDF, HW
  (address).
- **20 `MOTOR_TYPE`:** see [Motor type codes](#motor-type-codes-register-20).
  Sources: PDF, HW, PX4.
- **21 `MOTOR_ENCODER_POLARITY`:** encoder direction polarity. Default 0. The
  PDF says to set it to 0, or the motor may keep turning one way and ignore
  direction changes. Sources: PDF, HW, PX4.
- **31 `MOTOR_FIXED_PWM`:** open-loop duty, −100..100 %. Source: HW.
  *Unverified.*
- **40 `SERVOS_ADDR_CMD`:** commented out in Hiwonder's code. Source: HW.
- **51 `MOTOR_FIXED_SPEED`:** closed-loop speed in encoder pulses per 10 ms.
  Hiwonder: "generally within ±50", depending on motor, voltage and load.
  Sources: HW (units), PX4 (4-byte write).
- **60 `MOTOR_ENCODER_TOTAL`:** running encoder totals, 16 bytes. Write 16
  bytes of 0x00 to reset them. Sources: PDF (reset), HW (address), PX4
  (format).

Notes:

- Hiwonder's tutorial writes speed as `int8_t[4]`, one per motor, and motors
  on opposite sides need opposite signs to drive forward. On this robot the
  left rear wheel is on M1 and the right rear wheel on M3 (see
  [wiring.md](wiring.md)). Which sign drives each one forward is found in
  testing (Step 8).
- The PX4 driver always writes all four speed bytes in one transfer.
  Hiwonder's own Python driver (`chassis_control_node.py` in the Mecanum
  chassis [`control_demo.zip`][mecanum-demo])
  does both: a block write from 51, or one motor at `50 + motor_id`
  (motor_id 1–4). So per-motor registers 51–54 are valid. Our driver writes
  all four bytes in one transfer, so both wheels update together.
- Whether registers 20 and 21 can be read back is unknown.
- When the encoder totals wrap is unknown. The PC computes odometry from
  deltas, so wraparound has to be handled anyway (int32 delta arithmetic).

[mecanum-demo]: https://wiki.hiwonder.com/projects/Black-Mecanum-Wheel-Chassis/en/latest/_static/source_code/control_demo.zip

### Motor type codes (register 20)

| Code | Meaning (from source) |
|------|-----------------------|
| 0 | Motor without encoder |
| 1 | TT motor |
| 2 | N20 motor |
| 3 | JGB encoder motor |

About code 3, the PDF says "11-wire, gear ratio 1:90, compatible with our
JGB37-520R90-12 motor". PX4 calls it `JGB37_520_12V_110RPM` (the R90 runs at
about 110 rpm). Hiwonder's Arduino comment says 44 pulses per revolution
with a default reduction of 1:131.

The PDF's descriptions of codes 0–2 are garbled (for example "motor without
encoder (44-wire, gear ratio 1:90)"), so only the code numbers are reliable.

Our motors are JGB37-520**R30**-12 (1:30). No source gives a separate code for
the 1:30 variant, and both Hiwonder and PX4 use code 3 with JGB37-520 motors.
The speed unit (pulses per 10 ms at the encoder) doesn't depend on the gear
ratio, so code 3 is the working choice. The code may also pick the board's PID
tuning, so check the closed-loop response in Step 8.

## Command timeout

**No source documents a command timeout or watchdog on the board**,
Hiwonder's introduction PDF included. Hiwonder's examples rewrite the speed
in a loop with no timeout logic, and the PX4 driver just writes every output
cycle. Until it is measured, assume:

- The last `MOTOR_FIXED_SPEED` value stays in effect until a new write or a
  power loss.
- If the Omega2S controller crashes, hangs or loses the I²C bus while the motors
  are turning, **the motors keep turning**.

The controller's command watchdog ([controller.md](controller.md)) can only
stop the motors while the controller is alive. Step 9 measures the crash case on
the HIL bed (the test turns the motors) and covers the mitigations.

## Supply voltage

Hiwonder and PX4 describe register 0 as the battery voltage in mV. **On the
dev bed (V1.4 board) it doesn't read the main input.** Measured on
2026-11-29:

| Main input (meter) | Register 0 |
|--------------------|------------|
| Unpowered | 4216–4218 mV |
| 12 V | 4222–4225 mV |

The board has no power switch. With 12 V on the main input, the IIC `5V`
pin still measured 4.6–5 V, so the main input doesn't back-feed the eval
board's 5 V rail.

Read again later on 2026-11-29 with `hal-probe supply` and with
`i2cget`, the register gave 11975 mV (`c7 2e`), close to the 12 V input.
What was different from the readings above isn't recorded. _TODO: find out
which reading is the normal one, with the main input on and off._

4.22 V is about the IIC `5V` pin's rail (4.59 V on the shifter's HV side)
minus a diode drop. So register 0 most likely reads the supply pin of the
driver board's MCU, fed from the IIC `5V` pin. Whether the main input is
wired to an ADC at all is not known, and no documented register reads it.

Consequences:

- The register can't detect a flat or unplugged motor supply. With main
  power off, it still reads a normal-looking value.
- The controller reports it as `supply_mv`, but the value describes the
  driver MCU's supply, not the motor rail.
- A read of `0x0000` still means a bus fault (see [Electrical](#electrical)).

## Electrical

The driver's I²C pull-ups go to its IIC `5V` pin, which is an input the
host must supply with 5 V. With nothing driving it, a meter reads the main
input voltage there (diode leakage). So the Omega2S needs a level shifter,
with 5 V fed to both the shifter's HV side and the driver's `5V` pin. On
V1.2 boards the SDA and SCL labels are swapped. On V1.4 the PWR LED
flickers in normal operation. See [wiring.md](wiring.md).

A held-low SDA makes reads look successful: the controller sees an ACK and
all-zero data. So `0x0000` from register 0 (0 mV supply) means a bus fault,
not a real reading, and the controller driver must treat it as an error.

## Read-only checks

These only read, so nothing moves. Run them on the Omega2S with
i2c-tools (`i2cget` and `i2ctransfer`). Bus 0 is assumed; check with
`ls /dev/i2c-*`.

```sh
i2cget -y 0 0x34 0x00 w           # supply voltage: SMBus word (LE), mV
i2ctransfer -y 0 w1@0x34 0x3c r16 # encoder totals: 4 × int32 LE
```

Writes to registers 31 or 51 (for example with `i2cset`) turn the motors.
