# CLAUDE.md

Guidance for Claude Code when working in this repository.

## Project overview

Drive controller for an Ackermann steering robot, running on an Onion Omega2S
and commanded by a ROS 2 PC over Wi-Fi or Ethernet. See [README.md](README.md)
and [docs/](docs/). Hardware specs are in [docs/hardware.md](docs/hardware.md)
only; don't duplicate them here.

- ROS 2 runs on the PC only. Keep the controller free of ROS dependencies.
- micro-ROS on the Omega2S is not an option. Don't suggest it.
- Transport: a custom lightweight protocol, with a ROS 2 bridge node on the PC.
  See [docs/architecture.md](docs/architecture.md).

## Tech stack

- Language: C++, C++17 at minimum. Don't use features that need a newer
  standard unless the project's minimum is raised.
- Toolchain: OpenWrt SDK cross-compiler for the Omega2S
  (`mipsel-openwrt-linux-musl-g++`). See
  [docs/getting-started.md](docs/getting-started.md).

## Repository layout

```
CMakeLists.txt, CMakePresets.json   build (presets: host, omega2s)
.clang-format, setup.cfg            C++ (clang-format) and Python (autopep8) style
.claude/      settings.json: PostToolUse hook that runs scripts/format.sh
cmake/        toolchain-omega2s.cmake (OpenWrt SDK cross toolchain)
docker/       Dockerfile for the build container
src/          drive_core library + drive-controller executable
  app/        Controller (logic), event loop, UDP socket, main.cpp (options, logging);
              hardware_linux.cpp; hardware_fake.cpp + sim_* (drive-controller-fake)
  config/     YAML config reader (rapidyaml), DriveConfig (all settings)
  control/    Ackermann kinematics, unit conversion, limits
  debug/      hal-probe: read-only I2C check tool, not shipped
  drivers/    MotorDriver (I2C), SteeringDriver (PWM)
  hal/        I2cBus, PwmChannel, Clock interfaces + Linux implementations
  protocol/   UDP wire format codec and session/seq rules (pure)
  safety/     Lockout (reasons, lockout_id), CommandWatchdog (pure)
tests/unit/   Catch2 unit tests (host only)
  fakes/      FakeI2cBus, FakePwm, FakeClock (record calls, inject errors),
              RecordingSink, FailOneRegister
tests/tools/  Python unittest for tools/ (run by CTest)
tests/e2e/    drive-controller-fake: driven by drivectl.py over UDP, and its options (CTest)
tools/        drivectl.py: reference UDP client, stdlib only
scripts/      docker-build, setup-sdk, deploy, board-packages,
              render-diagrams, check-line-length, format
packaging/    drive-controller.yaml (default config, every setting)
external/     git submodules: rapidyaml, cxxopts, spdlog, asio (pinned tags). Third-party, not ours
docs/         project documentation
```

Later steps add `tools/teleop.py`, `hil/` and the procd init script in
`packaging/`. See
[docs/implementation-plan.md](docs/implementation-plan.md).

## Commands

```sh
# Build + test in Docker: scripts/docker-build.sh [cmd ...]   (output in build/docker/)
# Native SDK (once): scripts/setup-sdk.sh && export OPENWRT_SDK=...   (prints the path)
# Build (host):  cmake --preset host && cmake --build --preset host
# Test:          ctest --preset host
# Build (board): cmake --preset omega2s && cmake --build --preset omega2s
# Deploy:        scripts/deploy.sh [root@<board>]   (copies only, doesn't start it)
#   Board scripts take root@<board> or $DRIVE_BOARD; the bench board is in docs/dev-bed.md
# Format: scripts/format.sh [files]   (clang-format for C++, autopep8 for Python)
# Lint:   TODO
# I2C probe (read-only): /tmp/hal-probe supply|encoders|read REG N   (docs/hal.md)
# Fake controller (host, no hardware): build/host/bin/drive-controller-fake --config F -v
#   (docs/controller.md); drivectl against it on 127.0.0.1 needs no approval
# Drive client: tools/drivectl.py [--host H] ping|drive|stop|estop|reset   (docs/drivectl.md)
#   drive, stop and reset move the robot or clear its lockout when the controller runs: ask first
# Diagrams: scripts/render-diagrams.sh   (Docker; PlantUML + C4)
# Board packages vs factory image: scripts/board-packages.sh [root@<board>]
# Line length: scripts/check-line-length.sh [files]
```

- Diagrams: write architecture diagrams as C4-PlantUML sources in
  `docs/diagrams/`, render them with `scripts/render-diagrams.sh`, and commit
  the `.svg` next to its `.puml`. Don't hand-draw ASCII diagrams for new
  architecture docs. See [docs/diagrams.md](docs/diagrams.md).

## Conventions

- Code style: format C++ with `clang-format` ([.clang-format](.clang-format))
  and Python with `autopep8` ([setup.cfg](setup.cfg), 100 columns).
  `scripts/format.sh [files]` runs the right one per file and skips other
  types.
  - A PostToolUse hook in [.claude/settings.json](.claude/settings.json) runs
    `scripts/format.sh` on every file you change with Edit or Write. Don't
    hand-format around it, and re-read a file before editing a region the
    hook may have reformatted.
  - The hook doesn't see files changed any other way (shell commands, `sed`,
    generators, files from the Docker container). Run `scripts/format.sh` on
    those before finishing a task.
  - Both formatters run only in the build container (image
    `robot-drive-build`); `scripts/format.sh` starts it itself. Always format
    through `scripts/format.sh`, never with `clang-format` or `autopep8` on
    the host, and don't install formatters on the host. If it reports that
    the image is missing, run `scripts/docker-build.sh` once (it builds the
    image, then the default build and tests).
