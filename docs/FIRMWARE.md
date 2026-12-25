# EasySteel ESP32 Firmware

This document describes the design, state machine, and operation of the firmware. For electrical wiring, refer to [HARDWARE.md](HARDWARE.md); for the binding TCP contract, refer to [PROTOCOL.md](PROTOCOL.md).

## 1. System Boundary

The ESP32 is the authoritative system for round state, start signal, timing, hits, misses, penalties, result confirmation, and reset. A connected desktop application may observe events, persist confirmed results, and acknowledge delivery. It must never control or override an active round. A physically released and PIN-paired phone is a separate Solo Training input source: it may request Start, Stop, Reset, and idle mode changes, while the ESP32 validates and executes every transition.

The hardware remains fully operational without Wi-Fi and without a desktop application. Network latency or errors must not block timing.

## 2. Firmware Structure

```text
.
├── include/
│   ├── core/       Round controller, settings, scoring, screen formatting, and menu
│   ├── hardware/   Pins, buttons, sensors, LEDs, buzzer, watchdog, OLED, and NVS
│   └── network/    Wi-Fi, web/OTA, TCP protocol, and queues
├── src/
│   ├── main.cpp
│   ├── core/
│   ├── hardware/
│   └── network/
├── test/           Native Unity tests and hardware mocks
├── docs/
└── platformio.ini
```

The firmware and simulator each own one [RoundSettings](../include/core/round_settings.h)
instance for the lifetime of the controller. The controller loads it at boot
and passes it to the menu during edits. The menu calls back after a successful
outbox clear. Scoring and settings depend on [domain limits](../include/core/domain_limits.h)
without Arduino headers. [GPIO assignments](../include/hardware/hw_pins.h) and
[network defaults](../include/network/network_defaults.h) belong to their adapters.
Protocol tests serialize directly to a fixed buffer without a WiFiClient.

| Module | Responsibility |
|---|---|
| [`round_controller`](../src/core/round_controller.cpp) | Round lifecycle, physical user inputs, hit processing, result scoring, and display scheduling |
| [RoundGestures](../include/core/round_gestures.h) | Menu chord, short and long presses, discard warning and cancellation |
| [StandbyScreensaver](../include/core/standby_screensaver.h) | Standby inactivity, display sleep and wake |
| [Result outbox](../src/core/result_outbox.cpp) | Assign a run ID and persist a physically confirmed result with ordered hits, including while offline |
| [`round_display`](../src/core/round_display.cpp) | Round screen formatting, localized text, and display driver calls |
| [`round_state`](../src/core/round_state.cpp) | Pure, natively testable state transitions including false-start handling |
| [`scoring_rules`](../src/core/scoring_rules.cpp) | Target selection and calculation of missing intermediate plates |
| [`round_result`](../src/core/round_result.cpp) | Strictly single-consumption confirmed or discarded round results |
| [`training_result`](../src/core/training_result.cpp) | Stable volatile snapshots for non-authoritative phone-local Solo Training history |
| [`sensor_isr`](../src/hardware/sensor_isr.cpp) | Hardware interrupts, debounce, crosstalk suppression, and chronological hit FIFO |
| [`display`](../src/hardware/display.cpp) | SH1106 OLED rendering, split views, menu UI, and screensaver |
| [`network`](../src/network/network.cpp) | Wi-Fi operational modes and coordination of HTTP, OTA, and TCP |
| [`remote_control`](../src/network/remote_control.cpp) | Physical PIN release, one-phone session, PC priority, timeouts, and bounded command slot |
| [`tcp_client`](../src/network/tcp_client.cpp) | Non-blocking event transmission, reconnection, and result ACK handling |
| [`storage`](../src/hardware/storage.cpp) | Persistent device configuration in ESP32 Preferences/NVS |

## 3. Round State Machine

```mermaid
stateDiagram-v2
    [*] --> STANDBY
    STANDBY --> DELAY : Start Button / paired phone
    STANDBY --> MENU : Stop + Reset (1.5 s)
    DELAY --> RUNNING : Random delay elapsed
    DELAY --> FALSE_START : Sensor hit before start signal
    DELAY --> STANDBY : Stop or Reset input
    FALSE_START --> STANDBY : 1.2 s elapsed or Reset
    RUNNING --> FINISHED : Mode condition, Stop, or timeout
    RUNNING --> STANDBY : Reset input
    FINISHED --> STANDBY : Confirm result or Discard
    MENU --> STANDBY : Exit menu
```

### STANDBY

