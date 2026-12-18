#include "offline_buffer.h"
#include "outbox_storage.h"
#include <Arduino.h>
#include <cstring>

enum class DeliveryState : uint8_t { Unsent, Queued, Sent, Acknowledged, Quarantined };

static constexpr size_t LEGACY_RUN_BYTES = TCP_RUN_ID_BYTES + TCP_CONTEXT_ID_BYTES + 20;
static constexpr size_t SNAPSHOT_RUN_BYTES = LEGACY_RUN_BYTES + 4 + TCP_MAX_RESULT_HITS * 8;

struct BufferedRun
{
  union
  {
    BufferedRunData data;
    uint8_t original[SNAPSHOT_RUN_BYTES];
  };
  DeliveryState state;
  bool acknowledgementEligible;
  unsigned long sentAtMs;
};

static constexpr size_t BACKUP_BUFFER_SIZE = OFFLINE_BUFFER_CAPACITY;
static BufferedRun backupBuffer[BACKUP_BUFFER_SIZE];
static size_t backupHead = 0;
static size_t backupTail = 0;
static size_t backupCount = 0;
static bool storageReady = false;
static bool otaCompatibleEmpty = false;
static bool storageError = false;

// Fixed-width little-endian format, independent of struct padding or host ABI.
static constexpr size_t SNAPSHOT_HEADER_BYTES = 16;
static constexpr size_t SNAPSHOT_BYTES = SNAPSHOT_HEADER_BYTES + BACKUP_BUFFER_SIZE * SNAPSHOT_RUN_BYTES;
static uint8_t snapshot[SNAPSHOT_BYTES];
static constexpr uint32_t SNAPSHOT_MAGIC = 0x424f5345; // ESOB
static constexpr uint32_t SNAPSHOT_VERSION = 3;

static void writeUint32(uint8_t *bytes, uint32_t value)
{
  for (size_t index = 0; index < 4; index++)
  {
    bytes[index] = static_cast<uint8_t>(value >> (index * 8));
  }
}

static uint32_t readUint32(const uint8_t *bytes)
{
  uint32_t value = 0;
  for (size_t index = 0; index < 4; index++)
  {
    value |= static_cast<uint32_t>(bytes[index]) << (index * 8);
  }
  return value;
}

static uint32_t snapshotChecksum(size_t length)
{
  uint32_t crc = 0xffffffffU;
  for (size_t index = 0; index < length; index++)
  {
    // The checksum field itself is excluded.
    if (index >= 12 && index < SNAPSHOT_HEADER_BYTES)
    {
      continue;
    }
    crc ^= snapshot[index];
    for (int bit = 0; bit < 8; bit++)
    {
      crc = (crc >> 1) ^ ((crc & 1U) ? 0xedb88320U : 0U);
    }
  }
  return ~crc;
}

static void encodeRun(uint8_t *bytes, const BufferedRun& slot)
{
  if (slot.state == DeliveryState::Quarantined)
  {
    memcpy(bytes, slot.original, SNAPSHOT_RUN_BYTES);
    return;
  }
  const BufferedRunData& run = slot.data;
  memcpy(bytes, run.runId, TCP_RUN_ID_BYTES);
  bytes += TCP_RUN_ID_BYTES;
  memcpy(bytes, run.contextId, TCP_CONTEXT_ID_BYTES);
  bytes += TCP_CONTEXT_ID_BYTES;
  writeUint32(bytes, run.rawTimeMs);
  writeUint32(bytes + 4, run.timeMs);
  writeUint32(bytes + 8, static_cast<uint32_t>(run.missCount));
  writeUint32(bytes + 12, static_cast<uint32_t>(run.penaltyCount));
  writeUint32(bytes + 16, static_cast<uint32_t>(run.targetCount));
  writeUint32(bytes + 20, static_cast<uint32_t>(run.hitCount));
  for (int index = 0; index < run.hitCount; index++)
  {
    writeUint32(bytes + 24 + index * 8, static_cast<uint32_t>(run.hits[index].target));
    writeUint32(bytes + 28 + index * 8, run.hits[index].timeMs);
  }
}

