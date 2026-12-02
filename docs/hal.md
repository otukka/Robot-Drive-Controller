# Hardware abstraction layer

The drivers and the control logic reach the hardware only through three
small interfaces in `src/hal/`. Each has a Linux implementation for the
board and a fake for host unit tests.

| Interface | Header | Linux implementation | Fake (`tests/unit/fakes/`) |
|-----------|--------|----------------------|----------------------------|
| `I2cBus` | `hal/i2c_bus.h` | `LinuxI2cBus` (`/dev/i2c-N`) | `FakeI2cBus` |
| `PwmChannel` | `hal/pwm_channel.h` | `SysfsPwm` (`/sys/class/pwm`) | `FakePwm` |
| `Clock` | `hal/clock.h` | `MonotonicClock` (`hal/monotonic_clock.h`) | `FakeClock` |

## Errors

HAL calls don't throw. They return a `hal::Status`, which is either success
or the `errno` value of the failure (`hal/status.h`). `to_string()` gives
the `strerror()` text. Errors seen on the board and in the fakes:

| errno | Meaning |
|-------|---------|
| `ENXIO` | I²C NACK: no device at the address |
| `ETIMEDOUT` | I²C bus stuck: `i2c-mt7621` gives up after about 1 s |
| `EINVAL` | Bad argument, or a PWM duty cycle above the period |
| `EMSGSIZE` | I²C transfer longer than `kMaxI2cTransferSize` (32 bytes) |
| `EBADF` | Device or channel not open |
| `ENOENT` | No such device node or `pwmchip` (module not loaded) |

A stuck bus blocks each I²C call for up to 1 s, and the timeout is fixed
in the kernel driver. A bus with SDA held low doesn't fail at all: reads
return zeros. See [motor-driver.md](motor-driver.md#electrical).

## I2cBus

- `write_register(address, reg, data, size)`: one transfer,
  `S addr+W reg data... P`. `size` may be 0.
- `read_register(address, reg, out, size)`: a combined transfer with a
  repeated start, `S addr+W reg Sr addr+R data... P`.

Both take a 7-bit address and at most 32 data bytes. `LinuxI2cBus` sends
each call as one `ioctl(I2C_RDWR)` and uses no heap. The checks on
arguments (`check_i2c_write_args()`, `check_i2c_read_args()`) are shared
with `FakeI2cBus`, so both reject the same calls with the same errors.

## PwmChannel

- `set_period_ns()`, `set_duty_ns()`, `set_enabled()`: one sysfs write
  each, in nanoseconds.
- The Linux PWM core rejects a duty cycle above the period, and enabling
  with a period of 0. Set the period first. When shortening the period,
  lower the duty cycle first.
- No PWM object changes the output when it is created or destroyed. The
  safe state (steering centred) is up to the servo driver and the
  controller.

`SysfsPwm::open(chip, channel)` checks the channel against `npwm`, writes
the channel number to `export` if `pwm<channel>/` doesn't exist yet, and
keeps the `period`, `duty_cycle` and `enable` files open. Exporting doesn't
change the output. `close()` leaves the channel exported and the output as
it is. `SysfsPwm` doesn't set the pin mux; see
[wiring.md](wiring.md#pwm-setup-on-the-omega2s).

## Clock

`now_ms()` returns milliseconds on `CLOCK_MONOTONIC` as a `uint32_t`. It
wraps after about 49.7 days, as the protocol timestamps do, so code compares
times by unsigned difference (`now - then >= timeout`).

## Fakes

The fakes record every call, failed ones included, so tests can check the
exact bytes and the order of calls.

- `FakeI2cBus`: `add_device(address)` gives a 256-byte register file
  that writes store into and reads return, auto-incrementing. Calls to an
  address with no device fail with `ENXIO`. `set_sda_held_low(true)`
  makes every transfer succeed and every read return zeros, as a stuck bus
  does on the board.
- `FakePwm`: keeps the period, duty and enable state, and rejects what the
  Linux PWM core rejects.
- `FakeClock`: time moves only with `set()` and `advance()`.
- Error injection on `FakeI2cBus` and `FakePwm`: `errors().fail_next(errno,
  n)` fails the next `n` calls, `errors().fail_always(errno)` fails every
  call until `errors().clear()`. A failed call changes no state.

`SysfsPwm` is also tested on the host, against a temporary directory laid
out like `/sys/class/pwm`.

## hal-probe

`hal-probe` is a debug tool, built next to the controller but not part of a
release. It reads motor driver registers through `LinuxI2cBus`. It has no
command that writes to the bus, and it doesn't use PWM, so it can't turn a
motor or move the servo.

```sh
hal-probe supply              # register 0x00, mV
hal-probe encoders            # register 0x3C, 4 × int32
hal-probe read 0x14 1         # raw bytes from any register
hal-probe --device /dev/i2c-0 --address 0x34 supply   # the defaults
```

Copy it to the board's RAM disk, so it is gone after a reboot:

```sh
scp -O build/omega2s/bin/hal-probe.stripped root@<board>:/tmp/hal-probe
ssh root@<board> /tmp/hal-probe supply
```

It exits with 0 on success, 1 on an I²C error and 2 on bad arguments.
`supply` also exits with 1 on a reading of 0 mV, which means a bus fault.

Checked on the dev bed (2026-11-29). `supply` and `i2cget -y 0 0x34 0x00
w` agreed. The Saleae decode of `supply` was `S 68 A 00 A Sr 69 A c7 A 2e
N P`, 672 µs on the wire: one combined transfer with a repeated start, as
`I2C_RDWR` should give. A read at 0x35 (no device) failed with `ENXIO`.
