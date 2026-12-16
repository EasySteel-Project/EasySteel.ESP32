#include "Arduino.h"
#include "config.h"

int testBuzzerHighCount = 0;

static void recordTestBuzzerWrite(int pin, int value)
{
  if (pin == BUZZER_PIN && value == HIGH)
  {
    testBuzzerHighCount++;
  }
}

#define digitalWrite recordTestBuzzerWrite
#include "buzzer.cpp"
#undef digitalWrite
