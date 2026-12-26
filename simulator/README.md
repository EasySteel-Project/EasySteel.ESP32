# Firmware-backed device simulator

Exercise firmware behavior without an ESP32. This is a Windows console application compiled
from the actual firmware round controller, scoring, sensor queue, button handling,
TCP client, protocol parser/serializer, outgoing queue, and offline result buffer.
Only hardware/platform boundaries are replaced. It does not execute `firmware.bin`.
The simulator is built entirely from this repository; .NET and private application
repositories are not required.

## Start

For packaging, run `program.exe --capabilities` without other options.
It prints `EasySteelSimulator/1 pipe outbox pendingRunId` and exits before
network or storage initialization. The Windows build links its compiler
runtime statically. Give each pipe worker a unique ID and outbox path.
Capture the optional pendingRunId in @state before confirming or discarding.
This identifies a pending official run locally and does not change Protocol v1.

From the firmware repository root, run:

```powershell
.\simulator\start.ps1
```

The launcher builds the simulator with PlatformIO before starting it. Python and
PlatformIO are required; the native MinGW toolchain and ArduinoJson are obtained by
PlatformIO. Use `-NoBuild` only when the existing executable is current. Alternatively:

```powershell
pio run -e simulator
.\.pio\build\simulator\program.exe --server 127.0.0.1 --port 53421
```

Rounds can be operated locally without a server. To exercise network delivery, start
a compatible [Protocol v1](../docs/PROTOCOL.md) server, such as RangeControl, with
result acknowledgement enabled. Use a development database when testing persistence.
For a server running on another machine:

```powershell
.\simulator\start.ps1 -Server 192.168.1.50 -DeviceId sim-lane-1 -Name "SIM Lane 1"
```

The address must be IPv4; DNS is intentionally not used, matching the firmware.
The remote host must accept the configured TCP port. The simulator runs on Windows
independently of the server's operating system or processor architecture.

## Operate

Enter commands in the console; time and network processing continue while typing.

| Command | Action |
| --- | --- |
| `start`, `stop`, `reset` | Short physical button press, using original debounce/state rules |
| `hold start`, `hold stop`, `hold reset` | Keep a button pressed, including combinations |
| `release start`, `release stop`, `release reset`, `release all` | Release one button or all held buttons |
| `hit 0` | Stop plate sensor; targets `1` through `4` are intermediate targets |
| `confirm` | Short Reset in `finished`: queue an official match result or clear a local attempt |
| `discard` | Hold Reset in `finished`: discard without sending a result |
| `penalty` | Short Stop in `finished`: add a penalty using firmware rules |
| `drill` | Enter local Reaction Drill from Standby; Start repeats, Reset exits to Competition |
| `mode 0`, `mode 2` | Compatibility commands for Competition / local Reaction Drill; value 1 is rejected |
| `targets 1..5`, `prep 0..30` | Target count or preparation delay in seconds; Standby only |
| `offline`, `online` | Disconnect or allow automatic reconnection |
| `status` | State, connection, time, misses, penalties, splits, context and outbox |
| `wait 500` | Wait 500 ms before reading another command; the loop keeps running |
| `await running` | Wait for `connected`, `running`, `finished`, `standby` or `drained` (15 s timeout) |
| `help`, `quit` | Command overview or exit |

To open the menu from Standby, enter these commands one per line:

```text
hold stop
hold reset
wait 1600
release all
```

Competition is the startup default. Reaction Drill times stay local: no round
events, official result, or offline result entry is created. Connection status and
previously queued Competition delivery remain active.

Start, wait for `running`, hit intermediate targets, then `hit 0`. The result remains
local until `confirm`. Wait at least 500 ms after a button action before another one
to respect debounce and firmware cooldown. `await connected` waits for Protocol v1
capability negotiation. Match context assignment is a separate step.
The random countdown and 30-second round timeout are the firmware defaults.

After building the simulator, run `.\test\simulator_delivery.ps1` from the firmware
repository root to check negotiation, an incorrect ACK, reconnect and final delivery
against a temporary loopback server. The test uses an in-memory outbox.

With a compatible server running, execute a reproducible clean round:

```powershell
.\simulator\start.ps1 -Script .\simulator\examples\competition.txt
```

Scripts accept one command per line and `#` comments. Errors or unmet `await`
conditions return a nonzero exit code. Use `wait 500` before `confirm` after finishing,
and `await drained` before quitting when delivery must complete. A short Reset confirms
a finished result exactly as on the device; it is not a discard command.

## Local control channel

External frontends can launch `program.exe --pipe` with redirected standard input
and output. Send the same console commands, one per line. The simulator emits
the following records alongside plain diagnostic log lines:

| Prefix | Payload |
| --- | --- |
| `@state` | Schema version 1 JSON every 100 ms with round state, timing, connection, outbox, settings, hit masks and splits |
| `@oled` | Decimal contrast and a Base64-encoded 128×64 framebuffer, separated by a space |
| `@leds` | Six bits in order, starting with the status LED, then the Stop plate and targets 1–4 |
| `@buzzer` | `1` for on or `0` for off |
| `@error` | Recoverable command error |

Read output continuously from startup to capture the boot animation.
Respect `inputBusy` between short button
actions. The firmware controller remains authoritative for all round transitions.

Use either `--pipe` or `--script`. Closing the input pipe terminates the worker.
This interface exists only in the PC simulator and does not change Protocol v1.

## Retained results and limits

By default every process starts with an empty result queue. Confirmed results stay
in RAM for the current session and retry after missing ACKs, including reconnects.
Stopping or restarting discards pending simulated results; existing outbox files
are ignored. Real ESP32 result persistence is unaffected.

For explicit persistence/recovery tests, pass `-Outbox FILE` / `--outbox FILE`.
Only then does the host storage adapter flush and replace a file snapshot, recover
it on restart, and lock it against concurrent use. Invalid storage fails closed.
Use different IDs and files for separate simulated devices in these tests.

Configuration changes are session-only. Unconfirmed rounds are RAM-only, as on the
ESP32. An offline official round requires a previously established match session/context.
Console actions stand in for range-officer actions and produce test results; use a
separate development database on the receiving server.

The simulator does not validate the receiving application's target runtime,
electrical sensors, physical timing accuracy, concurrent interrupts, Wi-Fi behavior,
physical OLED contrast, LED brightness, buzzer sound, flash endurance, OTA/watchdog recovery, or physical power loss.
Those require separate target/runtime or hardware acceptance.
