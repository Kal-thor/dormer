// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Colour scheme outside Plasma (Windows, other desktops): Breeze or Breeze Dark, matching the system's light/dark
// setting and following changes to it. Does nothing under Plasma, where the platform theme provides the scheme.
// DORMER_DEBUG_THEME=1 logs each decision (with QT_FORCE_STDERR_LOGGING=1 on Windows to see it on stderr).
namespace AppTheme
{
void init();
}
