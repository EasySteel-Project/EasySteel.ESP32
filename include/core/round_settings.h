#pragma once

#include "domain_limits.h"
#include "i18n.h"
#include "round_mode.h"

struct RoundSettings
{
  int targetCount = MAX_TARGETS;
  RoundMode mode = RoundMode::Competition;
  int preparationDelay = 0;
  int screensaverTimeout = 5;
  Language language = Language::DE;

  bool setPreparationDelay(int seconds)
  {
    if (seconds < 0 || seconds > 30)
    {
      return false;
    }
    preparationDelay = seconds;
    return true;
  }
};
