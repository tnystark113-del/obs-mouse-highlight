/*
 * src/config/presets.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "presets.h"
#include <cstdio>
#include <cstring>

/* OBS colour ints are 0xAABBGGRR. */
#define RGB_(r, g, b) (static_cast<long long>((0xFFu << 24) | ((unsigned)(b) << 16) | ((unsigned)(g) << 8) | (unsigned)(r)))

namespace {

void ripple(obs_data_t *s, const char *p, long long color, double dStart, double dEnd, double width,
            double dur, bool filled, bool dbl) {
    char k[64];
    std::snprintf(k, sizeof(k), "%s_color", p);       obs_data_set_int(s, k, color);
    std::snprintf(k, sizeof(k), "%s_diam_start", p);  obs_data_set_double(s, k, dStart);
    std::snprintf(k, sizeof(k), "%s_diam_end", p);    obs_data_set_double(s, k, dEnd);
    std::snprintf(k, sizeof(k), "%s_line_width", p);  obs_data_set_double(s, k, width);
    std::snprintf(k, sizeof(k), "%s_duration", p);    obs_data_set_double(s, k, dur);
    std::snprintf(k, sizeof(k), "%s_filled", p);      obs_data_set_bool(s, k, filled);
    std::snprintf(k, sizeof(k), "%s_double_ring", p); obs_data_set_bool(s, k, dbl);
}

void spot(obs_data_t *s, const char *mode, long long color, double opacity, double diameter,
          double ring, double feather, double dim) {
    obs_data_set_string(s, "spotlight_mode", mode);
    obs_data_set_int(s, "spotlight_color", color);
    obs_data_set_double(s, "spotlight_opacity", opacity);
    obs_data_set_double(s, "spotlight_diameter", diameter);
    obs_data_set_double(s, "ring_width", ring);
    obs_data_set_double(s, "spotlight_feather", feather);
    obs_data_set_double(s, "dim_opacity", dim);
}

} // namespace

const std::vector<std::string> &Presets::names() {
    static const std::vector<std::string> n = {"Presentation", "Tutorial", "Minimal", "HighContrast"};
    return n;
}

bool Presets::apply(const char *name, obs_data_t *s) {
    if (!name || !s)
        return false;

    if (!std::strcmp(name, "Presentation")) {
        spot(s, "Ring", RGB_(0xFF, 0xE0, 0x00), 0.65, 64, 8, 1, 0.55);
        ripple(s, "left_ripple", RGB_(0xFF, 0x30, 0x30), 24, 140, 5, 0.5, false, false);
        ripple(s, "right_ripple", RGB_(0x40, 0xC8, 0xFF), 24, 140, 5, 0.5, false, false);
        ripple(s, "middle_ripple", RGB_(0xFF, 0xB3, 0x44), 24, 140, 5, 0.5, false, false);
        obs_data_set_bool(s, "osd_enabled", true);
        obs_data_set_string(s, "osd_mode", "Shortcuts");
        obs_data_set_bool(s, "osd_history", false);
        obs_data_set_int(s, "osd_font_size", 28);
        obs_data_set_int(s, "osd_duration_ms", 2000);
    } else if (!std::strcmp(name, "Tutorial")) {
        spot(s, "Dim", RGB_(0xFF, 0xFF, 0x00), 0.6, 240, 8, 24, 0.55);
        ripple(s, "left_ripple", RGB_(0xFF, 0xE0, 0x00), 30, 170, 6, 0.6, false, true);
        ripple(s, "right_ripple", RGB_(0x40, 0xC8, 0xFF), 30, 170, 6, 0.6, false, true);
        ripple(s, "middle_ripple", RGB_(0xFF, 0xB3, 0x44), 30, 170, 6, 0.6, false, true);
        obs_data_set_bool(s, "osd_enabled", true);
        obs_data_set_string(s, "osd_mode", "All");
        obs_data_set_bool(s, "osd_history", true);
        obs_data_set_int(s, "osd_history_count", 4);
        obs_data_set_int(s, "osd_font_size", 26);
        obs_data_set_int(s, "osd_duration_ms", 3500);
    } else if (!std::strcmp(name, "Minimal")) {
        spot(s, "Ring", RGB_(0xFF, 0xFF, 0xFF), 0.45, 36, 3, 1, 0.4);
        ripple(s, "left_ripple", RGB_(0xFF, 0xFF, 0xFF), 14, 70, 3, 0.35, false, false);
        ripple(s, "right_ripple", RGB_(0xFF, 0xFF, 0xFF), 14, 70, 3, 0.35, false, false);
        ripple(s, "middle_ripple", RGB_(0xFF, 0xFF, 0xFF), 14, 70, 3, 0.35, false, false);
        obs_data_set_bool(s, "osd_enabled", false);
    } else if (!std::strcmp(name, "HighContrast")) {
        spot(s, "Filled", RGB_(0xFF, 0xFF, 0x00), 0.40, 96, 10, 2, 0.7);
        ripple(s, "left_ripple", RGB_(0xFF, 0x00, 0x00), 30, 190, 10, 0.6, true, false);
        ripple(s, "right_ripple", RGB_(0x00, 0xFF, 0xFF), 30, 190, 10, 0.6, true, false);
        ripple(s, "middle_ripple", RGB_(0xFF, 0x00, 0xFF), 30, 190, 10, 0.6, true, false);
        obs_data_set_bool(s, "osd_enabled", true);
        obs_data_set_string(s, "osd_mode", "Shortcuts");
        obs_data_set_int(s, "osd_bg_color", RGB_(0x00, 0x00, 0x00));
        obs_data_set_int(s, "osd_bg_opacity", 255);
        obs_data_set_int(s, "osd_font_color", RGB_(0xFF, 0xFF, 0xFF));
        obs_data_set_bool(s, "osd_font_bold", true);
        obs_data_set_int(s, "osd_font_size", 32);
    } else {
        return false;
    }
    return true;
}
