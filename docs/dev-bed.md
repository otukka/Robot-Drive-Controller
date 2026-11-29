# Dev bed

The bench setup for developing and testing the controller on real hardware.

| Item | Details |
|------|---------|
| Robot | Chassis, motor driver and Omega2S ([hardware.md](hardware.md)) |
| Logic analyser | Saleae Logic Pro 8 on USB, run by Logic 2 on the same PC |
| Board access | SSH with a key, as `root` |
| Motor power | USB-C PD battery |

The robot is wired as in [wiring.md](wiring.md).

## What moves the robot

These can move the servo or turn a motor:

- starting the controller binary (its startup centres the servo)
- any `i2cset` or other write to the motor driver (see
  [motor-driver.md](motor-driver.md))
- enabling or changing a PWM channel under `/sys/class/pwm/`
- HIL tests run with `--actuation-ok`

Read-only commands are safe: an I²C read, `cat /sys/...`,
`opkg list-installed`, or a passive Saleae capture.

Keep the wheels off the ground when testing anything that can turn the
motors.

## SSH

| Item | Value |
|------|-------|
| Host | `Omega-9BDF` at 192.168.0.229, over Ethernet (`eth0`) on the dev LAN |
| User | `root` |
| Key  | Your public key in `/etc/dropbear/authorized_keys` on the board |

The address comes from DHCP. _TODO: reserve it on the router._

The board scripts (`deploy.sh`, `board-packages.sh`) take the board as their
first argument, or from `DRIVE_BOARD`:

```sh
export DRIVE_BOARD=root@192.168.0.229
```

To set up key login, append your public key to the board's
`/etc/dropbear/authorized_keys` (over the serial console, or with the root
password if one is set).

On the board, `eth0` is the OpenWrt **`wan`** interface (DHCP client). The
`lan` bridge (192.168.4.1) and the Wi-Fi AP `ra0` (192.168.3.1) are separate.
firewall4 is active, so the controller's UDP port will need a firewall rule
on `wan` before the PC can reach it.

OpenWrt's dropbear has no SFTP server, so copy files with `scp -O`.

### Serial console

The eval board's USB-C port shows up on a Linux PC as a CP210x UART, usually
`/dev/ttyUSB0`, 115200 8N1. It gives a root shell with no login. Your user needs
to be in the `dialout` group (on Debian and Ubuntu). The console works without
any network, so use it for bring-up and for when the network is down.

## Saleae channel map

| Channel | Signal | Notes |
|---------|--------|-------|
| CH0 | I²C SCL, Omega side of the level shifter (GPIO4) | Omega2S ↔ motor driver |
| CH1 | I²C SDA, Omega side of the level shifter (GPIO5) | Omega2S ↔ motor driver |
| CH2 | Steering servo PWM (GPIO18, PWM0) | Omega2S → servo |
| CH3–CH7 | Spare, not connected | |

To check the level shifter, clip the driver-side SDA and SCL onto spare
channels (for example CH3 and CH4) and capture them as analog. They idle at
the IIC `5V` pin's voltage (4.59 V on 2026-11-29).

During driver bring-up (2026-11-29), CH2 was on driver-side SCL. It moved
back to the servo PWM afterwards.

Use a digital threshold of 3.3 V. Analog on the same channels is useful for
checking idle levels and pull-ups. Allowed rate pairs with analog on include
6.25 MS/s digital + 781.25 kS/s analog, and Logic 2 rejects other pairs with
a list.

Ground the Saleae to the Omega2S ground.

Sample rate: I²C at 400 kHz needs at least 4 MS/s on the digital channels,
and 10 MS/s or more leaves margin. That also resolves the servo pulse width to
0.1 µs.

## Logic 2 automation

Logic 2 has two automation interfaces: an MCP server and a Python gRPC API
(`logic2-automation`, port 10430). The dev bed uses only the MCP server,
both for ad-hoc debugging and for the pytest HIL suite. The gRPC server can
stay disabled.

### MCP server

- Experimental. Enable it in Logic 2 under Settings > Automation. It listens on
  `http://127.0.0.1:10530`.
- Register it with Claude Code:
  `claude mcp add --transport http logic2 http://127.0.0.1:10530`. The
  VS Code extension doesn't put the `claude` CLI on `PATH`, so run this
  from a terminal that has the CLI, or add it to the project's `.mcp.json`.
- Transport: plain JSON-RPC over HTTP POST. No session header, and no
  SSE is needed, so `curl` works too. Server info: `saleae-logic2` 2.4.50,
  MCP protocol `2025-03-26`.
