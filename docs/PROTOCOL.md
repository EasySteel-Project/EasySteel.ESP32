# EasySteel TCP Protocol v1

This document is the binding integration contract between EasySteel ESP32 firmware and RangeControl. Protocol v1 has no compatibility obligation to earlier development snapshots. The ESP32 remains authoritative for the complete round lifecycle and every value that affects a score.

## 1. Transport and framing

- The ESP32 is a TCP client. RangeControl is the TCP server.
- Default TCP port: `53421`.
- Each frame contains exactly one UTF-8 encoded JSON object followed by `\n`.
- Receivers also accept `\r\n`; the optional `\r` is delimiter data, not JSON payload.
- The JSON payload may contain at most **1022 UTF-8 bytes** in either direction.
- A frame may therefore contain at most **1023 bytes**, including `\n` but excluding an optional `\r`.
- Empty lines are ignored.
- Invalid UTF-8, invalid JSON, oversized frames, duplicate JSON properties, and messages that violate this contract are discarded as a complete frame.
- After an oversized frame begins, all bytes are discarded through the next `\n`.
- JSON property order is not significant.
- Unknown properties are ignored.
- Top-level JSON property names are unescaped 1–31 byte identifiers using the identifier character set below; duplicate top-level property names are invalid.

The terminating null byte used by C/C++ buffers is never transmitted and is not part of the protocol limit.

## 2. Security boundary

Protocol v1 does not provide encryption, peer authentication, or cryptographic message integrity. It is intended for a trusted and isolated range LAN.

- `deviceId` identifies a configured device but is not an authentication credential.
- RangeControl should maintain an allow-list that maps expected `deviceId` values to lanes.
- Untrusted clients must never be allowed to submit official results.
- Network-provided match context is display and correlation metadata only. It cannot change timing, hits, penalties, confirmation, reset, or any other round state.
- Deployments requiring an untrusted network must add a secure tunnel or a future authenticated protocol version.

## 3. Common envelope

Every message in both directions contains:

| Field | Type | Rule |
|---|---|---|
| `protocolVersion` | Integer | Required and exactly `1` |
| `event` | String | Required event discriminator; 1–31 ASCII bytes |

Event and identifier strings use only `A-Z`, `a-z`, `0-9`, `_`, `-`, `.`, and `:` unless a field explicitly permits display text.

Messages with a missing or unsupported `protocolVersion` are discarded. Within a connection, unknown v1 events are ignored by the ESP32 and may be surfaced as unknown events by RangeControl.

## 4. Device-to-server events

Every ESP32 event additionally contains:

| Field | Type | Rule |
|---|---|---|
| `deviceId` | String | Required stable device identifier; 1–31 identifier bytes |
| `deviceName` | String | Required printable UTF-8 display name; 1–31 bytes; no control characters |
| `firmwareBuild` | String | UTC build timestamp, `YYYY-MM-DDTHH:mm:ssZ`; emitted on every event by current firmware and simulator; optional for older senders |
| `firmwareTarget` | String | `esp32dev` on physical timers, `simulator` on the host simulator; optional for older senders |
| `timeMs` | Integer | Required, `0`–`30000`; event-specific meaning below |
| `targetCount` | Integer | Required, `1`–`5`, including the Stop plate |

### Event catalogue

`firmwareBuild` is generated automatically at build time, independently of
`protocolVersion`. It identifies the sending binary, including when that binary
replays an older result from its outbox. RangeControl excludes this metadata from
canonical result identity (including `firmwareTarget`) so a firmware update does not cause divergent duplicates.
The lane setup displays the latest live build timestamp in UTC; legacy senders
without the field appear as **Nicht gemeldet**.

| Event | Additional fields | `timeMs` | Delivery class |
|---|---|---|---|
| `online` | None | `0` | Live, best effort |
| `start_pressed` | None | `0` | Live, best effort |
| `start` | None | `0` | Live, best effort |
| `hit` | `target` | Split time since the start signal | Live, best effort |
| `end` | Result fields below | Final scored time | Reliable result outbox |
| `reset` | None | `0` | Live, best effort |
| `settings_changed` | None | `0` | Live, best effort |
| `pong` | `sequence` | `0` | Control response to a server `ping` |
| `device_status` | `state`, `contextId`, `stage`, `requestId` | `0` | Live snapshot, repeated at least every second when queue capacity permits |

For `hit`, `target` is required and must be in the range `0 <= target < targetCount`. Target `0` is the Stop plate.