static bool decodeRun(const uint8_t *bytes, BufferedRunData& run, bool legacy)
{
  run = {};
  memcpy(run.runId, bytes, TCP_RUN_ID_BYTES);
  bytes += TCP_RUN_ID_BYTES;
  memcpy(run.contextId, bytes, TCP_CONTEXT_ID_BYTES);
  bytes += TCP_CONTEXT_ID_BYTES;
  run.rawTimeMs = readUint32(bytes);
  run.timeMs = readUint32(bytes + 4);
  const uint32_t misses = readUint32(bytes + 8);
  const uint32_t penalties = readUint32(bytes + 12);
  const uint32_t targets = readUint32(bytes + 16);
  if (run.runId[0] == '\0' || !memchr(run.runId, '\0', sizeof(run.runId)) ||
      !memchr(run.contextId, '\0', sizeof(run.contextId)) ||
      run.rawTimeMs > TCP_MAX_ROUND_TIME_MS || run.timeMs > TCP_MAX_ROUND_TIME_MS ||
      run.timeMs < run.rawTimeMs || targets < 1 || targets > TCP_MAX_TARGET_COUNT ||
      misses >= targets || penalties < misses || penalties > TCP_MAX_PENALTY_COUNT)
  {
    return false;
  }
  run.missCount = static_cast<int>(misses);
  run.penaltyCount = static_cast<int>(penalties);
  run.targetCount = static_cast<int>(targets);
  if (!legacy)
  {
    const uint32_t count = readUint32(bytes + 20);
    if (count > TCP_MAX_RESULT_HITS)
    {
      return false;
    }
    run.hitCount = static_cast<int>(count);
    for (int index = 0; index < run.hitCount; index++)
    {
      const uint32_t target = readUint32(bytes + 24 + index * 8);
      if (target >= targets)
      {
        return false;
      }
      run.hits[index] = {static_cast<int>(target), readUint32(bytes + 28 + index * 8)};
    }
  }
  return tcpProtocolValidResult(run.runId, run.contextId, run.rawTimeMs, run.timeMs,
    run.missCount, run.penaltyCount, run.targetCount, run.hits, run.hitCount);
}

// Keep unsendable legacy records in the snapshot without blocking valid runs.
// Rotating only the leading quarantined slots preserves delivery order.
static void advancePastQuarantined()
{
  for (size_t i = 0; i < backupCount && backupBuffer[backupTail].state == DeliveryState::Quarantined; ++i)
  {
    if (backupHead != backupTail) { backupBuffer[backupHead] = backupBuffer[backupTail]; }
    backupHead = (backupHead + 1) % BACKUP_BUFFER_SIZE;
    backupTail = (backupTail + 1) % BACKUP_BUFFER_SIZE;
  }
}

static bool persistSnapshot(const BufferedRun *appended = nullptr, size_t skipped = 0, bool prepareOta = false)
{
  const size_t retained = backupCount - skipped;
  const size_t count = retained + (appended ? 1 : 0);
  // All supported readers accept an empty fixed-size version 1 snapshot.
  const size_t length = prepareOta ? SNAPSHOT_HEADER_BYTES + BACKUP_BUFFER_SIZE * LEGACY_RUN_BYTES
                                   : SNAPSHOT_HEADER_BYTES + count * SNAPSHOT_RUN_BYTES;
  memset(snapshot, 0, length);
  writeUint32(snapshot, SNAPSHOT_MAGIC);
  writeUint32(snapshot + 4, prepareOta ? 1 : SNAPSHOT_VERSION);
  writeUint32(snapshot + 8, static_cast<uint32_t>(count));
  for (size_t index = 0; index < retained; index++)
  {
    encodeRun(snapshot + SNAPSHOT_HEADER_BYTES + index * SNAPSHOT_RUN_BYTES,
      backupBuffer[(backupTail + skipped + index) % BACKUP_BUFFER_SIZE]);
  }
  if (appended)
  {
    encodeRun(snapshot + SNAPSHOT_HEADER_BYTES + retained * SNAPSHOT_RUN_BYTES, *appended);
  }
  writeUint32(snapshot + 12, snapshotChecksum(length));
  if (!outboxStorageWrite(snapshot, length))
  {
    storageError = true;
    Serial.println("[OUTBOX] Storage commit failed; official admission blocked until restart");
    return false;
  }
  otaCompatibleEmpty = prepareOta;
  return true;
}

