/*
 * src/desktop/desktop_renderer.h
 * CPU (GDI+) renderer for the desktop overlay.  Pure function of a
 * DesktopVisual: no windows, no OBS - so it can be unit tested.
 *
 * "Dim" mode is NOT drawn here (it needs the whole monitor); the overlay uses
 * a separate region-cut window for it.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <cstdint>
#include "../render/desktop_visual.h"

namespace DesktopRenderer {

struct Rect { int l = 0, t = 0, r = 0, b = 0; bool empty() const { return r <= l || b <= t; } };

/* Bounding box (virtual-local, clamped to the virtual screen) of everything
 * draw() will paint. Empty rect = nothing to show. */
Rect bounds(const DesktopVisual &v);

/* Paint into a premultiplied-alpha 32bpp BGRA buffer of size w x h whose
 * top-left corresponds to (bx, by) in virtual-local coordinates.
 * The buffer is cleared to transparent first.  GDI+ must be started by the
 * calling thread.  Returns false if GDI+ drawing failed. */
bool draw(uint8_t *premultBgra, int w, int h, int bx, int by, const DesktopVisual &v);

} // namespace DesktopRenderer
