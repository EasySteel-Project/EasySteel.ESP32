#include "hw_pins.h"
#include "Arduino.h"

int testBuzzerHighCount = 0;
int testBuzzerPin = LOW;

static void recordTestBuzzerWrite(int pin, int value)
{
  if (pin == BUZZER_PIN)
  {
    testBuzzerPin = value;
  }
  if (pin == BUZZER_PIN && value == HIGH)
  {
    testBuzzerHighCount++;
  }
}

#define digitalWrite recordTestBuzzerWrite
#include "buzzer.cpp"
#undef digitalWrite
