#pragma once

#include "hw_context.h"

class RoundLoop
{
public:
  void setInitialProvisioning(bool active) { provisioning = active; }
  bool isProvisioning() const { return provisioning; }
  void tick(unsigned long now, HwButtons& buttons);

private:
  bool provisioning = false;
  bool bootGraceComplete = false;
  unsigned long cooldownStarted = 0;
  bool coolingDown = false;
  unsigned long lastWebStatePublishAt = 0;
  bool hasPublishedWebState = false;
};
