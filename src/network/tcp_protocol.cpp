#include "tcp_protocol.h"
#include "firmware_build.h"
#include <ArduinoJson.h>
#include "fixed_json_allocator.h"

// Both protocol operations run sequentially on the main loop.
static FixedJsonAllocator<8192> protocolJsonMemory;
#include <cctype>
#include <cstring>

static bool isValidUtf8(const char *value, size_t length)
{
  size_t index = 0;
  while (index < length)
  {
    const unsigned char first = static_cast<unsigned char>(value[index]);
    if (first <= 0x7f)
    {
      index++;
      continue;
    }

    size_t continuationCount = 0;
    unsigned long codePoint = 0;
    if (first >= 0xc2 && first <= 0xdf)
    {
      continuationCount = 1;
      codePoint = first & 0x1f;
    }
    else if (first >= 0xe0 && first <= 0xef)
    {
      continuationCount = 2;
      codePoint = first & 0x0f;
    }
    else if (first >= 0xf0 && first <= 0xf4)
    {
      continuationCount = 3;
      codePoint = first & 0x07;
    }
    else
    {
      return false;
    }

    if (index + continuationCount >= length)
    {
      return false;
    }

    for (size_t continuation = 1; continuation <= continuationCount; continuation++)
    {
      const unsigned char next = static_cast<unsigned char>(value[index + continuation]);
      if ((next & 0xc0) != 0x80)
      {
        return false;
      }
      codePoint = (codePoint << 6) | (next & 0x3f);
    }

    if ((continuationCount == 2 && codePoint < 0x800) ||
        (continuationCount == 3 && codePoint < 0x10000) ||
        (codePoint >= 0xd800 && codePoint <= 0xdfff) ||
        codePoint > 0x10ffff)
    {
      return false;
    }

    index += continuationCount + 1;
  }

  return true;
}

static bool isPrintableText(const char *value, size_t capacity, bool allowEmpty)
{
  if (!value)
  {
    return false;
  }

  const size_t length = strlen(value);
  if ((!allowEmpty && length == 0) || length >= capacity ||
      !isValidUtf8(value, length))
  {
    return false;
  }

  for (size_t index = 0; index < length; index++)
  {
    const unsigned char character = static_cast<unsigned char>(value[index]);
    if (character < 0x20 || character == 0x7f)
    {
      return false;
    }
  }

  return true;
}

static bool isPrintableAscii(const char *value, size_t capacity, bool allowEmpty)
{
  if (!isPrintableText(value, capacity, allowEmpty))
  {
    return false;
  }

  for (size_t index = 0; value[index] != '\0'; index++)
  {
    if (static_cast<unsigned char>(value[index]) > 0x7e)
    {
      return false;
    }
  }

  return true;
}

static bool isIdentifier(const char *value, size_t capacity, bool allowEmpty)
{
  if (!isPrintableAscii(value, capacity, allowEmpty))
  {
    return false;
  }

  for (size_t index = 0; value[index] != '\0'; index++)
  {
    const unsigned char character = static_cast<unsigned char>(value[index]);
    if (!std::isalnum(character) && character != '-' && character != '_' &&
        character != '.' && character != ':')
    {
      return false;
    }
  }

  return true;
}

static bool isKnownDeviceEvent(const char *event)
{
  return strcmp(event, "online") == 0 ||
    strcmp(event, "start_pressed") == 0 ||
    strcmp(event, "start") == 0 ||
    strcmp(event, "hit") == 0 ||
    strcmp(event, "end") == 0 ||
    strcmp(event, "reset") == 0 ||
    strcmp(event, "settings_changed") == 0 ||
    strcmp(event, "pong") == 0 ||
    strcmp(event, "device_status") == 0;
}

