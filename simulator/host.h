#pragma once

#include "Arduino.h"
#include <cstddef>
#include <cstdint>

void hostConfigure(const String& server, uint16_t port, const String& deviceId,
  const String& name, const String& outbox);
void hostShutdown();
void hostSetPipeMode(bool enabled);
bool hostGetOutputPin(int pin);
void hostOnOledDisplay(const uint8_t* framebuffer, size_t size, uint8_t contrast);
void hostEmitCurrentOled();