- Displays device / stage name, active round mode, ready status, and last round / reaction time. Network and IP diagnostics are available via the menu (**Menu → Network** / **Menu → Info**).
- The controller selects when to redraw and passes the current values to the renderer. The renderer formats text in fixed-size buffers. Physical confirmation, discard, and result submission stay in the controller.
- Start initiates a random countdown delay between 1.0 and 4.0 seconds. A simultaneous or held Stop or Reset takes priority over Start.
- A paired Solo Training phone may select the round mode or request Start. Start from `FINISHED` discards the pending official result and immediately begins the next local training run.
- Holding Stop and Reset together for 1.5 seconds opens the configuration menu (Target count, Round mode, Preparation delay, Screensaver timeout, Language).
- The screensaver dims the OLED after inactivity without disconnecting Wi-Fi or TCP.

### DELAY and FALSE_START

- Total delay comprises an optional configurable **Preparation Delay** (0–30 s, default disabled/0 s) followed by the standard random standby window (1.0–4.0 s).
- Standby shows the configured preparation time as `+Ns` when enabled. The buzzer clicks at the beginning of preparation and then at 200 ms intervals. No further clicks are scheduled during the random window.
- During the Preparation Delay, the device display and phone dashboard count down remaining seconds ("Start in X s..."), and spurious target vibrations or movement are cleanly discarded so the shooter can assume the "Ready" position without risk of a false start.
- The ISR ignores preparation signals before applying debounce. The random standby window begins at the scheduled end of preparation, even if the display updates later.
- A hit on an active sensor during the random standby window triggers `FALSE_START`, plays an alert tone, and shows `FALSE START` on the display.
- After 1.2 seconds, the device returns automatically to `STANDBY`.
- Pressing Stop or Reset aborts the countdown; Reset also immediately terminates the false-start screen.

### RUNNING

- The display presents running time, progress bar, hit count, and target matrix.
- Green (Start) or Red (Stop) manually stops the round.
- Black (Reset) discards the active round and emits a `reset` event.
- The round ends automatically upon reaching the 30.0-second timeout.
- A sensor queue overflow invalidates the round; the firmware discards it and emits a `reset` event.

### FINISHED

The result remains strictly on the device for inspection by the Range Officer:

- Green short: Cycle through total time and chronological split times.
- Green long: Return to overall time view.
- Red short: Increment penalties (+3.0s per miss/penalty); rolls over back to minimum miss count after 10.
- Red long: Reset penalties to the automatically evaluated miss count.
- Black tap (release before 500 ms): Commit and confirm the result, emitting exactly one `end` protocol event. This also applies in the split view.
- Black hold: At 500 ms, show a discard warning. Releasing before 1500 ms cancels the gesture and keeps the pending result; it never confirms it. Holding for 1500 ms discards the result without scoring and emits a `reset` event. Other result controls are ignored while Reset is held.
- In local Reaction Drill, Green starts the next attempt; Reset exits to Competition. No round telemetry, phone training result or official result is published or queued.

The displayed result time (including penalties) is capped at 30.0 seconds. An unconfirmed result remains visible in `FINISHED` until physical confirmation or discard; the screensaver only applies in `STANDBY`.

For a Competition round started while a Solo Training phone is paired, the ESP32 publishes a stable volatile training result ID with raw/final time, mode, misses, hit mask, and chronological splits. It exposes the most recent four results in order, even if the phone misses a poll. The phone stores one entry per ID in LocalStorage. Physical penalty corrections update that entry in place, preserving its original timestamp and selected stage. An explicitly deleted entry is not restored by polling. Mobile Start begins the next run, and mobile Reset returns to `STANDBY`; neither action submits the pending result to the official result outbox.

## 4. Competition and local Reaction Drill

### Menu editing and maintenance

Open the menu from Standby by holding Stop and Reset together for 1.5 seconds, then release both buttons. Start moves up/increases values; Stop moves down/decreases values.
In a value editor, a short Reset applies and persists the value. Holding Reset for one second cancels that edit and restores the value captured on entry, including a language preview. Previously applied values remain saved. Elsewhere, a one-second Reset returns to the parent menu; at the main menu it exits.
The 128 x 64 display reserves separate rows for the value, the cancellation hint and the apply action. Result footers explicitly say Confirm, including the split view.
Clear Outbox is under Maintenance, separate from Hardware Test. Selecting it opens a confirmation that states that unsent results will be deleted and shows their count. Start confirms; Stop or Reset cancels. Clearing also removes the match context.
After physical confirmation in FINISHED, the controller passes the frozen result,
context and hits directly to the result outbox. Failed storage leaves the result
pending. The TCP client reads queued results for delivery and handles retries
and acknowledgements. It never initiates a result commit.

