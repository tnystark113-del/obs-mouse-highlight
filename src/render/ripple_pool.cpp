/*
 * src/render/ripple_pool.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "ripple_pool.h"
#include <algorithm>

void RipplePool::reset() {
    for (auto &r : _pool)
        r.active = false;
}

void RipplePool::addRipple(float cx, float cy, const RippleConfig &cfg) {
    int slot = -1;
    for (int i = 0; i < MH_RIPPLE_POOL; ++i) {
        if (!_pool[i].active) { slot = i; break; }
    }
    if (slot < 0) { /* pool full: steal the oldest */
        float oldest = -1.0f;
        for (int i = 0; i < MH_RIPPLE_POOL; ++i) {
            if (_pool[i].age > oldest) { oldest = _pool[i].age; slot = i; }
        }
    }
    Ripple &r = _pool[slot];
    r.cx = cx;
    r.cy = cy;
    r.age = 0.0f;
    r.cfg = cfg;
    r.cfg.duration = std::max(cfg.duration, 0.05f); /* never divide by zero */
    r.active = true;
}

void RipplePool::tick(float dt) {
    if (dt < 0.0f)
        dt = 0.0f;
    for (auto &r : _pool) {
        if (!r.active)
            continue;
        r.age += dt;
        if (r.age >= r.cfg.duration)
            r.active = false;
    }
}

bool RipplePool::hasActive() const {
    for (const auto &r : _pool)
        if (r.active)
            return true;
    return false;
}

void RipplePool::fill(RippleUniforms &out) const {
    int n = 0;
    for (const auto &r : _pool) {
        if (!r.active)
            continue;
        out.a[n][0] = r.cx;
        out.a[n][1] = r.cy;
        out.a[n][2] = r.age;
        out.a[n][3] = r.cfg.duration;
        out.b[n][0] = r.cfg.diamStart;
        out.b[n][1] = r.cfg.diamEnd;
        out.b[n][2] = r.cfg.lineWidth;
        out.b[n][3] = (r.cfg.easing == RippleEasing::EaseOutCubic) ? 1.0f : 0.0f;
        out.c[n][0] = r.cfg.alphaStart;
        out.c[n][1] = r.cfg.alphaEnd;
        out.c[n][2] = r.cfg.filled ? 1.0f : 0.0f;
        out.c[n][3] = r.cfg.doubleRing ? 1.0f : 0.0f;
        out.color[n][0] = r.cfg.colorR;
        out.color[n][1] = r.cfg.colorG;
        out.color[n][2] = r.cfg.colorB;
        out.color[n][3] = r.cfg.colorA;
        ++n;
    }
    /* Zero the unused tail so the whole constant buffer is deterministic. */
    for (int i = n; i < MH_RIPPLE_POOL; ++i) {
        for (int k = 0; k < 4; ++k) {
            out.a[i][k] = 0.0f; out.b[i][k] = 0.0f;
            out.c[i][k] = 0.0f; out.color[i][k] = 0.0f;
        }
        out.a[i][3] = 1.0f; /* duration 1 -> no division by zero in shader */
    }
    out.count = n;
}
