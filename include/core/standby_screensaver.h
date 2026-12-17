#pragma once

#include "round_display.h"

class StandbyScreensaver
{
public:
  void noteActivity(unsigned long now) { lastActivity = now; }
  bool isActive() const { return active; }

  bool wake(unsigned long now)
  {
    noteActivity(now);
    if (!active) { return false; }
    active = false;
    roundDisplay::exitScreensaver();
    return true;
  }

  bool tick(unsigned long now, int minutes, bool blocked, const char* deviceName, bool connected)
  {
    if (blocked || minutes <= 0 || now - lastActivity < static_cast<unsigned long>(minutes) * 60000UL)
    {
      return false;
    }
    active = true;
    roundDisplay::tickScreensaver(now, deviceName, connected);
    return true;
  }

private:
  unsigned long lastActivity = 0;
  bool active = false;
};
