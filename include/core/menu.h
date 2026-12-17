#pragma once

#include "hw_context.h"
#include "round_settings.h"

/// Initialize menu with button references.
void menuInit(HwButtons& buttons);

/// Enter the menu. Call when menu entry conditions are met.
void menuEnter(unsigned long currentMillis);

/// Process menu input and display. Returns true while menu is active.
/// When it returns false, the menu has exited and round handling should resume.
bool menuTick(unsigned long currentMillis, RoundSettings& settings, void (*clearMatchSession)());
