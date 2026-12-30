/*
 * src/desktop/desktop_renderer.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>

#include <cmath>
#include <cstring>

#include "desktop_renderer.h"

namespace DesktopRenderer {

namespace {

inline BYTE b8(float v) { return static_cast<BYTE>(std::lround(std::max(0.0f, std::min(1.0f, v)) * 255.0f)); }
inline Gdiplus::Color col(float r, float g, float b, float a) { return Gdiplus::Color(b8(a), b8(r), b8(g), b8(b)); }

inline float easeOutCubic(float t) { const float f = 1.0f - t; return 1.0f - f * f * f; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

void ring(Gdiplus::Graphics &g, float cx, float cy, float radius, float width, const Gdiplus::Color &c) {
    if (radius <= 0.0f || c.GetA() == 0)
        return;
    Gdiplus::Pen pen(c, std::max(width, 1.0f));
    g.DrawEllipse(&pen, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
}

void disc(Gdiplus::Graphics &g, float cx, float cy, float radius, const Gdiplus::Color &c) {
    if (radius <= 0.0f || c.GetA() == 0)
        return;
    Gdiplus::SolidBrush b(c);
    g.FillEllipse(&b, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
}

float rippleRadiusMax(const DVRipple &r) { return std::max(r.diamStart, r.diamEnd) * 0.5f + r.lineWidth + 4.0f; }

} // namespace

Rect bounds(const DesktopVisual &v) {
    int l = INT_MAX, t = INT_MAX, r = INT_MIN, b = INT_MIN;
    auto add = [&](float x0, float y0, float x1, float y1) {
        l = std::min(l, static_cast<int>(std::floor(x0))); t = std::min(t, static_cast<int>(std::floor(y0)));
        r = std::max(r, static_cast<int>(std::ceil(x1)));  b = std::max(b, static_cast<int>(std::ceil(y1)));
    };
    if (v.spot.visible && v.spot.mode != 3) {
        const float R = v.spot.diameter * 0.5f + (v.spot.glow ? v.spot.glowWidth + 6.0f : 6.0f);
        add(v.spot.x - R, v.spot.y - R, v.spot.x + R, v.spot.y + R);
    }
    for (const DVRipple &rp : v.ripples) {
        const float R = rippleRadiusMax(rp);
        add(rp.x - R, rp.y - R, rp.x + R, rp.y + R);
    }
    if (v.osd.visible && v.osd.bgra && v.osd.alpha > 0.002f)
        add(v.osd.x, v.osd.y, v.osd.x + static_cast<float>(v.osd.w), v.osd.y + static_cast<float>(v.osd.h));
    Rect out;
    if (l == INT_MAX)
        return out;
    out.l = std::max(0, l);
    out.t = std::max(0, t);
    out.r = std::min(v.vw, r);
    out.b = std::min(v.vh, b);
    return out;
}

bool draw(uint8_t *buf, int w, int h, int bx, int by, const DesktopVisual &v) {
    if (!buf || w <= 0 || h <= 0)
        return false;
    std::memset(buf, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);

    Gdiplus::Bitmap target(w, h, w * 4, PixelFormat32bppPARGB, buf);
    if (target.GetLastStatus() != Gdiplus::Ok)
        return false;
    Gdiplus::Graphics g(&target);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    const float ox = static_cast<float>(bx), oy = static_cast<float>(by);

    /* spotlight ------------------------------------------------------------- */
    const DVSpot &s = v.spot;
    if (s.visible && s.mode != 3) {
        const float cx = s.x - ox, cy = s.y - oy, R = s.diameter * 0.5f;
        if (s.mode == 0) {                                   /* Ring: covers radius [R - width, R] */
            if (s.glow) {
                for (int i = 1; i <= 5; ++i) {
                    const float gr = R + static_cast<float>(i) * (s.glowWidth / 5.0f);
                    const float ga = 0.6f * (1.0f - static_cast<float>(i) / 6.0f);
                    ring(g, cx, cy, gr, 1.0f + s.glowWidth / 5.0f, col(s.gr, s.gg, s.gb, ga));
                }
            }
            const float w2 = std::min(std::max(s.ringWidth, 1.0f), R * 2.0f);
            if (w2 >= R)  disc(g, cx, cy, R, col(s.r, s.g, s.b, s.opacity));
            else          ring(g, cx, cy, R - w2 * 0.5f, w2, col(s.r, s.g, s.b, s.opacity));
        } else if (s.mode == 1) {                            /* Filled disc */
            disc(g, cx, cy, R, col(s.r, s.g, s.b, s.opacity));
        } else {                                             /* Crosshair + outline */
            Gdiplus::Pen pen(col(s.r, s.g, s.b, s.opacity), 2.0f);
            g.DrawLine(&pen, cx - R, cy, cx + R, cy);
            g.DrawLine(&pen, cx, cy - R, cx, cy + R);
            ring(g, cx, cy, R, 2.0f, col(s.r, s.g, s.b, s.opacity));
        }
    }

    /* ripples ---------------------------------------------------------------- */
    for (const DVRipple &rp : v.ripples) {
        float t = std::max(0.0f, std::min(1.0f, rp.age / std::max(rp.duration, 0.001f)));
        if (rp.easeOut) t = easeOutCubic(t);
        const float r = lerp(rp.diamStart, rp.diamEnd, t) * 0.5f;
        const float a = lerp(rp.alphaStart, rp.alphaEnd, t);
        const float lw = std::max(rp.lineWidth, 1.0f);
        const float cx = rp.x - ox, cy = rp.y - oy;
        if (rp.filled)     disc(g, cx, cy, r, col(rp.r, rp.g, rp.b, a * 0.3f));
        ring(g, cx, cy, r, lw, col(rp.r, rp.g, rp.b, a));
        if (rp.doubleRing) ring(g, cx, cy, r * 0.6f, lw * 0.7f, col(rp.r, rp.g, rp.b, a * 0.5f));
    }

    /* keystroke box ------------------------------------------------------------- */
    if (v.osd.visible && v.osd.bgra && v.osd.w > 0 && v.osd.h > 0 && v.osd.alpha > 0.002f) {
        Gdiplus::Bitmap src(v.osd.w, v.osd.h, v.osd.w * 4, PixelFormat32bppARGB, const_cast<BYTE *>(v.osd.bgra));
        Gdiplus::ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0},
                                    {0, 0, 0, std::max(0.0f, std::min(1.0f, v.osd.alpha)), 0}, {0, 0, 0, 0, 1}}};
        Gdiplus::ImageAttributes ia;
        ia.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault, Gdiplus::ColorAdjustTypeBitmap);
        g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        g.DrawImage(&src, Gdiplus::Rect(static_cast<INT>(std::lround(v.osd.x - ox)), static_cast<INT>(std::lround(v.osd.y - oy)),
                                       v.osd.w, v.osd.h),
                    0, 0, v.osd.w, v.osd.h, Gdiplus::UnitPixel, &ia);
    }
    g.Flush(Gdiplus::FlushIntentionSync);
    return true;
}

} // namespace DesktopRenderer