- Line length: keep docs and code readable in a plain editor or terminal,
  without horizontal scrolling or soft wrap.
  - Markdown prose and lists: wrap at 80 columns.
  - Markdown tables: keep each row at 100 columns or less. When a cell needs
    more than a short phrase, keep the table to short facts and move the
    detail into a list or paragraph below it, or use a list instead of a
    table.
  - Long URLs: use reference-style links (`[text][name]`, with
    `[name]: https://...` at the end of the section or file). Only those
    definition lines may run past the limit.
  - Code (C++, Python, shell, PlantUML, fenced code blocks in docs): 100
    columns, the `.clang-format` `ColumnLimit`. In PlantUML, split long macro
    calls with a trailing `\`.
  - Run `scripts/check-line-length.sh` on changed files before finishing a
    task.
- One class or struct per file: each header defines one type (class,
  struct or interface) and is named after it in snake_case
  (`MotorDriverConfig` in `motor_driver_config.h`), and its `.cpp`
  implements only that type. Enums, constants and free functions that go
  with the type may sit next to it. Nested types (`YamlErrorScope::Failure`,
  a pimpl `Impl`) are part of their class. This holds in `src/` and
  `tests/`: a test file defines at most its own fixture (`Rig`), and test
  doubles go into `tests/unit/fakes/`, one per file. A header that groups
  others (`protocol/codec.h`) may include them for its users.
- Function bodies go in the `.cpp`, not the header, even one-line getters,
  setters and constructors with only an initialiser list. A type with any
  such function has a `.cpp`. Don't use `inline` to keep a body in a header.
  Exceptions, which stay in the header:
  - templates
  - `constexpr` functions (`hal::Status`, `protocol::StatusFlags`,
    `msg_type.h`, `hiwonder_registers.h`). Don't make a function
    `constexpr` only to keep it in the header.
  - `= default` and `= delete`
  - header-only files: headers with no `.cpp` that hold only the
    exceptions above, constants, enums and plain data
- No boolean parameters that describe a state: use an enum, so the call
  says what it means (`feed(now, Mode::Driving)`, not `feed(now, true)`).
  When the bool only picks between two actions, two functions also work
  (`set(flag)` / `clear(flag)`).
- CMake: every source folder has its own `CMakeLists.txt`, added from its
  parent with `add_subdirectory()`. A folder under `src/` adds its sources
  to `drive_core` with `target_sources()` and defines its own executables.
- _TODO: naming, error handling_
- Commit messages: a short one-line description. End with a `Co-Authored-By:`
  trailer crediting the AI agent that helped, e.g.
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Testing

- Without hardware: `ctest --preset host` runs the Catch2 unit tests (the
  HAL fakes in `tests/unit/fakes/`, injected packets, `FakeClock`), the
  Python tests for `tools/`, and the end-to-end test in `tests/e2e/`
  (`drive-controller-fake` on simulated hardware, driven over loopback UDP).
  New controller behaviour gets a unit test in `test_app_controller.cpp`.
- _TODO: on the board (HIL, Step 7)_

## Notes for Claude

- Motor and servo outputs must default to a safe state (stopped, steering
  centred) on startup, on exit, and when commands time out, including after
  network loss.
- Keep dependencies and binary size small. The target is resource-constrained.
- `hal-probe` must stay read-only: no I²C write command and no PWM use, so
  it can run on the board without asking. Put anything that writes in a
  separate tool.
- [docs/protocol.md](docs/protocol.md) is the spec the bridge repo implements.
  When the wire format changes, update the spec, its Examples bytes, the C++
  codec, `tools/drivectl.py` and both golden-bytes tests together, and bump
  the protocol version.
- Don't run anything that can move the servo or turn a motor on real hardware
  without asking first: starting the controller binary (its startup centres
  the servo), any write to the motor driver (`i2cset`, `i2ctransfer` with
  data), enabling or changing a PWM channel, or HIL tests with
  `--actuation-ok`. Read-only commands and passive Saleae captures need no
  approval. See [docs/dev-bed.md](docs/dev-bed.md).
- Track board packages: whenever you install or remove an opkg package on the
  Omega2S, record it in [docs/board-setup.md](docs/board-setup.md) in the same
  task (name, version, why, date), and mark whether the controller needs it.
  Check with `scripts/board-packages.sh` before and after.
- Don't stage files (`git add`) or create git commits unless explicitly asked.
- Don't write a monolithic README. Put documentation in `docs/`, one file per
  topic, and keep README.md a short intro with links to those files.
- `docs/` is for human readers only. Don't put instructions addressed to
  agents there (approval rules, "ask first", workflow obligations). Write
  docs as neutral facts and procedures, and put agent rules in this file.
- Vendor example code for Ackermann chassis control (`Arduino Version/`,
  `STM32 Version/`) is outside the repo, at this path (one path, split over
  two lines here):

  ```
  ~/Downloads/drive-download-20261129T115130Z-1-001/1. Tutorial/2. Development Tutorial/
  2.2 Car Chassis Control/03 Ackerman Chassis Control/2.Program File
  ```
