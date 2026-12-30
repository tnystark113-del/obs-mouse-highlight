/*
 * src/desktop/desktop_overlay.h
 * "Desktop overlay": the same spotlight / ripples / keystroke box drawn on the
 * REAL screen, so you see them while you work (not only inside the OBS video).
 *
 * - Own thread; own HighlightEngine of kind Desktop (all logic is shared with
 *   the OBS filter); CPU (GDI+) drawing into click-through layered windows.
 * - The windows are excluded from screen capture (SetWindowDisplayAffinity
 *   WDA_EXCLUDEFROMCAPTURE), so OBS Display Capture does NOT record them: the
 *   OBS filter still draws the effects into the video, exactly once.
 * - Switched on by the "desktop_overlay" setting of any Mouse Highlight source.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>

namespace DesktopOverlay {

/* Called by every Mouse Highlight source when its settings change. */
void onSettings(obs_data_t *settings, bool wantDesktop);

/* A source was destroyed: switch the overlay off if nobody wants it any more. */
void onEngineRemoved();

/* Module unload. */
void shutdown();

bool isRunning();

} // namespace DesktopOverlay
