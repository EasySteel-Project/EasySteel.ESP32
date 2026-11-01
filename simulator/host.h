#pragma once

#include "Arduino.h"

void hostConfigure(const String& server, uint16_t port, const String& deviceId,
  const String& name, const String& outbox);
void hostShutdown();
