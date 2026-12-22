# EasySteel ESP32 Firmware

EasySteel is the standalone firmware for an ESP32-based Steel Challenge timer and target controller. The Windows match-management application is maintained separately and communicates with the device through newline-terminated JSON over TCP.

The ESP32 is the authoritative system for round state, timing, hits, penalties, confirmation, and reset. A connected desktop application may display and persist device events and provide match context, but it must not control or override a round. The timer remains fully usable without a PC connection. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Features

- Five interrupt-driven target inputs with debounce and global crosstalk suppression
- Competition by default and directly accessible local Reaction Drill
- [Mobile Solo Training](docs/FIRMWARE.md#mobile-solo-training) with a PIN-paired phone dashboard
- Physical start, stop, and reset controls for range officers
- SH1106 OLED, target LEDs, status LED, and non-blocking buzzer patterns
- Wi-Fi provisioning, offline operation, WPS, and authenticated OTA updates
- Non-blocking TCP delivery with a bounded static live-event queue and retained final-result outbox
- Native PlatformIO tests for timing drivers, storage, result handling, buffering, and protocol serialization
- [Firmware-backed Windows simulator](simulator/README.md) for RangeControl development without an ESP32

## Repository layout

```text
.
├── include/            Public headers grouped by core, hardware, and network
├── src/                Firmware implementations and Arduino entry point
├── simulator/          Windows host, hardware adapters and console launcher
├── test/               Native Unity tests and hardware mocks
├── docs/               Architecture, hardware, firmware, and release documentation
├── platformio.ini      Pinned build and test environments
└── extra_script.py     PlatformIO build metadata helper
```

Documentation:

- **Firmware behavior and operation:** [docs/FIRMWARE.md](docs/FIRMWARE.md)
- **Hardware specification and wiring:** [docs/HARDWARE.md](docs/HARDWARE.md)
- **TCP Protocol v1:** [docs/PROTOCOL.md](docs/PROTOCOL.md)
- **System authority and boundaries:** [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- **Release process:** [docs/RELEASES.md](docs/RELEASES.md)
- [Licensing](LICENSES.md)
- [EasySteel name and logo policy](TRADEMARKS.md)
- [Third-party notices and audit status](THIRD_PARTY_NOTICES.md)

## Project status and contribution

EasySteel is in pre-release development. It is not a safety interlock and must not be the sole safety measure on a shooting range. Firmware, documentation, and future hardware design source use the copyleft licensing model described in [LICENSES.md](LICENSES.md). The complete manufacturing-ready hardware-design package is still pending before the first public release.

Contribution and security-reporting rules are documented in [CONTRIBUTING.md](CONTRIBUTING.md) and [SECURITY.md](SECURITY.md).

## Supported reference hardware

- ESP32 DevKit/NodeMCU-compatible 30-pin board using the pin map in `include/hardware/hw_pins.h`
- Five LM393-based target sensor modules through 5 V to 3.3 V level conversion
- SH1106 128×64 I2C OLED at address `0x3C`
- Three active-low physical buttons
- ULN2803A-driven target LEDs and active 5 V buzzer

The exact electrical design and mandatory commissioning checks are defined in [docs/HARDWARE.md](docs/HARDWARE.md). Do not build from an older simplified wiring image.

## Build and test

Prerequisites are Python 3.12 and PlatformIO 6.1.18:

```powershell
python -m pip install "platformio==6.1.18"
```

Run from the repository root:

```powershell
pio test -e native
pio run -e esp32dev
pio check -e esp32dev --skip-packages
```

Upload over USB with `pio run -e esp32dev -t upload`. The resulting browser-OTA image is `.pio/build/esp32dev/firmware.bin`.

Machine-specific ports and OTA addresses belong in the ignored `platformio.local.ini`:

```ini
[env:esp32dev]
upload_port = COM7
monitor_port = COM7

[env:esp32dev_ota]
upload_port = 192.168.0.101
```

## Mobile Solo Training

With the desktop disconnected, open **Menu → Phone Training** in Standby.
Enter the four-digit OLED PIN on the phone dashboard within 60 seconds.
One paired phone can request Start, Stop and Reset. Mode and Prep Delay can
only be changed in Standby. The ESP32 validates each request and its buzzer
defines the start signal. A desktop connection revokes phone control.

The dashboard can keep Competition attempts in browser storage when available.
Phone controls cannot submit an official result. Reaction Drill stays local to the timer.

## Result lifecycle

For an official Competition round with a server connection or retained match
session, the device enters `FINISHED` before submitting a result so the range officer can review splits and penalties:

- Reset tap (under 0.5 seconds): confirm and submit exactly one `end` event, also from the split view
- Reset hold: show a discard warning after 0.5 seconds; release to cancel, or keep holding for 1.5 seconds to discard and submit `reset`

Outside a match session, a short Reset clears a finished local attempt without
adding it to the official outbox. In Reaction Drill, Start repeats the attempt
and Reset returns to Competition.

## TCP protocol

Firmware events are UTF-8 JSON objects terminated by `\n`. Protocol version 1 includes `protocolVersion` on every event and `runId` on final results.

The complete field, event, compatibility, and delivery contract is documented in [docs/PROTOCOL.md](docs/PROTOCOL.md).

```json
{"protocolVersion":1,"deviceId":"EasySteel_6134","deviceName":"Lane 1","event":"end","timeMs":4250,"targetCount":5,"runId":"91af20c3-7","rawTimeMs":1250,"missCount":1,"penaltyCount":1,"penaltyTimeMs":3000}
```

Every protocol v1 server must reply within one second after connection:

```json
{"protocolVersion":1,"event":"capabilities","resultAck":true}
```

The firmware commits each physically confirmed result to its persistent outbox before accepting the confirmation, and retains it until acknowledgement:

```json
{"protocolVersion":1,"event":"ack","runId":"91af20c3-7"}
```

Missing or incompatible capability negotiation closes the connection; queued results remain available for the next reconnect. Desktop applications should ignore unknown JSON properties.

The result outbox holds at most 20 entries in a versioned, CRC-checked NVS snapshot. Missing acknowledgements trigger retransmission after three seconds. On reboot, retained results are replayed with their original run IDs and result fields. A full outbox blocks new official rounds instead of evicting results. Standby displays the pending ACK count; storage errors block official starts and remain visible. A failed confirmation keeps the result pending: keep the device powered and record the displayed result before servicing storage.

Capabilities and acknowledgements affect delivery only. They never transfer round control to the server.

Live events use a bounded static queue. The network tick performs at most one non-blocking socket write per iteration. The outbox can commit to NVS at initialization, at physical confirmation in `FINISHED`, when retiring ACKed results in `STANDBY` or `FINISHED`, during OTA preparation or after a confirmed manual clear. Active rounds never write the outbox to flash. A restart before an ACK is durably retired can replay an already-stored result, so the server must still handle duplicates idempotently. Flash failure, partition erasure, and power loss before a successful confirmation commit remain outside the recovery guarantee. Host tests do not replace hardware power-cut qualification.

## Web and OTA security

- The provisioning portal is available only on the password-protected device access point.
- Browser OTA is disabled during provisioning.
- Settings and browser OTA in station mode use HTTP Basic authentication: user `admin` and the random device password shown during provisioning or under Network > Password on the physical device. Arduino OTA uses the same password. On the first boot after upgrading from MAC-derived credentials, a new password is generated and retained across Wi-Fi/settings resets.
- OTA requires an idle controller and an empty, healthy outbox. [OTA preparation](docs/PROTOCOL.md#firmware-package-and-desktop-ota) preserves compatibility with earlier outbox and Wi-Fi formats. USB flashing skips this step.
- OTA failure and abort paths restore the watchdog state.

Basic authentication is intended for a trusted range LAN. Signed firmware is recommended for deployments with stronger security requirements.

## Development rules

- English for code, comments, identifiers, and commits
- Conventional Commits
- No heap allocation or blocking delays in active timing loops
- Keep ISRs short and use the chronological static hit queue
- Add or update native tests for behavioral changes
