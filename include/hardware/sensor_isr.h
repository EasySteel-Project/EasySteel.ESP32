#pragma once

#include <Arduino.h>
#include "domain_limits.h"

struct HitEvent
{
  int targetIndex;
  unsigned long time;
};

/// Enable GPIO sensor interrupts for steel targets.
void sensorIsrEnable(bool isRunning);

/// Disable GPIO sensor interrupts.
void sensorIsrDisable();

/// Clear the queue and ignore preparation noise before it can affect debounce.
void sensorIsrReset(int targetCount = MAX_TARGETS, unsigned long prepStart = 0, unsigned long prepDuration = 0);

/// Returns true if target with index i was hit in current run.
bool sensorIsrWasHit(int targetIndex);

/// Set sensor running state (used by ISR to ignore hits outside RUNNING state).
void sensorIsrSetRunning(bool running);

/// Enable/disable test mode where all targets can be hit repeatedly.
void sensorIsrSetTestMode(bool isTest);

/// Retrieve and consume the oldest hit event in chronological order.
bool sensorIsrPopNextHit(int &targetIndex, unsigned long &hitTime);

/// Return the number of events dropped because the ISR queue was full and reset the counter.
unsigned int sensorIsrTakeDroppedHitCount();

/// Get last global hit timestamp.
unsigned long sensorIsrGetLastAnyHitTime();

/// Reset last global hit timestamp.
void sensorIsrResetLastAnyHitTime();