static bool hasValidUniqueTopLevelProperties(const char *json, size_t length)
{
  static constexpr size_t MAX_PROPERTIES = 24;
  static constexpr size_t MAX_PROPERTY_BYTES = 31;
  char propertyNames[MAX_PROPERTIES][MAX_PROPERTY_BYTES + 1] = {};
  size_t propertyCount = 0;
  int depth = 0;
  bool inString = false;
  bool escaped = false;
  bool expectingProperty = false;
  bool readingProperty = false;
  char propertyName[MAX_PROPERTY_BYTES + 1] = {};
  size_t propertyLength = 0;

  for (size_t index = 0; index < length; index++)
  {
    const char character = json[index];
    if (inString)
    {
      if (escaped)
      {
        if (readingProperty)
        {
          return false;
        }
        escaped = false;
        continue;
      }
      if (character == '\\')
      {
        escaped = true;
        continue;
      }
      if (character == '"')
      {
        inString = false;
        if (readingProperty)
        {
          propertyName[propertyLength] = '\0';
          if (!isIdentifier(propertyName, sizeof(propertyName), false) ||
              propertyCount >= MAX_PROPERTIES)
          {
            return false;
          }
          for (size_t propertyIndex = 0; propertyIndex < propertyCount; propertyIndex++)
          {
            if (strcmp(propertyNames[propertyIndex], propertyName) == 0)
            {
              return false;
            }
          }
          snprintf(propertyNames[propertyCount], sizeof(propertyNames[propertyCount]), "%s", propertyName);
          propertyCount++;
          readingProperty = false;
          expectingProperty = false;
        }
        continue;
      }
      if (readingProperty)
      {
        if (propertyLength >= MAX_PROPERTY_BYTES)
        {
          return false;
        }
        propertyName[propertyLength++] = character;
      }
      continue;
    }

    if (character == '"')
    {
      inString = true;
      if (depth == 1 && expectingProperty)
      {
        readingProperty = true;
        propertyLength = 0;
      }
    }
    else if (character == '{' || character == '[')
    {
      depth++;
      if (depth == 1 && character == '{')
      {
        expectingProperty = true;
      }
    }
    else if (character == '}' || character == ']')
    {
      depth--;
    }
    else if (character == ',' && depth == 1)
    {
      expectingProperty = true;
    }
  }

  return !inString && !readingProperty && propertyCount > 0;
}

bool tcpProtocolValidateHits(const ResultHit *hits, int count, int targetCount)
{
  if (count < 0 || count > TCP_MAX_RESULT_HITS || (count > 0 && !hits))
  {
    return false;
  }
  unsigned long previous = 0;
  for (int index = 0; index < count; index++)
  {
    const ResultHit& hit = hits[index];
    if (hit.target < 0 || hit.target >= targetCount ||
        hit.timeMs < previous || hit.timeMs > TCP_MAX_ROUND_TIME_MS)
    {
      return false;
    }
    previous = hit.timeMs;
  }
  return true;
}

bool tcpProtocolValidDeviceName(const String& name)
{
  return name.length() == strlen(name.c_str()) && isPrintableText(name.c_str(), 32, false);
}

bool tcpProtocolValidResult(const char *runId, const char *contextId,
  unsigned long rawTimeMs, unsigned long timeMs, int missCount, int penaltyCount,
  int targetCount, const ResultHit *hits, int hitCount)
{
  if (!isIdentifier(runId, TCP_RUN_ID_BYTES, false) ||
      (contextId && !isIdentifier(contextId, TCP_CONTEXT_ID_BYTES, true)) ||
      targetCount < 1 || targetCount > TCP_MAX_TARGET_COUNT ||
      missCount < 0 || missCount >= targetCount ||
      penaltyCount < missCount || penaltyCount > TCP_MAX_PENALTY_COUNT ||
      rawTimeMs > TCP_MAX_ROUND_TIME_MS ||
      !tcpProtocolValidateHits(hits, hitCount, targetCount))
  {
    return false;
  }
  const unsigned long total = rawTimeMs + static_cast<unsigned long>(penaltyCount) * 3000UL;
  return timeMs == (total > TCP_MAX_ROUND_TIME_MS ? TCP_MAX_ROUND_TIME_MS : total);
}