### Live readiness and context confirmation

`device_status` reports `state` as `standby` (the controller accepts context changes)
or `busy` (all other states, including an unconfirmed result). Required `contextId`
and `stage` fields contain the device's current context, with the same limits and
paired-empty clearing rule as `match_info`. Required `requestId` echoes the most
recently accepted context request, or is empty if the context had no request ID.
A snapshot is scheduled after capability
negotiation, acceptance of `match_info`, readiness changes, and every second.
Snapshots are best effort, never persisted or replayed from the result outbox.

Firmware with live result correlation also sends `pendingRunId`. It is empty
unless an official result awaits physical confirmation. A snapshot with a pending
result includes `finishedRawTimeMs`, including zero when measured, while the
envelope's `timeMs` stays zero. The same run ID identifies the confirmed `end`
event. This lets a receiver freeze the live clock and distinguish a current
result from delayed delivery in the same context. The fields are optional in
Protocol v1 and do not change durable ACK handling.

RangeControl may queue the next selection locally while busy or disconnected. It
sends `match_info` only after a live `standby` snapshot and retries on subsequent
standby snapshots until the reported context, stage, and request ID match the queued
selection. Each new selection has a new ID; retries retain it, so delayed snapshots
cannot confirm a superseded request even when selecting the same shooter again.
Only that matching device snapshot confirms the active shooter; writing a command
to TCP is not acceptance. A Start racing with transmission can cause rejection;
the pending selection then waits until the device returns to Standby. No network
message confirms, discards, resets, or starts a round. Old `end` outbox replays and
`reset` events must not be used as current readiness evidence.

Older v1 receivers may ignore this new event. The automatic training workflow
requires updated firmware/simulator and RangeControl together; older firmware
cannot confirm a selection, so it remains pending. Competitor names are still
resolved locally in RangeControl and are not added to the OLED protocol.

### Confirmed result event

An `end` event is created only after physical Range Officer confirmation. It contains:

| Field | Type | Rule |
|---|---|---|
| `runId` | String | Required; 1–32 identifier bytes. Firmware emits 32 lowercase hexadecimal bytes generated from 128 random bits for every result; unique across device reboots |
| `rawTimeMs` | Integer | Required raw stopped time before penalties |
| `missCount` | Integer | Required automatically calculated misses, `0`–`targetCount - 1` |
| `penaltyCount` | Integer | Required total confirmed 3-second penalty units, `missCount`–`10` |
| `penaltyTimeMs` | Integer | Required penalty time actually applied after the 30-second cap |
| `contextId` | String | Optional unchanged match context; 1–47 identifier bytes |

The following invariants are binding:

```text
timeMs = min(rawTimeMs + penaltyCount * 3000, 30000)
penaltyTimeMs = timeMs - rawTimeMs
0 <= missCount <= penaltyCount <= 10
```

`missCount` records the automatically calculated minimum. Additional confirmed penalty units are represented by `penaltyCount - missCount`.

Example:

```json
{"protocolVersion":1,"deviceId":"EasySteel_6134","deviceName":"Lane 1","event":"end","timeMs":7250,"targetCount":5,"runId":"91af20c3-7","rawTimeMs":1250,"missCount":1,"penaltyCount":2,"penaltyTimeMs":6000,"contextId":"match-17:stage-3"}
```

New firmware includes an optional `hits` array in each confirmed result, in chronological sensor order:

```json
"hits":[{"target":1,"timeMs":400},{"target":2,"timeMs":800},{"target":0,"timeMs":1250}]
```

Each entry contains a required integer `target` (`0` to `targetCount - 1`) and
`timeMs` (elapsed milliseconds from the start signal, not a delta). Targets are
not required to be unique (older firmware could record repeated Stop plate hits); times
are nondecreasing and range from `0` to `30000`. The array contains at most 16
entries, matching the firmware recorder. A manual stop or timeout can retain hits
after the Stop plate time used as `rawTimeMs`. Split deltas are derived from consecutive entries.
Missing `hits` on older stored results means unavailable detail, never zero times.
Live `hit` events remain best effort; confirmed `hits` survive reconnects and reboot
in the result outbox and are stored in the immutable audit payload before ACK.
Hit differences for the same result key are divergent duplicates and receive no ACK.

