/*
 * src/render/spotlight.h
 * Spotlight state (mode, color, size).  Pure data; no gs_* calls here.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <cstdint>

enum class SpotlightMode : uint8_t {
    Ring       = 0,
    Filled     = 1,
    Crosshair  = 2,
    Dim        = 3,   /* full-dim with punched hole */
};

struct SpotlightState {
    SpotlightMode mode       = SpotlightMode::Ring;
    float colorR             = 1.0f;
    float colorG             = 1.0f;
    float colorB             = 0.0f;
    float opacity            = 0.6f;   /* 0-1 */
    float diameter           = 52.0f;  /* source-space pixels */
    float ringWidth          = 24.0f;
    float feather            = 0.0f;
    float dimOpacity         = 0.59f;  /* for Dim mode */
    bool  enabled            = true;

    /* Glow */
    bool  showGlow           = false;
    float glowR              = 1.0f;
    float glowG              = 1.0f;
    float glowB              = 1.0f;
    float glowWidth          = 5.0f;

    /* Hold-to-show */
    bool  holdToShow         = false;

    /* Cursor position in source-local pixels (updated by highlight_filter) */
    float cursorX            = 0.0f;
    float cursorY            = 0.0f;
    bool  cursorVisible      = false;
};

SpotlightMode spotlightModeFromString(const char *str);
const char *spotlightModeToString(SpotlightMode mode);
void zoomSpotlight(SpotlightState &s, float delta);
