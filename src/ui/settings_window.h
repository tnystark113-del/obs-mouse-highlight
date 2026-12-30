/*
 * src/ui/settings_window.h
 * Separate "Mouse Highlight" settings window, opened from OBS's Tools menu.
 *
 * Plain Win32 + GDI+ (custom dark theme), NOT Qt: it therefore works in every
 * build flavour and is independent of the Qt version OBS ships.  It runs on
 * OBS's UI thread (the Tools-menu callback's thread).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

namespace SettingsWindow {

/* Create the window (or bring the open one to the front). UI thread only. */
void show();

/* Close it without applying (used on module unload). */
void close();

bool isOpen();

} // namespace SettingsWindow

/* Exported so scripts/tests can open the window without the Tools menu. */
#include <util/c99defs.h>   /* EXPORT: same macro OBS uses for obs_module_* */
extern "C" EXPORT void mh_open_settings(void);
