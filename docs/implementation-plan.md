# Implementation plan: Robot-Drive-Controller

## Context

The repo has docs and a CLAUDE.md so far, and no code. The goal is a C++17 drive
controller for the Omega2S that:

- receives drive commands from a ROS 2 PC over UDP
- drives the Hiwonder I²C motor driver (address 0x34, which also reads the
  encoders) and the steering servo (Omega2S hardware PWM)
- reports encoder feedback and status back to the PC
- fails safe: on startup, on exit, on timeout and on network loss, and
  locks out on anything abnormal (e-stop, timeout while driving, faults,
  every start) until an explicit RESET

The ROS 2 bridge node lives in a **separate repo**. This repo owns the protocol
spec, a small Python reference client and a PS5 controller teleop tool, so we
can test and drive the robot without ROS.

The dev bed has the robot hardware, a Saleae Logic Pro 8 run by Logic 2 on the
development PC, and SSH key access to the Omega2S. Logic 2 is controlled through
its **MCP server** (experimental, `http://127.0.0.1:10530`). Agents use it for
ad-hoc captures and debugging while they develop. Set it up with
`claude mcp add --transport http logic2 http://127.0.0.1:10530`. The pytest
HIL suite calls the same server over plain HTTP JSON-RPC. The
`logic2-automation` gRPC API is not used (user decision, 2026-11-29).

The motor power comes from a USB-C PD battery (12 V at the driver). The
Hiwonder board's "battery voltage" register was expected to read that rail,
but Step 0 found it reads about 4.22 V whatever the main input does. The
plan still calls it the **supply voltage** (`supply_mv`), but it can't
detect a flat or unplugged motor supply. See docs/motor-driver.md.
Hardware-in-the-loop (HIL) tests are separate from the unit tests and opt-in.
Unit tests run on the host with fakes and never need the device.

**Hardware rule (user decision): always ask first.** An agent must ask the user
before running anything that can move the servo or turn a motor. That includes
starting the controller binary, because its startup centres the servo. A
read-only check needs no approval (an I²C read, `cat /sys/...`, a passive
capture).

You launch each step below as its own agent. Each step is self-contained:
goal, dependencies, deliverables and acceptance criteria.

---

## Preamble for every step prompt

> Read CLAUDE.md, README.md and docs/ first. Follow CLAUDE.md: C++17, no ROS
> dependencies, keep the binary small, run scripts/format.sh on the files you
> change, keep docs in topic files under docs/, and don't `git add` or commit.
> Before running anything on the board that can move the servo or turn a motor
> (including starting the controller), stop and ask the user. Read-only board
> commands over SSH are fine. Unit tests must not need the board or the Saleae.

---

## Target repo layout (built up across steps)

```
CMakeLists.txt
cmake/toolchain-omega2s.cmake     OpenWrt SDK cross toolchain
external/rapidyaml                YAML parser (git submodule, pinned tag)
external/cxxopts                  command-line options (git submodule, pinned tag)
external/spdlog                   logging (git submodule, pinned tag)
external/asio                     event loop, standalone Asio (git submodule, pinned tag)
src/
  protocol/   wire format encode/decode (pure)
  hal/        I2cBus, PwmChannel and Clock interfaces, Linux implementations
  drivers/    motor_driver, steering_driver
  control/    ackermann (cmd → wheel speeds and servo angle)
  safety/     command_watchdog, lockout
  config/     YAML config reader (rapidyaml)
  app/        controller (event loop), main.cpp
tests/unit/   Catch2 tests; tests/unit/fakes/ (FakeI2cBus, FakePwm, FakeClock)
tests/e2e/    fake-HAL controller driven by drivectl.py over UDP
tools/        drivectl.py: reference UDP client, stdlib only
              teleop.py: PS5 controller teleop, stdlib only
              drive_protocol.py: codec shared by both
hil/          pytest HIL suite (Saleae via Logic 2 MCP), devbed.example.toml
packaging/    procd init script, default config
scripts/      deploy.sh
docs/         protocol.md, dev-bed.md, testing.md + the existing docs
```

Design choices that hold across all steps:

- Hardware access goes through small interfaces (`I2cBus`, `PwmChannel`,
  `Clock`). Drivers and logic depend only on those interfaces, so host unit
  tests can use fakes.