- Status (2026-11-25): enabled. `get_devices` sees one `LogicPro8`. A
  timed capture with the I²C analyser and CSV export works end to end. Not
  registered with Claude Code yet.

Tools, as `tools/list` reports them (Saleae's docs don't list them):

- `get_devices`: list connected devices. Arguments:
  `includeSimulationDevices`.
- `start_capture`: start a capture, returns `captureId`. Arguments:
  - `deviceId`
  - `logicDeviceConfiguration`: `logicChannels.digitalChannels` and
    `logicChannels.analogChannels`, `digitalSampleRate`,
    `analogSampleRate`, `digitalThresholdVolts`, `glitchFilters`
  - `captureConfiguration`: one of `manualCaptureMode`,
    `timedCaptureMode {durationSeconds}` or `digitalCaptureMode
    {triggerType, triggerChannelIndex, afterTriggerSeconds, ...}`, plus
    `bufferSizeMegabytes`
- `stop_capture`: stop a capture. Arguments: `captureId`.
- `wait_capture`: block until a timed or triggered capture ends. Arguments:
  `captureId`.
- `load_capture` / `save_capture`: load or save a `.sal` file. Arguments:
  `filepath` (absolute).
- `close_capture`: close a capture and free memory. Arguments: `captureId`.
- `add_analyzer` / `remove_analyzer`: add or remove a protocol analyser,
  returns `analyzerId`. Arguments: `analyzerName` (`"I2C"`, `"SPI"`,
  `"Async Serial"`, ...), `settings`.
- `add_high_level_analyzer` / `remove_high_level_analyzer`: add or remove
  an HLA extension on top of an analyser. Arguments: `extensionDirectory`,
  `hlaName`, `inputAnalyzerId`.
- `export_raw_data_csv` / `export_raw_data_binary`: export samples, one
  `digital.csv` per directory. Arguments: `directory`, `logicChannels`,
  `analogDownsampleRatio` (required, use 1).
- `export_data_table_csv`: export decoded analyser frames as CSV.
  Arguments: `filepath`, `analyzers`, `exportColumns`, `filter`.
- `legacy_export_analyzer`: export one analyser in the old format.
  Arguments: `analyzerId`, `radixType` (1 bin, 2 dec, 3 hex, 4 ascii).

Gotcha: analyser settings are typed objects, not bare values. For I²C:

```json
{
  "analyzerName": "I2C",
  "settings": {"SDA": {"numberValue": 1}, "SCL": {"numberValue": 0}}
}
```

There is no tool to change the Logic 2 UI or settings, and no trigger on
decoded protocol data. Trigger on a digital edge or pulse instead.

Gotcha: `export_data_table_csv` formats values in the display radix set in
the Logic 2 UI. With ASCII selected, address 0x34 comes out as `"4"`. Set the
radix to hex in Logic 2, or decode the raw edges from `export_raw_data_csv`
yourself. The HIL suite should do the latter, so it doesn't depend on UI
settings.

### Pipeline check (Phase A, 2026-11-25)

With only the Saleae and 3.3 V pull-ups on the bus, `i2cget -y 0 0x34 0x00 w`
over SSH gave START, `0x68` (0x34 + write), NACK, STOP. Logic 2's I²C
analyser and a decode of the raw edges agreed. The read fails at once with a
NACK, as expected with no device present. This proves that capture, decode
and export work end to end.

### Scripted use (HIL test suite)

The HIL suite talks to the MCP server directly: one JSON-RPC `tools/call`
per HTTP POST, using only the Python standard library. A shell equivalent:

```sh
curl -s -X POST http://127.0.0.1:10530 \
  -H 'Content-Type: application/json' \
  -H 'Accept: application/json, text/event-stream' \
  -d '{"jsonrpc":"2.0","id":1,"method":"tools/call",
       "params":{"name":"get_devices","arguments":{}}}'
```

The reply carries the tool's result twice: as JSON text in
`result.content[0].text`, and parsed in `result.structuredContent`.

Checked on 2026-11-29: a scripted timed capture (`start_capture`,
`wait_capture`, `export_raw_data_csv`, `close_capture`) with analog on CH0,
CH1 and CH3 at 781.25 kS/s worked this way.

The MCP server is experimental and Saleae doesn't document its tools, so a
Logic 2 update can change them. The tool list above is from server
`saleae-logic2` 2.4.50.
After updating Logic 2, compare `tools/list` with it before trusting HIL
results.
