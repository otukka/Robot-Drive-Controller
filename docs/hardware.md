# Hardware

## Robot chassis

[Hiwonder Ackermann Steering Chassis](https://www.hiwonder.com/products/ackermann-steering-chassis?variant=40410112000087)
([wiki](https://wiki.hiwonder.com/projects/Ackermann-Chassis/en/latest/docs/1_Introduction_Installation_checked.html))

A two-layer chassis with Ackermann (car-like) steering. A servo steers
the front wheels through a linkage, and two independently driven rear wheels
give an electronic differential.

| Item            | Value |
|-----------------|-------|
| Drive motors    | 2 × JGB37-520R30-12: 520 DC gear motor with Hall encoder, 12 V, 1:30 reduction, 6-pin cable (GND, A, B, VCC, M+, M−) [1] |
| Encoder         | 44 counts per motor-shaft revolution (11-line magnetic ring, ×4 quadrature) [1]. So about 1320 counts per wheel revolution (44 × 30). _TODO: measure: turn a wheel 10 turns by hand and read the encoder totals_ |
| Steering servo  | LD-1501MG, 15 kg·cm digital PWM servo, 6–8.4 V. 50 Hz, 500–2500 µs ↔ 0–180°, centre 1500 µs [1] |
| Steering limit  | Hiwonder's code clamps the steering angle to ±36° (π/5) and maps it 1:1 to servo angle, so 1100–1900 µs [1]. PX4 uses ±40° (`RA_MAX_STR_ANG` 0.698) and an 800–2200 µs servo range [2]. _TODO: measure the mechanical limits and the servo-to-wheel linkage ratio on this chassis_ |
| Motor driver    | Hiwonder 4-Channel Encoder Motor Driver, I²C address 0x34, one YX-4055AM driver chip per channel. See [motor-driver.md](motor-driver.md) |
| Motor power     | USB-C PD battery into the motor driver's power input. _TODO: negotiated PD voltage_ |
| Servo power     | _TODO: 6–8.4 V source for the servo. The Omega2S only drives its signal_ |
| Mounting        | M3 and M4 holes |
| Wheelbase       | 170 mm per PX4's airframe for this chassis [2]. _TODO: measure_ |
| Track width     | _TODO_ mm (rear axle, wheel centre to wheel centre) |
| Wheel diameter  | _TODO_ mm |

Sources:
[1] Hiwonder Ackermann chassis wiki,
[Arduino](https://wiki.hiwonder.com/projects/Ackermann-Chassis/en/latest/docs/3_Arduino_Version_formatted.html)
and [Raspberry Pi](https://wiki.hiwonder.com/projects/Ackermann-Chassis/en/latest/docs/4_Raspberry_Pi_Version_formatted.html)
tutorials.
[2] PX4 [Hiwonder Ackermann](https://docs.px4.io/main/en/complete_vehicles_rover/hiwonder_ackermann)
docs and airframe
[`51003_hiwonder_ackermann`](https://github.com/PX4/PX4-Autopilot/blob/main/ROMFS/px4fmu_common/init.d/airframes/51003_hiwonder_ackermann).
Hiwonder's numbers are for their own setup. Treat each number as an
expectation until it has been measured on this robot.

Hiwonder's own tutorials use an Arduino Uno, an STM32 controller or a
Raspberry Pi 4B. This project replaces those with the Omega2S.

## Controller board

[Onion Omega2S Eval Board](https://onion.io/store/omega2s-eval-board/)

| Item       | Value |
|------------|-------|
| Module     | Omega2S+ (MediaTek MT7688, 580 MHz MIPS) |
| Memory     | 128 MB RAM, 32 MB flash |
| OS         | OpenWrt-based Onion OS (OpenWrt 23.05) |
| Wireless   | 2.4 GHz Wi-Fi b/g/n (AP and client modes) |
| I/O        | GPIO, PWM, I²C, UART on the expansion headers; USB 2.0 host, microSD, Ethernet |
| Power/console | USB-C (power and serial console) |
| Logic level | 3.3 V. The GPIOs are not 5 V tolerant. |

See the [Omega2S Eval Board pinout](https://onion.io/wp-content/uploads/2025/01/omega2s-eval-board-pinout.svg).

### Board software (as read on 2026-11-25)

| Item | Value |
|------|-------|
| Firmware | Ω-ware 23.05.3 (20241015) = OpenWrt 23.05.3 r23809-234f1a2efa |
| Target / arch | `ramips/mt76x8`, `mipsel_24kc`. The device tree identifies it as `onion,omega2p` |
| Kernel | 5.15.150 |
| C/C++ runtime | musl `libc` 1.2.4 and `libgcc1` in the factory image. `libstdcpp6` is not; see [board-setup.md](board-setup.md) |
| Free resources | about 71 MB RAM available, 22.5 MB free on the overlay |
| I²C | `/dev/i2c-0`, driver `i2c-mt7621`, 100 kHz. i2c-tools 4.3 installed (`i2cget`, `i2ctransfer`, `i2cdetect`) |
| PWM | `pwm@5000` (`mediatek,mt7628-pwm`). Its driver is not in the stock firmware; `kmod-pwm-mediatek-ramips` adds `pwmchip0` with 4 channels. See [wiring.md](wiring.md) |
| Watchdog | `/dev/watchdog` and `/dev/watchdog0` present |
| Network | `eth0` = OpenWrt `wan` (DHCP client). `ra0` Wi-Fi AP at 192.168.3.1/24. `lan` bridge 192.168.4.1 |

For how the two are connected, see [wiring.md](wiring.md).