Deploy the updated RangeControl/LaneMonitor together with firmware or simulator:
older receivers enforce the previous 382-byte limit and may reject extended results.
The outbox reads fixed-size version 1 and 2 snapshots and compact version 3
snapshots. Version 1 has no hit details. Loading an existing snapshot leaves it
unchanged. Normal commits write version 3 with one record per retained result.
Older readers cannot load version 3, even when it contains zero results.
Use the OTA preparation procedure below for downgrades.

The durable idempotency key used by RangeControl is the pair `(deviceId, runId)`. `runId` must never be reused by a device, including after a reboot.

## 5. Server-to-device messages

### Capability negotiation

RangeControl sends the following message immediately after accepting a connection:

```json
{"protocolVersion":1,"event":"capabilities","resultAck":true}
```

`resultAck` is required and must be exactly `true`. The first valid `capabilities` message must arrive within 10 seconds. Missing, false, late, or repeated capability negotiation closes the connection and preserves all queued results for a later reconnect.

### Result acknowledgement

RangeControl sends an ACK only after an `end` result has been durably stored or recognized as an identical duplicate:

```json
{"protocolVersion":1,"event":"ack","runId":"91af20c3-7"}
```

`runId` is required and must exactly match the oldest retained result. Unknown or out-of-order ACKs are ignored.

### Liveness ping

After receiving `online`, RangeControl immediately sends a ping and repeats it every 10 seconds:

```json
{"protocolVersion":1,"event":"ping","sequence":42}
```

`sequence` is an unsigned integer in the range `1`–`4294967295`. RangeControl tracks outstanding pings for less than 30 seconds. A matching pong retires that ping and all earlier ones in send order. The ESP32 accepts only a strictly newer sequence, using unsigned 32-bit rollover arithmetic, and responds without blocking the round controller:

```json
{"protocolVersion":1,"deviceId":"EasySteel_6134","deviceName":"Lane 1","event":"pong","timeMs":0,"targetCount":5,"sequence":42}
```

The ESP32 keeps the newest unsent `pong` in a reserved slot. If a previous response has already started transmission, it finishes that frame before sending the newest response. RangeControl measures application-level RTT from the completed ping write to the matching pong receipt. Duplicate, stale, unmatched, and zero sequences are ignored and do not refresh liveness.

RangeControl closes the connection after 30 seconds without a valid pong. The ESP32 closes a ready connection if it receives no valid server ping for 30 seconds. TCP reconnects are allowed in Standby, in the menu and while awaiting confirmation of an existing match result. Timing and local results remain isolated from new connections.

### Display-only match context

RangeControl may set the context shown in Standby:

```json
{"protocolVersion":1,"event":"match_info","contextId":"match-17:stage-3","stage":"Roundabout"}
```

Rules:

- `contextId` is an opaque identifier of 1–47 identifier bytes.
- `stage` is printable ASCII display text of 1–31 bytes without control characters.
- The ESP32 accepts `match_info` only while the round controller is in Standby.
- Optional `requestId` is a nonempty 1–32 byte identifier echoed in `device_status` only after acceptance. RangeControl uses a fresh 32-character GUID for each selection. A legacy request without it clears the echoed request ID. It never replaces a result `runId` or changes durable result ACKs.
- Context is locked throughout `DELAY`, `RUNNING`, and `FINISHED`.
- The accepted `contextId` is echoed unchanged in the confirmed `end` result.
- Context never changes timing, scoring, hits, penalties, or round state.
- To clear context, send both `contextId` and `stage` as empty strings while the device is in Standby.

Protocol v1 intentionally keeps the OLED contract minimal:

- Competitor name and string number are deferred to Protocol v2. Protocol v1 senders must not emit them as defined `match_info` fields.
- The existing budgets remain 47 identifier bytes for `contextId` and 31 printable ASCII bytes for `stage`; no v1 byte budget is assigned to deferred fields.
- Protocol v1 receivers ignore unknown uniquely named properties for forward compatibility, but they do not display or otherwise act on deferred fields.
- The v1 `resultAck` capability negotiation does not advertise display-field support. Adding competitor name or string number requires a versioned contract and explicit capability negotiation.
- This decision is backward-compatible: the canonical v1 payload remains unchanged, and older firmware continues to receive only `contextId` and `stage`.

The following remote round-control events are forbidden in v1 and must be ignored:

```text
arm, disarm, start, stop, reset, set_time, set_hit, set_penalty
```

## 6. Delivery guarantees

### Live events

