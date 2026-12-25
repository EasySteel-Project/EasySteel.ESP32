#pragma once

class RestartTimer
{
public:
  void schedule(unsigned long nowMs, unsigned long delayMs = 2000UL)
  {
    scheduledAtMs = nowMs;
    this->delayMs = delayMs;
    pending = true;
  }

  bool isPending() const { return pending; }

  bool isDue(unsigned long nowMs) const
  {
    return pending && (nowMs - scheduledAtMs) >= delayMs;
  }

private:
  unsigned long scheduledAtMs = 0;
  unsigned long delayMs = 2000UL;
  bool pending = false;
};