size_t tcpProtocolSerializeEvent(
  char *buffer,
  size_t capacity,
  const String &chipId,
  const String &deviceName,
  const char *event,
  int target,
  unsigned long timeMs,
  int targetCount,
  const char *runId,
  unsigned long rawTimeMs,
  int missCount,
  int penaltyCount,
  const char *contextId,
  uint32_t sequence,
  const ResultHit *hits,
  int hitCount,
  const char *state,
  const char *stage,
  const char *requestId,
  int finishedRawTimeMs,
  const char *pendingRunId)
{
  if (!buffer || capacity < 2 || !event ||
      !isIdentifier(chipId.c_str(), 32, false) ||
      !tcpProtocolValidDeviceName(deviceName) ||
      !isIdentifier(event, 32, false) ||
      !isKnownDeviceEvent(event) ||
      targetCount < 1 || targetCount > TCP_MAX_TARGET_COUNT ||
      timeMs > TCP_MAX_ROUND_TIME_MS)
  {
    return 0;
  }

  const bool isEndEvent = strcmp(event, "end") == 0;
  const bool isHitEvent = strcmp(event, "hit") == 0;
  const bool isPongEvent = strcmp(event, "pong") == 0;
  const bool isStatusEvent = strcmp(event, "device_status") == 0;
  if ((isHitEvent && (target < 0 || target >= targetCount)) ||
      (!isHitEvent && target >= 0) ||
      (!isHitEvent && !isEndEvent && timeMs != 0) ||
      (isPongEvent && sequence == 0) ||
      (!isPongEvent && sequence != 0))
  {
    return 0;
  }

  protocolJsonMemory.reset();
  JsonDocument doc(&protocolJsonMemory);
  doc["protocolVersion"] = TCP_PROTOCOL_VERSION;
  doc["deviceId"] = chipId;
  doc["deviceName"] = deviceName;
  doc["firmwareBuild"] = EASYSTEEL_FIRMWARE_BUILD;
  doc["firmwareTarget"] = EASYSTEEL_FIRMWARE_TARGET;
  doc["event"] = event;
  if (target >= 0)
  {
    doc["target"] = target;
  }
  doc["timeMs"] = timeMs;
  doc["targetCount"] = targetCount;

  if (isEndEvent)
  {
    if (!tcpProtocolValidResult(runId, contextId, rawTimeMs, timeMs, missCount, penaltyCount,
          targetCount, hits, hitCount))
    {
      return 0;
    }

    if (hitCount > 0)
    {
      JsonArray array = doc["hits"].to<JsonArray>();
      for (int index = 0; index < hitCount; index++)
      {
        JsonObject hit = array.add<JsonObject>();
        hit["target"] = hits[index].target;
        hit["timeMs"] = hits[index].timeMs;
      }
    }
    doc["runId"] = runId;
    doc["rawTimeMs"] = rawTimeMs;
    doc["missCount"] = missCount;
    doc["penaltyCount"] = penaltyCount;
    doc["penaltyTimeMs"] = timeMs - rawTimeMs;
    if (contextId && contextId[0] != '\0')
    {
      doc["contextId"] = contextId;
    }
  }
  else if ((runId && runId[0] != '\0') || rawTimeMs != 0 ||
           missCount != 0 || penaltyCount != 0 ||
           (!isStatusEvent && contextId && contextId[0] != '\0'))
  {
    return 0;
  }

  if (isPongEvent)
  {
    doc["sequence"] = sequence;
  }

  if (isStatusEvent)
  {
    if (!state || (strcmp(state, "standby") != 0 && strcmp(state, "busy") != 0) ||
        !isIdentifier(contextId, TCP_CONTEXT_ID_BYTES, true) ||
        !isPrintableAscii(stage, TCP_STAGE_NAME_BYTES, true) ||
        ((contextId[0] == '\0') != (stage[0] == '\0')) ||
        (requestId && !isIdentifier(requestId, TCP_RUN_ID_BYTES, true)) ||
        (pendingRunId && (!isIdentifier(pendingRunId, TCP_RUN_ID_BYTES, true) ||
          ((finishedRawTimeMs < 0) != (pendingRunId[0] == '\0')))) ||
        (finishedRawTimeMs != -1 &&
          (strcmp(state, "busy") != 0 || finishedRawTimeMs < 0 ||
            static_cast<unsigned long>(finishedRawTimeMs) > TCP_MAX_ROUND_TIME_MS)))
    {
      return 0;
    }
    doc["state"] = state;
    doc["contextId"] = contextId;
    doc["stage"] = stage;
    doc["requestId"] = requestId ? requestId : "";
    if (pendingRunId)
    {
      doc["pendingRunId"] = pendingRunId;
    }
    if (finishedRawTimeMs >= 0)
    {
      doc["finishedRawTimeMs"] = finishedRawTimeMs;
    }
  }

  if (doc.overflowed())
  {
    return 0;
  }

  const size_t jsonLength = measureJson(doc);
  if (jsonLength > TCP_JSON_MAX_BYTES || jsonLength + 2 > capacity)
  {
    return 0;
  }

  serializeJson(doc, buffer, capacity);
  buffer[jsonLength] = '\n';
  buffer[jsonLength + 1] = '\0';
  return jsonLength + 1;
}