- A static FIFO contains 16 frames.
- Live events are queued only while TCP is connected.
- Frames are sent in FIFO order with non-blocking socket writes.
- A full queue drops the new live event.
- Disconnect clears queued live events; they are never retransmitted.
- Live events are observational and must not be the sole official result record.

### Confirmed results

- A static 20-entry outbox is backed by a versioned, CRC-checked NVS snapshot containing the original run ID, result fields, target count, and context ID. Physical confirmation succeeds only after its snapshot commit.
- Results are transmitted oldest first, one at a time.
- Confirmed results provide **at-least-once delivery**.
- After a complete socket write, the firmware waits 3 seconds for the matching ACK.
- An ACK timeout schedules the same result for retransmission without requiring reconnect.
- Reconnect also schedules every retained result for retransmission.
- RangeControl must persist idempotently by `(deviceId, runId)` and ACK identical duplicates again.
- A duplicate key with different result data is a protocol-integrity error and must not overwrite the stored result automatically.
- A completed socket write never removes a result. A matching canonical ACK marks it in RAM; removal is committed only in `STANDBY` or `FINISHED`, outside active timing.
- If the outbox is full, new official rounds are blocked and no retained entry is replaced. The OLED shows pending ACKs and storage errors.
- Reboot restores the last committed snapshot. An ACK not yet durably retired can cause replay of an identical result; server idempotency remains mandatory.
- A failed commit keeps the confirmation pending and blocks further official admission until restart. Corrupt or unreadable snapshots are not silently reset. Power loss before successful confirmation, erased partitions, and unrecoverable flash damage remain failure boundaries; host recovery tests do not replace hardware power-cut tests.

## 7. Connection behavior

- The firmware attempts new TCP connections only while the round controller is idle, preventing connection setup from delaying active timing.
- An established connection may continue non-blocking receive and send work during a round.
- TCP preserves frame order, but best-effort live events can be absent because they were never queued or were discarded on disconnect.
- `online` is emitted after each successful connection.
- `online` must be the first valid device frame and may occur only once per connection.
- `deviceId` is immutable for the lifetime of a TCP connection; a change is a protocol violation and RangeControl closes the connection.
- RangeControl sends `ping` only after `online`; the ESP32 replies with `pong` through its reserved control queue.

## Firmware package and desktop OTA

Physical firmware builds emit `firmware.json` next to `firmware.bin`, containing
`schemaVersion: 1`, `build`, `target: "esp32dev"`, `size` and the image's `sha256`.
The build value is the same timestamp compiled into the image's TCP events.

RangeControl uses the existing admin-authenticated HTTP OTA interface, not TCP
round commands: `POST /update/prepare` returns a string `lease`, then
`POST /update` accepts multipart field `update` with file `firmware.bin` and
header `X-EasySteel-Update` set to that lease. Preparation returns HTTP 423
while the timer is busy and HTTP 409 while confirmed results await delivery.
Both browser and Arduino OTA require a drained, healthy outbox. Before flashing,
the timer ensures that an empty version 1 snapshot and the legacy Wi-Fi keys
are available to the previous firmware. If storage preparation fails, browser
OTA preparation returns HTTP 503. Direct USB flashing bypasses this preparation.
HTTP 200 with body `OK` acknowledges successful flashing. The timer restarts and
the live TCP build confirms which firmware actually booted. This HTTP interface
is unencrypted and intended only for a trusted local network.

The desktop retains validated packages for explicitly confirmed manual downgrades.
This is a fresh OTA installation of an older image, not an automatic boot rollback
or a restore of settings. Older images may differ in stored-data compatibility.

## 8. Validation and compatibility

Known events are accepted only when every required field has the correct JSON type, range, byte length, and event-specific invariant. Invalid frames do not partially update device or RangeControl state.

Within protocol v1:

- New optional properties may be added and must be ignored by older v1 consumers.
- New events may be added and must be ignored safely by consumers that do not know them.
- Existing required fields, meanings, units, limits, and authority rules cannot change.
- An incompatible change requires a new `protocolVersion`.

Protocol v1 deliberately provides no compatibility with pre-v1 development message shapes such as `{"ack":"..."}`, `time`, or `missedTargets`.

Physical timers use ES_ followed by the twelve uppercase hexadecimal digits of their station MAC address. Before updating a timer with a legacy four-digit suffix ID, deliver all pending results under its existing registration. After updating, verify the full ID on the timer and approve the new identity in RangeControl. Historical results retain the identity under which they were received. A suffix alone cannot establish that two registrations refer to the same timer.