bool offlineBufferInit()
{
  otaCompatibleEmpty = false;
  backupHead = 0;
  backupTail = 0;
  backupCount = 0;
  storageReady = false;
  storageError = false;
  size_t length = 0;
  const OutboxStorageReadResult loaded = outboxStorageRead(snapshot, sizeof(snapshot), length);
  if (loaded == OutboxStorageReadResult::Missing)
  {
    storageReady = persistSnapshot();
    return storageReady;
  }
  if (loaded != OutboxStorageReadResult::Loaded || length < SNAPSHOT_HEADER_BYTES ||
      readUint32(snapshot) != SNAPSHOT_MAGIC)
  {
    storageError = true;
    return false;
  }
  const uint32_t version = readUint32(snapshot + 4);
  const size_t count = readUint32(snapshot + 8);
  const bool legacy = version == 1;
  const size_t runBytes = legacy ? LEGACY_RUN_BYTES : SNAPSHOT_RUN_BYTES;
  // Versions 1 and 2 reserved space for every slot, even in an empty queue.
  const size_t slots = version == SNAPSHOT_VERSION ? count : BACKUP_BUFFER_SIZE;
  if ((!legacy && version != 2 && version != SNAPSHOT_VERSION) || count > BACKUP_BUFFER_SIZE ||
      length != SNAPSHOT_HEADER_BYTES + slots * runBytes || readUint32(snapshot + 12) != snapshotChecksum(length))
  {
    storageError = true;
    return false;
  }
  for (size_t index = 0; index < count; index++)
  {
    const uint8_t* bytes = snapshot + SNAPSHOT_HEADER_BYTES + index * runBytes;
    BufferedRun& slot = backupBuffer[index];
    slot = {};
    if (!decodeRun(bytes, slot.data, legacy))
    {
      // The snapshot CRC and record boundaries are valid. Preserve the original
      // bytes, padding legacy slots with an empty hit list on the next commit.
      slot.state = DeliveryState::Quarantined;
      for (size_t n = 0; n < SNAPSHOT_RUN_BYTES; ++n) { slot.original[n] = n < runBytes ? bytes[n] : 0; }
      Serial.println("[OUTBOX] Inconsistent result retained for inspection; skipping transmission");
    }
  }
  backupCount = count;
  otaCompatibleEmpty = legacy && count == 0;
  backupHead = count % BACKUP_BUFFER_SIZE;
  advancePastQuarantined();
  storageReady = true;
  return true;
}

bool offlineBufferPush(
  const char *runId,
  const char *contextId,
  unsigned long rawTimeMs,
  unsigned long timeMs,
  int missCount,
  int penaltyCount,
  int targetCount,
  const ResultHit *hits,
  int hitCount)
{
  if (!offlineBufferCanAccept() || !tcpProtocolValidResult(runId, contextId, rawTimeMs, timeMs,
        missCount, penaltyCount, targetCount, hits, hitCount))
  {
    return false;
  }
  BufferedRun slot = {};
  BufferedRunData& run = slot.data;
  snprintf(run.runId, sizeof(run.runId), "%s", runId);
  snprintf(run.contextId, sizeof(run.contextId), "%s", contextId ? contextId : "");
  run.rawTimeMs = rawTimeMs;
  run.timeMs = timeMs;
  run.missCount = missCount;
  run.penaltyCount = penaltyCount;
  run.targetCount = targetCount;
  run.hitCount = hitCount;
  for (int index = 0; index < hitCount; index++)
  {
    run.hits[index] = hits[index];
  }
  if (!persistSnapshot(&slot))
  {
    return false;
  }
  backupBuffer[backupHead] = slot;
  backupHead = (backupHead + 1) % BACKUP_BUFFER_SIZE;
  backupCount++;
  advancePastQuarantined();

  Serial.print("[BACKUP] Buffered offline run: ");
  Serial.print(timeMs);
  Serial.print(" ms, penalties: ");
  Serial.println(penaltyCount);
  return true;
}

