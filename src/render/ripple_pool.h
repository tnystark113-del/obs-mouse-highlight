/*
 * src/render/ripple_pool.h
 * Fixed pool of 8 concurrent click ripples.
 *
 * All ripple data is exported to the shader as float4 arrays ONLY.  OBS packs
 * uniform arrays tightly (element size x count) while the compiled HLSL
 * constant buffer gives every scalar/float2 array element its own 16-byte
 * register; float4 elements are 16 bytes either way, so float4 arrays are the
 * only layout that is guaranteed to match.
 *
 * Thread ownership: graphics thread only (tick / render).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <cstdint>

static constexpr int MH_RIPPLE_POOL = 8;

enum class RippleEasing : uint8_t { Linear = 0, EaseOutCubic = 1 };

struct RippleConfig {
    float colorR = 1.0f, colorG = 0.0f, colorB = 0.0f, colorA = 1.0f; /* 0-1 */
    float diamStart = 20.0f, diamEnd = 120.0f;  /* pixels, source space */
    float lineWidth = 4.0f;                     /* pixels */
    float alphaStart = 1.0f, alphaEnd = 0.2f;   /* 0-1 */
    float duration = 0.5f;                      /* seconds */
    bool  filled = false;
    bool  doubleRing = false;
    RippleEasing easing = RippleEasing::Linear;
};

struct Ripple {
    float cx = 0.0f, cy = 0.0f;
    float age = 0.0f;
    RippleConfig cfg;
    bool  active = false;
};

/* Shader-ready data: four float4 arrays (see effect file). */
struct RippleUniforms {
    float a[MH_RIPPLE_POOL][4];     /* cx, cy, age, duration */
    float b[MH_RIPPLE_POOL][4];     /* diamStart, diamEnd, lineWidth, easing */
    float c[MH_RIPPLE_POOL][4];     /* alphaStart, alphaEnd, filled, doubleRing */
    float color[MH_RIPPLE_POOL][4]; /* r, g, b, a */
    int   count = 0;
};

class RipplePool {
public:
    RipplePool() = default;
    void reset();

    /* Spawn a ripple at source-local pixels; replaces the oldest when full. */
    void addRipple(float cx, float cy, const RippleConfig &cfg);

    /* Advance all ripples; call from video_tick. */
    void tick(float deltaSeconds);

    bool hasActive() const;

    /* Pack the active ripples for the shader. */
    void fill(RippleUniforms &out) const;

private:
    Ripple _pool[MH_RIPPLE_POOL];
};
