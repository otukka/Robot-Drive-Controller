# Board setup

What has to be installed or changed on a stock Omega2S for the controller to
run. Firmware and hardware facts are in [hardware.md](hardware.md).

## Checking the board

```sh
scripts/board-packages.sh [root@<board>]
```

This compares the live opkg database with the factory one in `/rom`, and lists
every package added or removed since flashing. Each is marked `user`
(installed by hand) or `auto` (pulled in as a dependency). It is read-only.
The board defaults to `$DRIVE_BOARD`, as for
[`scripts/deploy.sh`](getting-started.md#deploy).

Baseline: Ω-ware 23.05.3 (OpenWrt 23.05.3 r23809-234f1a2efa), kernel
5.15.150. The factory image has 148 packages.

## Required by the controller

Install these on a fresh board:

```sh
opkg update
opkg install kmod-pwm-mediatek-ramips
```

| Package | Version | Why | Added on the dev bed |
|---------|---------|-----|----------------------|
| `kmod-pwm-mediatek-ramips` | 5.15.150-1 | PWM driver for the servo | 2026-11-25 |

`kmod-pwm-mediatek-ramips` is the hardware PWM driver (`pwmchip0`) for the
steering servo. It isn't in the factory image. It comes from Onion's
`onion_core` feed, so it must match the kernel build.

The controller links libstdc++ statically, so it doesn't need `libstdcpp6`.
That package isn't in the factory image. On the dev-bed board it is only
there as a dependency of an unrelated package. The binary's run-time
dependencies are musl `libc` and `libgcc_s` (`libgcc1`), both in the factory
image. See [getting-started.md](getting-started.md).

## Notes

- The board's clock starts at the firmware build date and is set by NTP once
  the network is up. Install times recorded before NTP sync are wrong. For
  example, the PWM module shows 2025-10-23 in the opkg database.
- `omega2-ctrl gpiomux` settings don't survive a reboot. The init script
  (Step 9) sets the mux. See [wiring.md](wiring.md).
