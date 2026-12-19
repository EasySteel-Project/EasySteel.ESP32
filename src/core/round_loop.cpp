#include "round_loop.h"

#include "buzzer.h"
#include "network.h"
#include "round_controller.h"
#include "web_server.h"

static constexpr unsigned long BOOT_GRACE_PERIOD_MS = 1000;
static constexpr unsigned long COOLDOWN_MS = 300;

void RoundLoop::tick(unsigned long now, HwButtons& buttons)
{
  buzzerTick(now);

  if (webServerMaintenanceActive())
  {
    buttons.start.wasPressed();
    buttons.stop.wasPressed();
    buttons.reset.wasPressed();
    return;
  }

  if (coolingDown)
  {
    if (now - cooldownStarted < COOLDOWN_MS)
    {
      return;
    }
    coolingDown = false;
  }

  const bool nowProvisioning = networkIsProvisioning();
  if (nowProvisioning && !provisioning)
  {
    provisioning = true;
    buttons.start.wasPressed();
    buttons.stop.wasPressed();
    buttons.reset.wasPressed();
    cooldownStarted = now;
    coolingDown = true;
    return;
  }
  provisioning = nowProvisioning;

  if (!provisioning)
  {
    roundControllerTick(now);
    webServerPublishState();
    return;
  }

  // Consume presses during provisioning to avoid stale edges from boot-held buttons.
  bool anyPressed = buttons.start.wasPressed() || buttons.stop.wasPressed() || buttons.reset.wasPressed();
  if (anyPressed && now > BOOT_GRACE_PERIOD_MS)
  {
    networkStopProvisioningAndSetManual();
    provisioning = false;
    cooldownStarted = now;
    coolingDown = true;
  }
}