- The event loop is single-threaded: an Asio `io_context` with the UDP
  socket, a `steady_timer` (control tick) and a `signal_set`
  (SIGINT/SIGTERM/SIGHUP). Standalone Asio, header-only, git submodule in
  `external/`, pinned tag. No threads. (User decision, 2026-12-02; it
  replaced a hand-written `poll()` loop over a `timerfd` and a
  `signalfd`.)
- The MT7688 has no FPU. Floats are fine at the control rate (~50 Hz), but
  the wire format uses fixed-point integers.
- Odometry is computed on the PC. The controller sends raw encoder totals,
  measured wheel speeds and a timestamp. This keeps target code small.
- Config is a YAML file, by default `/etc/drive-controller.yaml`, parsed
  with rapidyaml (git submodule in `external/`, pinned tag). No UCI or
  libuci dependency. (User decision, 2026-11-30; it replaced a plain
  `key=value` file.)

---

## Steps

### Step 0: Dev bed bring-up and hardware facts
*Depends on: nothing. Hardware: read-only, plus a few user-assisted items.*

- Over SSH, collect: `/etc/openwrt_release`, kernel version,
  `opkg list-installed` (is `libstdcpp` there?), `/dev/i2c-*`,
  `/sys/class/pwm/`, and the current pin mux (`omega2-ctrl gpiomux get`).
- Read-only I²C check: is 0x34 present? Read the supply-voltage register
  (Hiwonder calls it "battery voltage"). Use reads only. Expect the PD rail
  voltage.
- Get the Hiwonder motor driver's I²C register map from vendor docs and
  record it. As far as I remember it has a supply-voltage ADC, a motor-type
  register, encoder polarity, fixed PWM duty, closed-loop speed (pulses per
  10 ms) and int32 encoder totals, but **verify each register against the
  vendor docs**. Find out
  whether the board has its own command timeout. If it doesn't, the motors keep
  running when the Omega2S stops writing, and that has to be documented.
- Ask the user: which Omega2S pins carry the servo PWM and I²C, the Saleae
  channel for each signal (SDA, SCL, servo PWM, spares), and the encoder PPR,
  wheelbase, track width, wheel diameter and servo pulse range, if known.
- Saleae: ask the user to enable the MCP server in Logic 2 (Settings >
  Automation) and register it with `claude mcp add`. Then list the server's
  tools and record their names and what they can do in docs/dev-bed.md,
  because Saleae's docs don't list them. Do a passive capture through MCP
  while running the I²C read above, and check that the decoded I²C shows a
  read of 0x34. (The gRPC checks were dropped on 2026-11-29: the HIL suite
  uses MCP.)
- Deliverables: fill the TODOs in docs/hardware.md and docs/wiring.md. Add
  docs/dev-bed.md (Saleae channel map, SSH host, safety rule) and
  docs/motor-driver.md (register map, timeout behaviour). Link both from
  README.md.
- Acceptance: no hardware TODO is left except the ones the user doesn't know
  yet; those get listed in the final report.

### Step 1: Build system, toolchain, test skeleton
*Depends on: Step 0, for the firmware version. Hardware: copying a binary to
the board and running it (hello-world, no actuation).*

- CMake (≥3.21, for presets) top-level project with targets: a `drive_core`
  static library, the `drive-controller` executable and `unit_tests` (host
  only).
- `cmake/toolchain-omega2s.cmake` for the OpenWrt SDK matching the firmware
  (ramips/mt76x8). Set `STAGING_DIR`. Release flags: `-Os -ffunction-sections
  -fdata-sections -Wl,--gc-sections`, strip. Link libstdc++ statically, unless
  Step 0 found `libstdcpp` installed and the user prefers dynamic linking.
- Unit tests use Catch2, fetched with FetchContent at a pinned version, for
  host builds only. Add a CTest entry. Turn on `-Wall -Wextra -Werror` for
  project sources.
