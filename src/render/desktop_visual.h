/*
 * src/render/desktop_visual.h
 * Plain-data description of what the DESKTOP overlay must draw this frame.
 * The engine fills it (it owns all the logic: idle, hold-to-show, held colour,
 * ripples, keystroke text ...); the CPU renderer only turns it into pixels.
 *
 * All coordinates are VIRTUAL-SCREEN-LOCAL pixels (0,0 = top-left of the
 * union of all monitors), so negative monitor origins are not special.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <cstdint>
#include <vector>

struct DVSpot {
    bool  visible = false;
    int   mode = 0;                     /* 0 Ring, 1 Filled, 2 Crosshair, 3 Dim */
    float x = 0, y = 0;                 /* cursor */
    float diameter = 52, ringWidth = 10, opacity = 0.6f;
    float r = 1, g = 1, b = 0;          /* 0-1, sRGB */
    bool  glow = false;
    float gr = 1, gg = 1, gb = 1, glowWidth = 5;
    float dimOpacity = 0.59f;
};

struct DVRipple {
    float x = 0, y = 0, age = 0, duration = 0.5f;
    float diamStart = 20, diamEnd = 120, lineWidth = 4;
    float alphaStart = 1, alphaEnd = 0.2f;
    float r = 1, g = 0, b = 0;
    bool  filled = false, doubleRing = false;
    bool  easeOut = true;
};

struct DVOsd {
    bool           visible = false;
    const uint8_t *bgra = nullptr;      /* non-premultiplied ARGB bitmap, w*h*4 bytes */
    int            w = 0, h = 0;
    float          alpha = 0;           /* fade 0-1 */
    float          x = 0, y = 0;        /* top-left */
};

struct DesktopVisual {
    int vx = 0, vy = 0, vw = 0, vh = 0;        /* virtual screen origin (screen coords) and size */
    int curL = 0, curT = 0, curR = 0, curB = 0; /* monitor under the cursor (virtual-local) */
    DVSpot spot;
    std::vector<DVRipple> ripples;
    DVOsd osd;
};