bool tcpProtocolParseServerMessage(
  const char *json,
  size_t length,
  TcpServerMessage& message)
{
  message = {};
  message.type = TcpServerMessageType::Invalid;
  if (!json || length == 0 || length > TCP_JSON_MAX_BYTES ||
      !hasValidUniqueTopLevelProperties(json, length))
  {
    return false;
  }

  protocolJsonMemory.reset();
  JsonDocument doc(&protocolJsonMemory);
  const DeserializationError error = deserializeJson(doc, json, length);
  if (error != DeserializationError::Ok || doc.overflowed() || !doc.is<JsonObject>())
  {
    return false;
  }

  if (!doc["protocolVersion"].is<int>() ||
      doc["protocolVersion"].as<int>() != TCP_PROTOCOL_VERSION ||
      !doc["event"].is<const char *>())
  {
    return false;
  }

  const char *event = doc["event"].as<const char *>();
  if (!isIdentifier(event, 32, false))
  {
    return false;
  }

  if (strcmp(event, "capabilities") == 0)
  {
    if (!doc["resultAck"].is<bool>() || !doc["resultAck"].as<bool>())
    {
      return false;
    }
    message.type = TcpServerMessageType::Capabilities;
    return true;
  }

  if (strcmp(event, "ack") == 0)
  {
    if (!doc["runId"].is<const char *>())
    {
      return false;
    }
    const char *runId = doc["runId"].as<const char *>();
    if (!isIdentifier(runId, sizeof(message.runId), false))
    {
      return false;
    }
    snprintf(message.runId, sizeof(message.runId), "%s", runId);
    message.type = TcpServerMessageType::Acknowledgement;
    return true;
  }

  if (strcmp(event, "match_info") == 0)
  {
    if (!doc["contextId"].is<const char *>() || !doc["stage"].is<const char *>())
    {
      return false;
    }
    const char *contextId = doc["contextId"].as<const char *>();
    const char *stage = doc["stage"].as<const char *>();
    const bool clearContext = contextId[0] == '\0' && stage[0] == '\0';
    if ((!clearContext &&
         (!isIdentifier(contextId, sizeof(message.contextId), false) ||
          !isPrintableAscii(stage, sizeof(message.stage), false))) ||
        (clearContext &&
         (!isIdentifier(contextId, sizeof(message.contextId), true) ||
          !isPrintableAscii(stage, sizeof(message.stage), true))))
    {
      return false;
    }
    snprintf(message.contextId, sizeof(message.contextId), "%s", contextId);
    snprintf(message.stage, sizeof(message.stage), "%s", stage);
    if (!doc["requestId"].isUnbound())
    {
      if (!doc["requestId"].is<const char *>() ||
          !isIdentifier(doc["requestId"].as<const char *>(), sizeof(message.requestId), false))
      {
        return false;
      }
      snprintf(message.requestId, sizeof(message.requestId), "%s", doc["requestId"].as<const char *>());
    }
    message.type = TcpServerMessageType::MatchInfo;
    return true;
  }

  if (strcmp(event, "ping") == 0)
  {
    if (!doc["sequence"].is<uint32_t>())
    {
      return false;
    }
    uint32_t sequence = doc["sequence"].as<uint32_t>();
    if (sequence == 0)
    {
      return false;
    }
    message.sequence = sequence;
    message.type = TcpServerMessageType::Ping;
    return true;
  }

  message.type = TcpServerMessageType::Unknown;
  return true;
}