The pending-transfer status uses `To send: N/20` (`Noch senden: N/20` in German). It counts confirmed queued results still awaiting the PC's durable acknowledgement; a TCP connection alone does not establish delivery.

### Modes

Competition is the startup default, regardless of previously saved mode settings.
There is no mode selector. The first main-menu action enters Reaction Drill from
Standby; Reset returns to Competition, including from the paired phone while the
drill is idle. All Targets has been removed.
Mode values remain 0 and 2 internally; value 1 is rejected.
Connection status, heartbeat and delivery of previously confirmed Competition
results remain active during a drill. The match context is preserved.

| Mode | Completion Condition | Scoring Rules |
|---|---|---|
| Competition (*Wettkampf*) | First hit on Stop Plate or manual stop | Missing configured intermediate targets are scored as misses (+3.0s each) |
| Reaction Drill | First hit on any connected sensor | Reaction time to first hit, zero misses |

Sensor index `0` is always the Stop Plate. With a target count of `5`, indices `1` through `4` are intermediate plates. Hits on unconfigured targets are ignored outside Reaction Drill mode. The controller scores only chronologically consumed hits up to the first valid finishing hit, excluding queued later hits. Hits after the 30-second limit are excluded; raw and final times remain bounded.

## 5. Hit Detection & ISR Architecture

All five target sensors are driven by hardware `RISING` interrupts. The ISR performs strictly bounded, time-critical tasks in IRAM:

1. Validate round state, active target range and preparation time. Competition uses configured targets. Reaction Drill and hardware tests use all five sensors.
2. Ignore duplicate intermediate target hits outside test mode.
3. Apply 50 ms per-target debouncing.
4. Apply 25 ms global crosstalk lockout across all sensors.
5. Push the target index and `millis()` timestamp into a static 16-entry FIFO queue protected by a critical section. A timestamp or split of zero is valid.

The main loop drains events chronologically and handles LEDs, buzzer patterns, display updates, scoring, and TCP serialization. Buffer overflow, dropped hits, and queue access are handled deterministically; display, logging, and networking never run in the ISR.

## 6. Networking, Web Portal & OTA

### Operational Modes

- **STA** uses saved credentials. If the router is unavailable for 10 seconds at boot, the timer enters Standby and keeps Wi-Fi enabled. Outside maintenance, the firmware can retry in Standby, in the menu and during Finished review. If an association has no IPv4 address after 20 seconds, the firmware waits for one of those same states outside maintenance before restarting the association. Once the device has an IPv4 address, it starts the web portal and TCP client.
- **AP+STA provisioning** starts the `EasySteel_XXXX` setup portal when no credentials are stored or the user selects Wi-Fi setup. WPS allows up to 120 seconds for pairing and another 20 seconds for an IP address. Failure returns to the portal and preserves the previous credentials.
- **Manual offline mode** disables Wi-Fi and scheduled retries until the next manual connection or reboot. Press Stop during a connection attempt or exit setup to enter this mode. Exiting setup also cancels pending and active WPS requests.

The serial log distinguishes a WLAN disconnect (`[WIFI] Disconnected` with the driver reason), an IP timeout, and a TCP heartbeat timeout. The firmware disables Arduino's recurring auto-reconnect. The bundled Arduino core can still retry the first unintentional disconnect once.

The default TCP port is `53421`. Event framing and delivery semantics are detailed in [PROTOCOL.md](PROTOCOL.md).

### Mobile Solo Training

1. In `STANDBY`, open **Menu → Phone Training** on the ESP32.
2. The OLED displays a four-digit PIN for 60 seconds.
3. Enter the PIN on the training dashboard. Five invalid attempts close the pairing window.
4. Exactly one phone receives a RAM-only session token. Dashboard polling renews the 30-second inactivity lease.
5. Physical input clears any queued phone command. A desktop connection revokes the phone immediately; a new physical release is required after disconnect.

The dashboard exposes Start in `STANDBY` and `FINISHED`, Stop in `DELAY` and `RUNNING`, Reset in `DELAY`, `RUNNING`, and `FINISHED`, and mode selection as well as preparation delay only in `STANDBY`. HTTP handlers validate and enqueue one bounded command; the normal round-controller tick performs the action. During `DELAY`, the ESP32 reports its stable countdown ID, remaining preparation time, and start delay remaining. The phone keeps the normal 200 ms polling rate and continuously updates an EWMA estimate of half the HTTP round-trip time from every successful state response. Each `DELAY` response reschedules the enabled **Beep** with the latest estimate. Network asymmetry and browser scheduling may still introduce jitter, so the ESP32 buzzer defines the actual start signal.