bool offlineBufferPeekOldestUnsent(BufferedRunData& run)
{
  if (!storageReady || storageError || backupCount == 0 || backupBuffer[backupTail].state != DeliveryState::Unsent)
    return false;

  run = backupBuffer[backupTail].data;
  return true;
}

bool offlineBufferMarkOldestQueued(const char *runId)
{
  if (backupCount == 0 || !runId)
    return false;

  BufferedRun& oldest = backupBuffer[backupTail];
  if (oldest.state != DeliveryState::Unsent || strcmp(oldest.data.runId, runId) != 0)
    return false;

  oldest.state = DeliveryState::Queued;
  return true;
}

bool offlineBufferCompleteOldestSend(
  const char *runId,
  unsigned long currentMillis)
{
  if (backupCount == 0 || !runId)
    return false;

  BufferedRun& oldest = backupBuffer[backupTail];
  if (oldest.state != DeliveryState::Queued || strcmp(oldest.data.runId, runId) != 0)
    return false;

  oldest.state = DeliveryState::Sent;
  oldest.acknowledgementEligible = true;
  oldest.sentAtMs = currentMillis;
  return true;
}

bool offlineBufferReleaseTimedOutAck(
  unsigned long currentMillis,
  unsigned long timeoutMs)
{
  if (backupCount == 0)
  {
    return false;
  }

  BufferedRun& oldest = backupBuffer[backupTail];
  if (oldest.state != DeliveryState::Sent ||
      currentMillis - oldest.sentAtMs < timeoutMs)
  {
    return false;
  }

  oldest.state = DeliveryState::Unsent;
  return true;
}

bool offlineBufferAcknowledge(const char *runId)
{
  if (backupCount == 0 || !runId)
    return false;

  BufferedRun& oldest = backupBuffer[backupTail];
  if (!oldest.acknowledgementEligible || strcmp(oldest.data.runId, runId) != 0)
    return false;

  oldest.state = DeliveryState::Acknowledged;
  return true;
}

void offlineBufferTick(bool storageAllowed)
{
  if (!storageAllowed || !storageReady || storageError || backupCount == 0 ||
      backupBuffer[backupTail].state != DeliveryState::Acknowledged)
  {
    return;
  }
  if (persistSnapshot(nullptr, 1))
  {
    backupTail = (backupTail + 1) % BACKUP_BUFFER_SIZE;
    backupCount--;
    advancePastQuarantined();
  }
}

bool offlineBufferCanAccept()
{
  return storageReady && !storageError && backupCount < BACKUP_BUFFER_SIZE;
}

bool offlineBufferHasStorageError()
{
  return !storageReady || storageError;
}

bool offlineBufferPrepareOta()
{
  return storageReady && !storageError && backupCount == 0 &&
    (otaCompatibleEmpty || persistSnapshot(nullptr, 0, true));
}

void offlineBufferMarkAllUnsent()
{
  for (size_t index = 0; index < backupCount; index++)
  {
    const size_t bufferIndex = (backupTail + index) % BACKUP_BUFFER_SIZE;
    if (backupBuffer[bufferIndex].state != DeliveryState::Acknowledged &&
        backupBuffer[bufferIndex].state != DeliveryState::Quarantined)
    {
      backupBuffer[bufferIndex].state = DeliveryState::Unsent;
    }
  }
}

size_t offlineBufferGetCount()
{
  return backupCount;
}

bool offlineBufferClear()
{
  // Preserve the in-memory queue unless the empty snapshot is durable.
  if (!persistSnapshot(nullptr, backupCount))
  {
    return false;
  }
  backupHead = 0;
  backupTail = 0;
  backupCount = 0;
  storageReady = true;
  storageError = false;
  memset(backupBuffer, 0, sizeof(backupBuffer));
  return true;
}
