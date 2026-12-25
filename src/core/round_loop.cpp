#include "round_loop.h"

#include "buzzer.h"
#include "network.h"
#include "round_controller.h"
#include "web_server.h"

static constexpr unsigned long BOOT_GRACE_PERIOD_MS = 1000;
static constexpr unsigned long COOLDOWN_MS = 300;
static constexpr unsigned long WEB_STATE_PUBLISH_INTERVAL_MS = 50;

void RoundLoop::tick(unsigned long now, HwButtons& buttons)
{
  buzzerTick(now);
  if (!bootGraceComplete && now > BOOT_GRACE_PERIOD_MS)
  {
    bootGraceComplete = true;
  }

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
      buttons.start.consumeCurrentPress();
      buttons.stop.consumeCurrentPress();
      buttons.reset.consumeCurrentPress();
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
    if (!hasPublishedWebState || now - lastWebStatePublishAt >= WEB_STATE_PUBLISH_INTERVAL_MS)
    {
      webServerPublishState();
      lastWebStatePublishAt = now;
      hasPublishedWebState = true;
    }
    return;
  }

  // Consume presses during provisioning to avoid stale edges from boot-held buttons.
  const bool startPressed = buttons.start.wasPressed();
  const bool stopPressed = buttons.stop.wasPressed();
  const bool resetPressed = buttons.reset.wasPressed();
  const bool anyPressed = startPressed || stopPressed || resetPressed;
  if (anyPressed && bootGraceComplete)
  {
    networkStopProvisioningAndSetManual();
    provisioning = false;
    cooldownStarted = now;
    coolingDown = true;
  }
}