### Transmission & Queue Reliability

- Live events use a bounded static outgoing queue (16 messages) and are discarded if disconnected. TCP receive processing consumes at most 512 bytes per tick, preserving partial frames for the next tick. Protocol JSON parsing and serialization share an 8 KiB fixed arena on the main loop; exhaustion fails the operation without falling back to heap allocation.
- Confirmed results use a 20-entry RAM working set backed by one versioned, CRC32-checked NVS blob (`es_outbox/snapshot`). All persisted integers have fixed-width little-endian encoding.
- Physical confirmation is accepted only after the snapshot commit succeeds. Failure keeps the result pending and displays a storage warning; keep the device powered and record the result before servicing storage.
- Boot restores retained results even without Wi-Fi. A full outbox blocks new official rounds instead of replacing an old result. Solo Training remains independent.
- Standby shows the retained result count. Full/error warnings and pending results suppress the screensaver.
- The timer reports a connected server only after Protocol v1 ACK negotiation. Only the initial `online` frame may be sent before negotiation.
- Device names must fit 31 printable UTF-8 bytes. If a previously saved name is invalid, the timer uses its device ID until the name is corrected.
- The server address and port cannot change while results remain or storage is unavailable. A successful endpoint change clears the previous match context.
- Clear Outbox disconnects TCP before erasing retained results. It cannot retract bytes already delivered to the socket.
- A record that fails protocol validation inside an otherwise intact snapshot stays in the outbox and counts toward capacity. The timer logs the problem at boot and delivers the remaining valid results in order. Preserve the snapshot for inspection before any manual clear.
- ACK reception changes only RAM state. The next network tick in `STANDBY` or `FINISHED` commits removal; `DELAY`, `RUNNING`, and all other states perform no outbox flash writes. Failed writes latch a storage fault until restart, preserving the prior RAM state and avoiding further writes after an uncertain commit.
- Invalid, incompatible, or unreadable snapshots are never automatically erased. Such failures block official starts and require storage service. Partition erasure and unrecoverable flash damage cannot be repaired by this mechanism.
- The network loop executes at most one non-blocking socket write (`MSG_DONTWAIT`) per tick, preventing watchdog stalls.

### Security & OTA Updates

