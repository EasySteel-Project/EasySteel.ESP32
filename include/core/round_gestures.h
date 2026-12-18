#pragma once

#include "domain_limits.h"

enum class PressAction { None, Short, Long, WarnDiscard, CancelDiscard };

class RoundPress
{
public:
  PressAction update(unsigned long now, bool pressed, bool down, bool released,
                     unsigned long longPressMs, bool warnBeforeDiscard = false)
  {
    if (pressed)
    {
      active = true;
      warned = false;
      startedAt = now;
    }
    if (!active) { return PressAction::None; }

    const unsigned long elapsed = now - startedAt;
    // The first sample past the threshold may already be the release.
    if ((down || released) && elapsed >= longPressMs)
    {
      active = false;
      return PressAction::Long;
    }
    if (released)
    {
      active = false;
      return warnBeforeDiscard && elapsed >= 500 ? PressAction::CancelDiscard : PressAction::Short;
    }
    if (down && warnBeforeDiscard && !warned && elapsed >= 500)
    {
      warned = true;
      return PressAction::WarnDiscard;
    }
    return PressAction::None;
  }

  bool pending() const { return active; }

private:
  bool active = false;
  bool warned = false;
  unsigned long startedAt = 0;
};

struct RoundGestures
{
  RoundPress start;
  RoundPress stop;
  RoundPress reset;

  bool menuRequested(unsigned long now, bool chord)
  {
    if (!chord || !menuHeld)
    {
      menuHeld = chord;
      menuStartedAt = now;
      return false;
    }
    if (now - menuStartedAt < MENU_HOLD_MS) { return false; }
    menuHeld = false;
    return true;
  }

private:
  bool menuHeld = false;
  unsigned long menuStartedAt = 0;
};