- `scripts/deploy.sh`: `scp -O` (OpenWrt's dropbear has no sftp) to the board.
- Deliverables: a hello-world binary that runs on the board and prints its
  version; a passing placeholder unit test; the Build, Test, Deploy and Format
  commands in CLAUDE.md and docs/getting-started.md (including SDK setup); the
  repo layout section in CLAUDE.md.
- Acceptance: `cmake --preset host && ctest` passes; the cross build produces a
  MIPS ELF (`file` shows it); the binary runs on the board; the stripped size
  is reported.

> Steps 2–5 can run in parallel after Step 1. They are pure or HAL code and
> host-tested.

### Step 2: Protocol spec and codec
*Depends on: Step 1. Hardware: none.*

- docs/protocol.md is the spec the separate bridge repo implements. UDP,
  controller listens on a configurable port (default 5005), little-endian.
  Header: magic `"RD"`, version, msg type, u16 seq.
  - PC → controller: `DRIVE` (speed mm/s int16, steering angle mrad int16),
    `STOP`, `PING`, `ESTOP`, `RESET` (u16 lockout id).
  - Controller → PC: `FEEDBACK` (u32 timestamp ms, int32 encoder totals L/R,
    int16 wheel speeds, u16 supply mV, u16 status flags, u16 lockout id, last
    seq received), `PONG` (with status and lockout id).
  - Lockout (user decision, 2026-11-29; called "latching" until
    2026-12-02): ESTOP, a timeout while driving, motor driver and servo
    faults, low supply and every start lock the controller out in the safe
    state. Only a RESET carrying the current lockout id clears it. Any
    allowed sender may ESTOP or RESET, even during another sender's
    session.
  - Rules: the PC sends at ≥10 Hz. Packets with a wrong length, magic or
    version are dropped and counted. Out-of-order seq numbers are dropped
    (handle wraparound). Feedback goes to the last valid sender, and an optional
    sender IP allowlist can be configured.
- `src/protocol/`: encode and decode with no allocation; status flags as an
  enum.
- `tools/drivectl.py` (stdlib only): send drive, stop, ping, estop or reset,
  stream commands at N Hz for T seconds, print feedback. Later steps use it
  as the stimulus for HIL tests.
- Unit tests: a round trip for each message type, malformed and truncated
  packets, seq wraparound. Add a golden-bytes test that matches an example in
  protocol.md.

### Step 3: HAL interfaces, Linux implementations, fakes
*Depends on: Step 1 and the pin facts from Step 0. Hardware: read-only checks
only.*

- `I2cBus` (write register, read register; errors returned as results, no
  exceptions on the hot path), `PwmChannel` (period, duty, enable),
  `Clock` (monotonic ms).
- `LinuxI2cBus` uses `/dev/i2c-N` and `ioctl(I2C_RDWR)`. `SysfsPwm` uses
  `/sys/class/pwm/pwmchipN`, with export and pin mux steps written up in
  docs/wiring.md.
- Fakes in `tests/unit/fakes/` record every transaction and can inject errors.
- Unit tests for the fakes and for any parsing or formatting helpers.
- On-board check, read-only: a small `hal-probe` debug tool (not shipped in
  release) that reads the supply-voltage register over `LinuxI2cBus`. It must
  **not** enable PWM.

### Step 4: Motor driver and steering servo drivers
*Depends on: Steps 0 and 3. Hardware: none in this step. Step 8 tests these
on hardware, after asking.*

- `MotorDriver`: init (motor type, encoder polarity), set wheel speeds
  (closed-loop register, clamped), read encoder totals, read supply voltage,
  `stop()`. If the supply drops below a configured threshold, set a
  `NO_MOTOR_POWER` status flag. That catches a failed PD negotiation, a
  switched-off pack or a loose cable. Retry and error counting on I²C
  failure. When a write fails, the error gets reported.
- `SteeringDriver`: 50 Hz output. Maps angle to pulse width from the configured
  centre, left/right limits and pulse range, and clamps to the limits.
  `centre()` sets the steering to centre.
- Unit tests against the fakes: exact bytes for each register write, clamping,
  sign and polarity, `stop()`, behaviour when the I²C bus errors.

### Step 5: Ackermann control and config
*Depends on: Step 1. Hardware: none.*

- `control/ackermann`: (speed, steering angle) → servo angle plus left and
  right rear wheel speeds (electronic differential:
  `v_l,r = v·(1 ∓ (T/2)·tanδ / L)`), then wheel speeds → driver units
  (pulses per 10 ms, from PPR, gear ratio and wheel diameter). Limits for
  speed, acceleration and steering.
- `config/`: YAML config reader with typed getters, defaults, range checks and
  clear error messages. Keys: network (port, allowlist, timeout, feedback
  rate), vehicle (wheelbase, track, wheel diameter, PPR, max speed, max
  acceleration), servo (centre, limits, pulse range, PWM chip and channel),
  and the I²C bus.
- `packaging/drive-controller.yaml`: default config. Fill
  docs/configuration.md.
- Unit tests: kinematics values against hand-computed cases (straight, full
  lock left and right, reverse), unit conversion, the config parser (good and
  bad files).

### Step 6: Command watchdog and controller app
*Depends on: Steps 2–5. Hardware: none in this step. The on-board run happens
in Step 8.*

- `safety/command_watchdog`: a deadline from the last valid command, armed
  only while driving. It expires into the safe state (motors stopped,
  steering centred) and locks out with `TIMEOUT`.
- `safety/lockout`: the lockout reasons and `lockout_id` from
  docs/protocol.md ("Lockout and reset"). Startup locks out with `STARTUP`.
  ESTOP, timeout, I²C and PWM faults and low supply lock out with their
  reason. RESET with the current
  `lockout_id` clears the reasons whose cause has gone (re-initialising the
  driver and re-centring the servo as needed). DRIVE has no effect while
  locked out, and after a RESET the robot drives only on the next DRIVE.
- `app/controller`: the event loop described above. Order of events:
  - On start: load config, open hardware, **safe state first**, then
    initialise the driver.
  - Each control tick: apply the command or the safe state, read the encoders,
    send feedback.
  - PING, ESTOP and RESET bypass the session check and get an immediate
    reply (PONG, or FEEDBACK) to their sender.
  - On SIGINT/SIGTERM, and on any fatal error path: safe state, then exit.
    Use RAII where it helps, but make the exit path explicit.
- CLI: `--config`, `--version`, `--verbose`.
- Unit tests that drive the whole controller with FakeClock, FakeI2cBus,
  FakePwm and a fake socket or injected packets: startup locked out
  (`STARTUP`), timeout expiry at the exact tick and its lockout, no timeout
  while stopped, STOP, ESTOP from a non-peer during a session, RESET with the
  current, a stale and a wrong `lockout_id`, RESET while a fault persists,
  DRIVE ignored while locked out, a signal leading to safe state, a
  malformed-packet flood leaving outputs unchanged, I²C errors locking out
  in the safe state.
- Also include a host end-to-end test: run the host binary with the fake HAL
  (a build option `-DDRIVE_FAKE_HAL=ON`) and drive it over real UDP with
  drivectl.py. That tests the network path without any hardware.

### Step 7: HIL harness (Saleae + deploy), passive only
*Depends on: Step 1, plus Step 0 (channel map). Can run in parallel with
Steps 2–6. Hardware: passive captures and read-only I²C only.*

- `hil/`: a pytest project (`requirements.txt`: `pytest` only). It drives
  Logic 2 through the MCP server's HTTP JSON-RPC with the standard library
  (`urllib`), as described in docs/dev-bed.md. At session start, check that
  `tools/list` matches the tool names and arguments the suite relies on, and
  fail with a clear message if it doesn't. `hil/devbed.example.toml` is
  committed. The local `devbed.toml`
  (SSH host, Saleae channels, sample rate, voltage threshold) is gitignored.
- Library parts:
  - Capture helper: timed capture with a configured channel set, an I²C
    analyzer and CSV export, parsed into Python objects (transactions with
    timestamps; edge lists → PWM period and pulse width).
  - SSH helper: run a command, deploy, start or stop a process.
  - Stimulus helper wrapping drivectl.py.
- **Safety gate in code:** tests are marked `passive` or `actuating`.
  `actuating` tests are skipped unless pytest gets `--actuation-ok`, and
  agents must ask the user before passing it. Put this rule in
  docs/testing.md and the CLAUDE.md Testing section.
- Agents also use MCP directly to look at signals and debug failing HIL
  tests, but pass/fail checks live only in the pytest suite.
- First passive test: start a capture, run the `hal-probe` supply-voltage read
  (Step 3), or `i2cget`, over SSH, and check that the decoded I²C transaction
  hits 0x34 at the expected register. This proves the Saleae pipeline end to
  end without actuation.
- Deliverables: docs/testing.md (unit vs HIL, how to run each, the safety
  gate), CLAUDE.md Testing and Commands updated.

### Step 8: HIL test suite for the controller
*Depends on: Steps 6 and 7. Hardware: **actuating. Ask the user first**
(suggest wheels off the ground) before each session that uses
`--actuation-ok`.*

Each test deploys the build, starts the controller, clears the startup
lockout with `drivectl reset` where it needs to drive, sends stimulus with
drivectl and checks the capture:

- Startup: the first motor write is zero speed; the servo PWM reads 50 Hz
  with the centre pulse width; DRIVE before a RESET doesn't move anything.
- Servo: commanded angles give the expected pulse widths (±a few µs);
  out-of-limit commands get clamped; period 20 ms ±1 %.
- Motor I²C: commanded speed gives the expected register bytes at the control
  rate; the differential is right while turning.
- Failsafe timeout: stop the stimulus. Measure the time from the last command
  packet to the zero-speed write plus centre pulse on the capture, and assert
  ≤ timeout + one tick. FEEDBACK shows `TIMEOUT`, and DRIVE stays without
  effect until a RESET.
- E-stop: `drivectl estop` from a second client while the first streams
  DRIVE stops the motors within one tick, and they stay stopped until a
  RESET.
- Network loss: block the UDP port on the board (an nft rule) in the middle
  of the stream. The test expects the safe state and, after unblocking, no
  motion until a RESET followed by a fresh DRIVE.
- Exit: SIGTERM leads to the safe state on the capture.
- Feedback: encoder totals and `supply_mv` in FEEDBACK match the I²C reads in
  the capture. (`supply_mv` doesn't follow the motor supply; see Context.)
- The report shows measured values next to the limits.

### Step 9: Service, crash safety, hardening
*Depends on: Step 8. Hardware: actuating for the crash tests. Ask first.*

- `packaging/drive-controller.init`: a procd init script with respawn, and
  install steps in docs/getting-started.md.
- Crash path: after SIGKILL, the sysfs PWM keeps running and the motor board
  probably keeps its last speed (from Step 0). Measure this with a HIL test.
  Mitigations:
  - procd respawn → the startup safe state, locked out with `STARTUP` so a
    client's stale DRIVE stream can't move the robot; measure the latency.
  - A small `ExecStop`/procd stop hook that writes the safe state
    independently.
  - Optionally the hardware watchdog `/dev/watchdog`.
  - Document what risk remains, and suggest a hardware kill option to the user
    (for example a GPIO-held motor power enable with a pull-down).
- Binary size and memory budget: report the stripped size and RSS on the board;
  add a size check to the build.
- Soak test (actuating, optional): 30 min of streaming commands with random
  packet drops. No missed timeouts, stable RSS.

### Step 10: Docs pass and handoff to the bridge repo
*Depends on: Step 9. Hardware: none.*

- Make README.md and docs/ match reality: architecture.md (the protocol TODO
  becomes a link to protocol.md), getting-started.md end to end,
  configuration.md, testing.md.
- Fill in CLAUDE.md conventions: naming, error handling (results instead of
  exceptions on the hot path), and the HIL safety gate.
- docs/protocol.md gets a "For bridge implementers" section: expected rates,
  units, how to compute odometry from encoder totals, and drivectl.py as the
  reference implementation.
- If Step 11 is done, check docs/teleop.md against the final protocol and
  config too.

### Step 11: PS5 controller teleop for testing
*Depends on: Step 2 (codec, drivectl.py). The fake-HAL end-to-end check needs
Step 6. Driving the real robot comes after Step 8. Can run in parallel with
Steps 3–10. Hardware: **actuating when used on the robot. Ask the user first**
(suggest wheels off the ground for the first session).*

A PS5 controller (DualSense) is connected to the PC by USB or Bluetooth.
`tools/teleop.py` reads it and drives the robot over the UDP protocol, with no
ROS involved. It is a test and bench tool, not the production control path.
With ROS, teleop goes through the `joy` node and the bridge in the other repo.

- Input: Linux evdev (`/dev/input/event*`, the kernel `hid-playstation`
  driver), read with the standard library (`struct`, `fcntl`, `select`). No
  `python-evdev` or `pygame`. Find the gamepad by device name and skip the
  DualSense's separate touchpad and motion-sensor nodes, or take `--device`.
  Read the axis ranges with `EVIOCGABS` instead of hard-coding them.
- Shared codec: move the encode and decode code out of drivectl.py into
  `tools/drive_protocol.py`, and have both tools import it. Don't keep two
  copies.
- Default mapping (change it with flags if the user wants something else):
  - Left stick Y = speed, analog: up is forward, down is reverse.
  - Right stick X = steering, analog.
  - **L1 and R1 are hold-to-drive buttons and pick the speed range.** Hold
    L1 to drive slow (default 25 % of `--max-speed`, set with
    `--slow-speed`). Hold R1 to drive fast (up to `--max-speed`). If both
    are held, slow wins. If neither is held, every command is STOP.
  - Circle = e-stop: sends ESTOP (the controller locks out) and keeps sending
    STOP. Options sends RESET with the `lockout_id` from the latest FEEDBACK
    or PONG, but only while the left stick is centred and L1 and R1 are
    released. Teleop sends STOP, never DRIVE, while the controller reports a
    lockout.
  - Deadzone on both sticks; optional expo on speed and steering.
  - Output in protocol units: speed in mm/s, steering angle in mrad, clamped
    to `--max-speed` and `--max-steer`. The defaults are low.
- Send loop: a fixed rate (default 20 Hz, at least the protocol's 10 Hz),
  independent of input events, with `select()` on the evdev fd and the UDP
  socket. Send DRIVE while armed and STOP otherwise. The controller's
  watchdog stays the real failsafe; teleop's STOP is the fast path.
- Safety behaviour:
  - Arming: when L1 or R1 is pressed, keep sending STOP until the left
    stick has been back in its deadzone. Pressing the button with the stick
    already pushed doesn't make the robot jump. This also holds at startup.
  - Gamepad lost (read error, `ENODEV`, Bluetooth dropped, battery flat):
    send STOP a few times, then wait for the gamepad to come back. It must
    be re-armed as at startup.
  - Ctrl-C, SIGTERM and any exception: send STOP before exiting.
- Status line in the terminal: armed or e-stop, slow or fast, commanded
  speed and steering, and from FEEDBACK the wheel speeds, encoder totals and
  status flags (the lockout reasons, such as `ESTOP`, `TIMEOUT`, `STARTUP`).
  Also the link state: RTT from PING/PONG and feedback packets lost.
- Structure for testing: keep the input-to-command mapping a pure function
  (input state + config → DRIVE or STOP) and keep evdev parsing apart from
  the device I/O.
- Unit tests (stdlib `unittest`, added to CTest, no gamepad needed): L1 and
  R1 released → STOP; L1 → slow range, R1 → fast range, both → slow;
  deadzones; full forward and reverse; full lock left and right; Circle →
  ESTOP; Options → RESET only with the stick centred; STOP while locked out;
  arming with the stick pushed; gamepad loss → STOP; evdev event parsing
  from recorded bytes.
- End to end without hardware (after Step 6): a `--replay <file>` input
  source drives the fake-HAL host binary over real UDP. Check that DRIVE
  arrives while L1 or R1 is held, and that STOP arrives when both are
  released and on replayed gamepad loss.
- Deliverables: `tools/teleop.py`, `tools/drive_protocol.py`, the tests,
  docs/teleop.md (pairing over Bluetooth or USB, read access to
  `/dev/input/event*`, button map, safety behaviour, flags), a link from
  README.md and a Commands line in CLAUDE.md.
- Acceptance: the unit tests and the replay end-to-end test pass in `ctest`.
  On the bench, after the user approves: the wheels stop within one control
  tick of releasing L1 or R1; switching the gamepad off stops the robot (by
  teleop's STOP, or by the controller timeout at the latest); Ctrl-C stops
  it.

---

## Dependency and parallelism map

![Step dependencies](diagrams/step-dependencies.svg)

Steps 2, 3, 5 and 7 can run at the same time after Step 1. Step 4 follows
Step 3. Step 11 can start after Step 2. Its end-to-end check waits for
Step 6, and driving the real robot waits for Step 8.

## Verification (whole project)

- Host: `ctest` passes with no hardware attached (CI-able). The fake-HAL
  end-to-end test drives the binary over real UDP.
- Target: the cross build produces a stripped MIPS binary within the size
  budget, and it starts on the board via procd.
- Dev bed: `pytest hil -m passive` runs unattended. `pytest hil
  --actuation-ok` (after the user approves) shows the servo pulse widths,
  motor I²C bytes, failsafe latency and network-loss behaviour within the
  limits.
- Teleop: with the user's approval, the robot drives from the PS5 controller,
  and it stops when L1 and R1 are released, on gamepad loss and on Ctrl-C.