- The provisioning portal is accessible only on the password-protected SoftAP.
- Browser OTA is disabled during provisioning.
- In Station mode, settings and browser OTA require HTTP Basic Authentication (`admin` + device password). The password is generated from the ESP32 RNG with the radio enabled and persisted in `security/password`. It is also used for the SoftAP and Arduino OTA. View it on the physical device under Network > Password; hold Reset to return. Wi-Fi and device-setting resets preserve it.
- Upgrading from MAC-derived credentials generates a new 16-character random hexadecimal password on first boot. The previous password stops working after that boot. If credential storage cannot be opened, committed, or validated, network administration remains disabled; no temporary or predictable fallback password is used.
- Solo Training control requires physical four-digit PIN release plus a strong volatile session token; the token is accepted from exactly one phone and is never stored in NVS.
- OTA requires an idle controller in `STANDBY` and an empty, healthy result outbox. [OTA preparation](PROTOCOL.md#firmware-package-and-desktop-ota) ensures older firmware can read the empty outbox and Wi-Fi settings.
- The update handler restores the task watchdog after completion or failure. Sensor interrupts remain disabled in Standby until the controller starts the next countdown.

Basic authentication is intended for a trusted range network. Signed binaries are recommended for high-security environments.

## 7. Persistent Configuration (NVS)

| Namespace | Key | Description |
|---|---|---|
| `wifi` | `credentials` | One record containing the SSID byte length, SSID and password. New settings replace the pair in one commit. |
| `wifi` | `ssid`, `pass` | Legacy keys used when `credentials` is absent. OTA preparation writes and verifies these keys before removing the combined record. |
| `device` | `name`, `serverIp`, `port` | Device name and desktop TCP endpoint |
| `easysteel` | `targets` | Configured target plate count |
| `easysteel` | `require_all` | Legacy setting; no longer used by the controller |
| `easysteel` | `game_mode` | Legacy key; ignored at startup and no longer written by the controller |
| `security` | `password` | Persistent randomly generated device password |
| `easysteel` | `screensaver` | Standby OLED timeout in minutes |

The legacy `game_mode` key may remain in NVS, but Competition is always selected at startup.

Holding the Reset button for 2.0 seconds during boot clears Wi-Fi credentials only; device settings and target configurations are preserved.

## 8. Core Constants

| Constant | Value | Source |
|---|---:|---|
| `ROUND_TIMEOUT_MS` | 30,000 ms | [`domain_limits.h`](../include/core/domain_limits.h) |
| `START_DELAY_MIN_MS` | 1,000 ms | `domain_limits.h` |
| `START_DELAY_MAX_MS` | 4,001 ms, exclusive | `domain_limits.h` |
| `FALSE_START_DISPLAY_MS` | 1,200 ms | [`round_state.h`](../include/core/round_state.h) |
| `SENSOR_DEBOUNCE_DELAY_MS` | 50 ms | `domain_limits.h` |
| `GLOBAL_CROSSTALK_LIMIT_MS` | 25 ms | `domain_limits.h` |
| `MENU_HOLD_MS` | 1,500 ms | `domain_limits.h` |
| `WIFI_CONNECT_TIMEOUT_MS` | 10,000 ms | `network_defaults.h` |
| Wi-Fi retry interval | 5,000 ms minimum in Standby, Menu or Finished outside maintenance | `wifi_manager.cpp`, `wifi_reconnect_policy.h` |
| `IP_TIMEOUT_MS` | 20,000 ms | `wifi_manager.cpp` |
| `WPS_PAIRING_TIMEOUT_MS` | 120,000 ms | `wifi_manager.cpp` |
| Heartbeat Interval | 10,000 ms | [`tcp_client.cpp`](../src/network/tcp_client.cpp) |
| TCP reconnect retry | 3,000 ms in Standby, Menu or Finished for an existing match. Non-blocking attempts expire after 3,000 ms. | `tcp_client.cpp`, `tcp_connect_attempt.h` |

## 9. Build & Quality Assurance

Run from the repository root:

```powershell
pio test -e native
node --test test/web_training_history.test.cjs test/web_training_dashboard.test.cjs
pio run -e esp32dev
pio check -e esp32dev --skip-packages
```

The JavaScript history tests require Node.js 18 or later.

The controller integration suite uses the real controller, menu, button, sensor, scoring, and storage code with fake network/display boundaries. It covers queued hits beyond the stop plate, local drill entry/repetition/exit without result submission, result retention and physical discard, failed confirmation, penalty correction, time limits, and boot/menu persistence.

Native test suites verify button debouncing, sensor ISR queueing, chronological ordering, round state transitions, miss calculations, single-consumption results, persistent storage, protocol serialization, live queues, and the result outbox.

The outbox tests additionally inject failed writes/commits/reads, uncertain commit completion, corrupt snapshots, reboot before ACK cleanup, full capacity, and ring wrap. These host tests verify application recovery logic using an NVS test double; actual flash power-cut behavior and OLED rendering still require hardware qualification. Cut power before/during/after physical confirmation and ACK cleanup, then compare restored run IDs and payloads against RangeControl's durable records. Only a successful confirmation commit promises local retention; an interrupted/failed confirmation must not be reported as accepted.

Compiled firmware binaries are output to `.pio/build/esp32dev/firmware.bin`.

## Runtime verification after HTTP migration

Capture the serial log at 115200 baud with `pio device monitor` during the hardware soak test. The firmware prints `[BOOT] Reset reason` and emits a `[HEALTH]` line in Standby at most once per minute. The line includes current free internal heap (`heap`), the internal heap low-water mark since boot (`minHeap`), and the largest free internal heap block (`largest`), all in bytes. It also reports the maximum loop gap and loop stack high-water mark. Compare `heap` and `largest` after each web load cycle.

Before pilot use, exercise phone pairing and all actions, repeated page loads, slow and incomplete request bodies, background/sleep transitions, multiple browsers, and PC connection/revocation. Compare physical start-to-hit measurements with and without HTTP traffic. Verify browser and Arduino OTA success, rejection during an active round, interrupted uploads, reservation expiry, and subsequent normal physical operation. Confirm AP scanning, credential saving, WPS, and AP/STA switching as well.

The phone keeps the existing 30-second inactive-session expiry. Network errors are visible, requests have finite timeouts, and action requests are never automatically retried. Settings with hostnames or malformed server IP addresses must be corrected to numeric IPv4 addresses.
