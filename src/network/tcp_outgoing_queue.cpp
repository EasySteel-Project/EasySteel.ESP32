#include "tcp_outgoing_queue.h"
#include <cstdio>
#include <cstring>

struct QueuedMessage
{
  char payload[TCP_EVENT_MAX_BYTES];
  size_t length;
  size_t offset;
  TcpMessageKind kind;
  char runId[TCP_RUN_ID_BYTES];
};

static constexpr size_t OUTGOING_QUEUE_CAPACITY = 16;
static QueuedMessage outgoingQueue[OUTGOING_QUEUE_CAPACITY];
static QueuedMessage controlMessages[2];
static size_t controlIndex = 0;
static bool hasNextControl = false;
static size_t outgoingHead = 0;
static size_t outgoingTail = 0;
static size_t outgoingCount = 0;
static bool hasControlMessage = false;

static bool controlMessageIsNext()
{
  // Never insert a control frame into a partially transmitted JSON line.
  return hasControlMessage &&
    (outgoingCount == 0 || outgoingQueue[outgoingTail].offset == 0);
}

bool tcpOutgoingQueuePush(
  const char *payload,
  size_t length,
  TcpMessageKind kind,
  const char *runId)
{
  if (!payload || length == 0 || length > TCP_EVENT_MAX_BYTES)
    return false;

  if (kind == TcpMessageKind::Control)
  {
    const bool partial = hasControlMessage && controlMessages[controlIndex].offset != 0;
    QueuedMessage& controlMessage = controlMessages[partial ? 1 - controlIndex : controlIndex];
    hasNextControl = partial;

    memcpy(controlMessage.payload, payload, length);
    controlMessage.length = length;
    controlMessage.offset = 0;
    controlMessage.kind = kind;
    controlMessage.runId[0] = '\0';
    hasControlMessage = true;
    return true;
  }

  if (outgoingCount >= OUTGOING_QUEUE_CAPACITY)
  {
    return false;
  }

  QueuedMessage& message = outgoingQueue[outgoingHead];
  memcpy(message.payload, payload, length);
  message.length = length;
  message.offset = 0;
  message.kind = kind;
  snprintf(message.runId, sizeof(message.runId), "%s", runId ? runId : "");

  outgoingHead = (outgoingHead + 1) % OUTGOING_QUEUE_CAPACITY;
  outgoingCount++;
  return true;
}

bool tcpOutgoingQueuePeek(TcpOutgoingView& view)
{
  if (controlMessageIsNext())
  {
    const QueuedMessage& controlMessage = controlMessages[controlIndex];
    view.data = reinterpret_cast<const uint8_t *>(controlMessage.payload + controlMessage.offset);
    view.length = controlMessage.length - controlMessage.offset;
    return true;
  }

  if (outgoingCount == 0)
    return false;

  const QueuedMessage& message = outgoingQueue[outgoingTail];
  view.data = reinterpret_cast<const uint8_t *>(message.payload + message.offset);
  view.length = message.length - message.offset;
  return true;
}

bool tcpOutgoingQueueConsume(size_t bytes, TcpOutgoingCompletion& completion)
{
  if (bytes == 0)
    return false;

  if (controlMessageIsNext())
  {
    QueuedMessage& controlMessage = controlMessages[controlIndex];
    const size_t remaining = controlMessage.length - controlMessage.offset;
    controlMessage.offset += bytes > remaining ? remaining : bytes;
    if (controlMessage.offset < controlMessage.length)
    {
      return false;
    }

    completion.kind = controlMessage.kind;
    completion.runId[0] = '\0';
    controlIndex = 1 - controlIndex;
    hasControlMessage = hasNextControl;
    hasNextControl = false;
    return true;
  }

  if (outgoingCount == 0)
  {
    return false;
  }

  QueuedMessage& message = outgoingQueue[outgoingTail];
  const size_t remaining = message.length - message.offset;
  message.offset += bytes > remaining ? remaining : bytes;
  if (message.offset < message.length)
    return false;

  completion.kind = message.kind;
  snprintf(completion.runId, sizeof(completion.runId), "%s", message.runId);
  outgoingTail = (outgoingTail + 1) % OUTGOING_QUEUE_CAPACITY;
  outgoingCount--;
  return true;
}

void tcpOutgoingQueueClear()
{
  outgoingHead = 0;
  outgoingTail = 0;
  outgoingCount = 0;
  hasNextControl = false;
  hasControlMessage = false;
}

size_t tcpOutgoingQueueGetCount()
{
  return outgoingCount + (hasControlMessage ? 1 : 0) + (hasNextControl ? 1 : 0);
}
