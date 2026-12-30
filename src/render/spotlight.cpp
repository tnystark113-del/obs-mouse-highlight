/*
 * src/render/spotlight.cpp
 * Spotlight helper implementation.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "spotlight.h"
#include <cstring>
#include <algorithm>

SpotlightMode spotlightModeFromString(const char *str) {
    if (!str) return SpotlightMode::Ring;
    if (strcmp(str, "Filled") == 0) return SpotlightMode::Filled;
    if (strcmp(str, "Crosshair") == 0) return SpotlightMode::Crosshair;
    if (strcmp(str, "Dim") == 0) return SpotlightMode::Dim;
    return SpotlightMode::Ring;
}

const char *spotlightModeToString(SpotlightMode mode) {
    switch (mode) {
    case SpotlightMode::Filled:    return "Filled";
    case SpotlightMode::Crosshair: return "Crosshair";
    case SpotlightMode::Dim:       return "Dim";
    case SpotlightMode::Ring:
    default:                       return "Ring";
    }
}

void zoomSpotlight(SpotlightState &s, float delta) {
    s.diameter = std::clamp(s.diameter + delta, 10.0f, 500.0f);
}
