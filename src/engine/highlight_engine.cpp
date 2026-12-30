/*
 * src/engine/highlight_engine.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <obs-module.h>
#include <util/base.h>
#include <util/bmem.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>

#include "highlight_engine.h"
#include "../actions/actions.h"
#include "../util/key_labels.h"
#include "../desktop/desktop_overlay.h"
#include "../config/presets.h"

#define LBL(key) obs_module_text("Prop." key)

namespace {

std::mutex                      s_regMtx;
std::vector<HighlightEngine *>  s_engines;

inline float srgbToLinear(float c) {
    return (c <= 0.04045f) ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

/* OBS colour int (0xAABBGGRR) -> floats */
inline void obsColor(int64_t v, float &r, float &g, float &b) {
    r = static_cast<float>(v & 0xFF) / 255.0f;
    g = static_cast<float>((v >> 8) & 0xFF) / 255.0f;
    b = static_cast<float>((v >> 16) & 0xFF) / 255.0f;
}

/* OBS colour int -> 0xRRGGBB (for GDI+ / annotation) */
inline uint32_t obsToRgb(int64_t v) {
    return static_cast<uint32_t>(((v & 0xFF) << 16) | (v & 0xFF00) | ((v >> 16) & 0xFF));
}

inline std::string lowerTrim(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    s = s.substr(a, b - a);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".exe") == 0)
        s.resize(s.size() - 4);
    return s;
}

std::vector<std::string> parseList(const char *csv) {
    std::vector<std::string> out;
    if (!csv)
        return out;
    std::string cur;
    for (const char *p = csv;; ++p) {
        if (*p == ',' || *p == ';' || *p == '\n' || *p == '\0') {
            std::string t = lowerTrim(cur);
            if (!t.empty())
                out.push_back(t);
            cur.clear();
            if (*p == '\0')
                break;
        } else {
            cur.push_back(*p);
        }
    }
    return out;
}

using KeyLabels::isModifierVk;
using KeyLabels::keyName;
using KeyLabels::modPrefix;

bool isShortcut(const MhEvent &ev) {
    if (ev.modifiers & (MH_MOD_CTRL | MH_MOD_ALT | MH_MOD_WIN))
        return true;
    if (ev.vk >= VK_F1 && ev.vk <= VK_F24)
        return true;
    return ev.vk == VK_ESCAPE || ev.vk == VK_SNAPSHOT || ev.vk == VK_INSERT || ev.vk == VK_DELETE ||
           ev.vk == VK_APPS; /* Context-menu key (also what the Copilot key can be remapped to) */
}

void defRipple(obs_data_t *s, const char *prefix, uint32_t obsColorVal) {
    char key[64];
    std::snprintf(key, sizeof(key), "%s_color", prefix);       obs_data_set_default_int(s, key, static_cast<long long>(obsColorVal));
    std::snprintf(key, sizeof(key), "%s_alpha_start", prefix); obs_data_set_default_double(s, key, 1.0);
    std::snprintf(key, sizeof(key), "%s_alpha_end", prefix);   obs_data_set_default_double(s, key, 0.2);
    std::snprintf(key, sizeof(key), "%s_diam_start", prefix);  obs_data_set_default_double(s, key, 20.0);
    std::snprintf(key, sizeof(key), "%s_diam_end", prefix);    obs_data_set_default_double(s, key, 120.0);
    std::snprintf(key, sizeof(key), "%s_line_width", prefix);  obs_data_set_default_double(s, key, 4.0);
    std::snprintf(key, sizeof(key), "%s_duration", prefix);    obs_data_set_default_double(s, key, 0.5);
    std::snprintf(key, sizeof(key), "%s_filled", prefix);      obs_data_set_default_bool(s, key, false);
    std::snprintf(key, sizeof(key), "%s_double_ring", prefix); obs_data_set_default_bool(s, key, false);
    std::snprintf(key, sizeof(key), "%s_easing", prefix);      obs_data_set_default_string(s, key, "ease_out");
}

void addRippleGroup(obs_properties_t *parent, const char *prefix, const char *groupLabel) {
    obs_properties_t *g = obs_properties_create();
    char key[64];
    std::snprintf(key, sizeof(key), "%s_color", prefix);
    obs_properties_add_color(g, key, LBL("ripple_color"));
    std::snprintf(key, sizeof(key), "%s_alpha_start", prefix);
    obs_properties_add_float_slider(g, key, LBL("ripple_alpha_start"), 0.0, 1.0, 0.01);
    std::snprintf(key, sizeof(key), "%s_alpha_end", prefix);
    obs_properties_add_float_slider(g, key, LBL("ripple_alpha_end"), 0.0, 1.0, 0.01);
    std::snprintf(key, sizeof(key), "%s_diam_start", prefix);
    obs_properties_add_float_slider(g, key, LBL("ripple_diam_start"), 2.0, 600.0, 1.0);
    std::snprintf(key, sizeof(key), "%s_diam_end", prefix);
    obs_properties_add_float_slider(g, key, LBL("ripple_diam_end"), 2.0, 800.0, 1.0);
    std::snprintf(key, sizeof(key), "%s_line_width", prefix);
    obs_properties_add_float_slider(g, key, LBL("ripple_line_width"), 1.0, 60.0, 1.0);
    std::snprintf(key, sizeof(key), "%s_duration", prefix);
    obs_properties_add_float_slider(g, key, LBL("ripple_duration"), 0.05, 3.0, 0.05);
    std::snprintf(key, sizeof(key), "%s_easing", prefix);
    obs_property_t *e = obs_properties_add_list(g, key, LBL("ripple_easing"), OBS_COMBO_TYPE_LIST,
                                                OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(e, obs_module_text("Value.linear"), "linear");
    obs_property_list_add_string(e, obs_module_text("Value.ease_out"), "ease_out");
    std::snprintf(key, sizeof(key), "%s_filled", prefix);
    obs_properties_add_bool(g, key, LBL("ripple_filled"));
    std::snprintf(key, sizeof(key), "%s_double_ring", prefix);
    obs_properties_add_bool(g, key, LBL("ripple_double_ring"));
    std::snprintf(key, sizeof(key), "%s_group", prefix);
    obs_properties_add_group(parent, key, groupLabel, OBS_GROUP_NORMAL, g);
}

int holdKeyToVk(const char *name) {
    if (!name || !*name) return VK_CONTROL;
    struct { const char *n; int vk; } map[] = {
        {"Ctrl", VK_CONTROL}, {"Alt", VK_MENU}, {"Shift", VK_SHIFT}, {"Win", VK_LWIN},
        {"CapsLock", VK_CAPITAL}, {"RightCtrl", VK_RCONTROL}, {"RightAlt", VK_RMENU},
        {"Space", VK_SPACE}, {"F9", VK_F9}, {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12}};
    for (const auto &m : map)
        if (std::strcmp(name, m.n) == 0) return m.vk;
    return VK_CONTROL;
}

using KeyLabels::normaliseCombo;

std::vector<std::string> parseIgnored(const char *text) {
    std::vector<std::string> out;
    if (!text) return out;
    std::string cur;
    for (const char *p = text;; ++p) {
        if (*p == ';' || *p == '\n' || *p == '\r' || *p == '\0') {
            std::string n = normaliseCombo(cur);
            if (!n.empty()) out.push_back(n);
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur.push_back(*p);
        }
    }
    return out;
}

/* Property button callbacks: `data` is the engine (the source's private data). */
bool btnAnnotToggle(obs_properties_t *, obs_property_t *, void *data) {
    auto *e = static_cast<HighlightEngine *>(data);
    if (e) { e->annotation().toggleActive(); HighlightEngine::refreshSwallowState(); }
    return false;
}
bool btnAnnotUndo(obs_properties_t *, obs_property_t *, void *data) {
    if (auto *e = static_cast<HighlightEngine *>(data)) e->annotation().undo();
    return false;
}
bool btnAnnotRedo(obs_properties_t *, obs_property_t *, void *data) {
    if (auto *e = static_cast<HighlightEngine *>(data)) e->annotation().redo();
    return false;
}
bool btnAnnotClear(obs_properties_t *, obs_property_t *, void *data) {
    if (auto *e = static_cast<HighlightEngine *>(data)) e->annotation().clear();
    return false;
}
bool btnAnnotSave(obs_properties_t *, obs_property_t *, void *data) {
    if (auto *e = static_cast<HighlightEngine *>(data)) Actions::saveAnnotationPng(e);
    return false;
}
bool btnApplyPreset(obs_properties_t *, obs_property_t *, void *data) {
    auto *e = static_cast<HighlightEngine *>(data);
    if (!e)
        return false;
    obs_data_t *s = obs_source_get_settings(e->self());
    const char *name = obs_data_get_string(s, "preset_choice");
    const bool ok = Presets::apply(name, s);
    if (ok)
        obs_source_update(e->self(), s);
    obs_data_release(s);
    return ok; /* true => refresh the properties UI so sliders show new values */
}

} // namespace

/* ── lifetime ──────────────────────────────────────────────────────────── */
HighlightEngine::HighlightEngine(obs_source_t *self, Kind kind) : _self(self), _kind(kind) {
    _osd = std::make_unique<OsdText>();
    _annotation = std::make_unique<AnnotationManager>();
    Monitors::refresh();

    if (_kind != Kind::Desktop) {            /* the desktop overlay is drawn on the CPU */
        obs_enter_graphics();
        char *path = obs_module_file("effects/mouse_highlight.effect");
        if (path) {
            char *err = nullptr;
            _effect = gs_effect_create_from_file(path, &err);
            if (!_effect)
                blog(LOG_ERROR, "[mouse-highlight] effect failed to compile (%s): %s", path, err ? err : "unknown");
            bfree(err);
            bfree(path);
        } else {
            blog(LOG_ERROR, "[mouse-highlight] effects/mouse_highlight.effect not found in the plugin data folder");
        }
        if (_effect) {
    #define P(var, name) var = gs_effect_get_param_by_name(_effect, name)
            P(_pImage, "image");           P(_pOsdTex, "OsdTex");         P(_pSourceSize, "SourceSize");
            P(_pSpotCursor, "SpotCursor"); P(_pSpotMode, "SpotMode");     P(_pSpotColor, "SpotColor");
            P(_pSpotDiameter, "SpotDiameter"); P(_pSpotRingWidth, "SpotRingWidth");
            P(_pSpotFeather, "SpotFeather");   P(_pSpotEnabled, "SpotEnabled");
            P(_pDimOpacity, "DimOpacity");     P(_pGlowColor, "GlowColor");
            P(_pGlowWidth, "GlowWidth");       P(_pGlowEnabled, "GlowEnabled");
            P(_pRippleA, "RippleA");       P(_pRippleB, "RippleB");       P(_pRippleC, "RippleC");
            P(_pRippleColor, "RippleColor");   P(_pRippleCount, "RippleCount");
            P(_pOsdRect, "OsdRect");       P(_pOsdEnabled, "OsdEnabled"); P(_pOsdAlpha, "OsdAlpha");
    #undef P
        }
        const uint8_t px[4] = {0, 0, 0, 0};
        const uint8_t *planes[1] = {px};
        _blank = gs_texture_create(1, 1, GS_RGBA, 1, planes, 0);
        _annotation->initGpu();
        obs_leave_graphics();
    }

    _sub = InputService::subscribe(false);

    std::lock_guard<std::mutex> lk(s_regMtx);
    s_engines.push_back(this);
}

HighlightEngine::~HighlightEngine() {
    {
        std::lock_guard<std::mutex> lk(s_regMtx);
        s_engines.erase(std::remove(s_engines.begin(), s_engines.end(), this), s_engines.end());
    }
    InputService::unsubscribe(_sub);
    _sub = nullptr;
    refreshSwallowState();

    if (_kind != Kind::Desktop) {
        obs_enter_graphics();
        _annotation->destroyGpu();
        _osd->destroyGpu();
        if (_blank) gs_texture_destroy(_blank);
        if (_effect) gs_effect_destroy(_effect);
        obs_leave_graphics();
        DesktopOverlay::onEngineRemoved();   /* last flagged source gone -> switch the overlay off */
    }
}

void HighlightEngine::forEach(const std::function<void(HighlightEngine &)> &fn) {
    std::lock_guard<std::mutex> lk(s_regMtx);
    for (HighlightEngine *e : s_engines)
        fn(*e);
}

void HighlightEngine::refreshSwallowState() {
    bool any = false;
    {
        std::lock_guard<std::mutex> lk(s_regMtx);
        for (HighlightEngine *e : s_engines)
            if (e->_kind != Kind::Desktop && e->_annotation && e->_annotation->isActive())
                any = true;
    }
    InputService::setSwallowLeftButton(any);
}

/* ── defaults / properties ─────────────────────────────────────────────── */
void HighlightEngine::getDefaults(obs_data_t *s) {
    obs_data_set_default_bool(s, "master_enabled", true);
    obs_data_set_default_bool(s, "spotlight_enabled", true);
    obs_data_set_default_bool(s, "ripple_enabled", true);
    obs_data_set_default_bool(s, "osd_enabled", true);
    obs_data_set_default_bool(s, "desktop_overlay", false);
    obs_data_set_default_int(s, "monitor_index", 0);

    obs_data_set_default_string(s, "spotlight_mode", "Ring");
    obs_data_set_default_int(s, "spotlight_color", MH_RGB(0xFF, 0xFF, 0x00));
    obs_data_set_default_double(s, "spotlight_opacity", 0.6);
    obs_data_set_default_double(s, "spotlight_diameter", 52.0);
    obs_data_set_default_double(s, "ring_width", 10.0);
    obs_data_set_default_double(s, "spotlight_feather", 0.0);
    obs_data_set_default_double(s, "dim_opacity", 0.59);
    obs_data_set_default_bool(s, "hold_to_show", false);
    obs_data_set_default_string(s, "hold_key", "Ctrl");
    obs_data_set_default_bool(s, "hide_idle", false);
    obs_data_set_default_double(s, "idle_seconds", 3.0);
    obs_data_set_default_bool(s, "use_held_color", false);
    obs_data_set_default_int(s, "held_color", MH_RGB(0x67, 0xD1, 0xF6));
    obs_data_set_default_bool(s, "show_glow", false);
    obs_data_set_default_int(s, "glow_color", MH_RGB(0xFF, 0xFF, 0xFF));
    obs_data_set_default_double(s, "glow_width", 5.0);

    defRipple(s, "left_ripple",   MH_RGB(0xFF, 0x00, 0x00));
    defRipple(s, "right_ripple",  MH_RGB(0x66, 0xDE, 0x93));
    defRipple(s, "middle_ripple", MH_RGB(0xFF, 0xB3, 0x44));

    obs_data_set_default_string(s, "osd_font_family", "Segoe UI");
    obs_data_set_default_int(s, "osd_font_size", 22);
    obs_data_set_default_bool(s, "osd_font_bold", false);
    obs_data_set_default_int(s, "osd_font_color", MH_RGB(0xFF, 0xFF, 0xFF));
    obs_data_set_default_int(s, "osd_bg_color", MH_RGB(0x1A, 0x1A, 0x2E));
    obs_data_set_default_int(s, "osd_bg_opacity", 200);
    obs_data_set_default_int(s, "osd_corner_radius", 8);
    obs_data_set_default_bool(s, "osd_shadow", true);
    obs_data_set_default_bool(s, "osd_fade_in", true);
    obs_data_set_default_int(s, "osd_duration_ms", 2000);
    obs_data_set_default_string(s, "osd_mode", "Shortcuts");
    obs_data_set_default_bool(s, "osd_show_mouse_clicks", true);
    obs_data_set_default_bool(s, "osd_repeat_counter", true);
    obs_data_set_default_bool(s, "osd_history", false);
    obs_data_set_default_int(s, "osd_history_count", 3);
    obs_data_set_default_string(s, "osd_exclude_list", "");
    obs_data_set_default_double(s, "osd_anchor_x", 0.5);
    obs_data_set_default_double(s, "osd_anchor_y", 0.9);
    obs_data_set_default_string(s, "osd_ignored", "Ctrl + Z");
    obs_data_set_default_int(s, "osd_offset_x", 0);
    obs_data_set_default_int(s, "osd_offset_y", 0);
    obs_data_set_default_int(s, "osd_width", 0);
    obs_data_set_default_int(s, "osd_height", 0);

    obs_data_set_default_string(s, "annot_tool", "Pen");
    obs_data_set_default_int(s, "annot_color", MH_RGB(0xFF, 0x30, 0x30));
    obs_data_set_default_double(s, "annot_width", 5.0);
    obs_data_set_default_double(s, "annot_opacity", 1.0);

    obs_data_set_default_string(s, "preset_choice", "Presentation");
}

obs_properties_t *HighlightEngine::buildProperties(Kind kind, HighlightEngine *engine) {
    Monitors::refresh();
    obs_properties_t *props = obs_properties_create();

    obs_properties_add_bool(props, "master_enabled", LBL("master_enabled"));
    obs_properties_add_bool(props, "spotlight_enabled", LBL("spotlight_enabled"));
    obs_properties_add_bool(props, "ripple_enabled", LBL("ripple_enabled"));
    obs_properties_add_bool(props, "osd_enabled", LBL("osd_enabled"));
    obs_properties_add_bool(props, "desktop_overlay", LBL("desktop_overlay"));

    obs_property_t *mon = obs_properties_add_list(props, "monitor_index", LBL("monitor_index"),
                                                  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(mon, obs_module_text(kind == Kind::Filter ? "Value.monitor_auto" : "Value.monitor_primary"), 0);
    for (const auto &m : Monitors::all())
        obs_property_list_add_int(mon, m.name.c_str(), m.index);

    /* Presets */
    obs_properties_t *pr = obs_properties_create();
    obs_property_t *pl = obs_properties_add_list(pr, "preset_choice", LBL("preset_choice"),
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    for (const auto &n : Presets::names())
        obs_property_list_add_string(pl, obs_module_text((std::string("Preset.") + n).c_str()), n.c_str());
    obs_properties_add_button2(pr, "preset_apply", LBL("preset_apply"), btnApplyPreset, engine);
    obs_properties_add_group(props, "preset_group", LBL("group_presets"), OBS_GROUP_NORMAL, pr);

    /* Spotlight */
    obs_properties_t *sp = obs_properties_create();
    obs_property_t *ml = obs_properties_add_list(sp, "spotlight_mode", LBL("spotlight_mode"),
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(ml, obs_module_text("Value.mode_ring"), "Ring");
    obs_property_list_add_string(ml, obs_module_text("Value.mode_filled"), "Filled");
    obs_property_list_add_string(ml, obs_module_text("Value.mode_crosshair"), "Crosshair");
    obs_property_list_add_string(ml, obs_module_text("Value.mode_dim"), "Dim");
    obs_properties_add_color(sp, "spotlight_color", LBL("spotlight_color"));
    obs_properties_add_float_slider(sp, "spotlight_opacity", LBL("spotlight_opacity"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sp, "spotlight_diameter", LBL("spotlight_diameter"), 10.0, 600.0, 1.0);
    obs_properties_add_float_slider(sp, "ring_width", LBL("ring_width"), 1.0, 120.0, 1.0);
    obs_properties_add_float_slider(sp, "spotlight_feather", LBL("spotlight_feather"), 0.0, 60.0, 1.0);
    obs_properties_add_float_slider(sp, "dim_opacity", LBL("dim_opacity"), 0.0, 1.0, 0.01);
    obs_properties_add_bool(sp, "hold_to_show", LBL("hold_to_show"));
    obs_property_t *hk = obs_properties_add_list(sp, "hold_key", LBL("hold_key"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    for (const char *k : {"Ctrl", "Alt", "Shift", "Win", "CapsLock", "RightCtrl", "RightAlt", "Space", "F9", "F10", "F11", "F12"})
        obs_property_list_add_string(hk, k, k);
    obs_properties_add_bool(sp, "hide_idle", LBL("hide_idle"));
    obs_properties_add_float_slider(sp, "idle_seconds", LBL("idle_seconds"), 0.5, 60.0, 0.5);
    obs_properties_add_bool(sp, "use_held_color", LBL("use_held_color"));
    obs_properties_add_color(sp, "held_color", LBL("held_color"));
    obs_properties_add_bool(sp, "show_glow", LBL("show_glow"));
    obs_properties_add_color(sp, "glow_color", LBL("glow_color"));
    obs_properties_add_float_slider(sp, "glow_width", LBL("glow_width"), 1.0, 40.0, 1.0);
    obs_properties_add_group(props, "spotlight_group", LBL("group_spotlight"), OBS_GROUP_NORMAL, sp);

    /* Ripples */
    addRippleGroup(props, "left_ripple", LBL("group_left_ripple"));
    addRippleGroup(props, "right_ripple", LBL("group_right_ripple"));
    addRippleGroup(props, "middle_ripple", LBL("group_middle_ripple"));

    /* OSD */
    obs_properties_t *osd = obs_properties_create();
    obs_property_t *om = obs_properties_add_list(osd, "osd_mode", LBL("osd_mode"), OBS_COMBO_TYPE_LIST,
                                                 OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(om, obs_module_text("Value.osd_shortcuts"), "Shortcuts");
    obs_property_list_add_string(om, obs_module_text("Value.osd_all"), "All");
    obs_properties_add_text(osd, "osd_font_family", LBL("osd_font_family"), OBS_TEXT_DEFAULT);
    obs_properties_add_int(osd, "osd_font_size", LBL("osd_font_size"), 8, 160, 1);
    obs_properties_add_bool(osd, "osd_font_bold", LBL("osd_font_bold"));
    obs_properties_add_color(osd, "osd_font_color", LBL("osd_font_color"));
    obs_properties_add_color(osd, "osd_bg_color", LBL("osd_bg_color"));
    obs_properties_add_int_slider(osd, "osd_bg_opacity", LBL("osd_bg_opacity"), 0, 255, 1);
    obs_properties_add_int_slider(osd, "osd_corner_radius", LBL("osd_corner_radius"), 0, 40, 1);
    obs_properties_add_bool(osd, "osd_shadow", LBL("osd_shadow"));
    obs_properties_add_bool(osd, "osd_fade_in", LBL("osd_fade_in"));
    obs_properties_add_int(osd, "osd_duration_ms", LBL("osd_duration_ms"), 200, 20000, 100);
    obs_properties_add_bool(osd, "osd_show_mouse_clicks", LBL("osd_show_mouse_clicks"));
    obs_properties_add_bool(osd, "osd_repeat_counter", LBL("osd_repeat_counter"));
    obs_properties_add_bool(osd, "osd_history", LBL("osd_history"));
    obs_properties_add_int(osd, "osd_history_count", LBL("osd_history_count"), 1, 10, 1);
    obs_properties_add_text(osd, "osd_exclude_list", LBL("osd_exclude_list"), OBS_TEXT_DEFAULT);
    obs_properties_add_float_slider(osd, "osd_anchor_x", LBL("osd_anchor_x"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(osd, "osd_anchor_y", LBL("osd_anchor_y"), 0.0, 1.0, 0.01);
    obs_properties_add_text(osd, "osd_ignored", LBL("osd_ignored"), OBS_TEXT_MULTILINE);
    obs_properties_add_int(osd, "osd_offset_x", LBL("osd_offset_x"), -2000, 2000, 1);
    obs_properties_add_int(osd, "osd_offset_y", LBL("osd_offset_y"), -2000, 2000, 1);
    obs_properties_add_int(osd, "osd_width", LBL("osd_width"), 0, 3840, 10);
    obs_properties_add_int(osd, "osd_height", LBL("osd_height"), 0, 1000, 5);
    obs_properties_add_group(props, "osd_group", LBL("group_osd"), OBS_GROUP_NORMAL, osd);

    /* Annotation */
    obs_properties_t *an = obs_properties_create();
    obs_property_t *tl = obs_properties_add_list(an, "annot_tool", LBL("annot_tool"), OBS_COMBO_TYPE_LIST,
                                                 OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(tl, obs_module_text("Value.tool_pen"), "Pen");
    obs_property_list_add_string(tl, obs_module_text("Value.tool_highlighter"), "Highlighter");
    obs_property_list_add_string(tl, obs_module_text("Value.tool_line"), "Line");
    obs_property_list_add_string(tl, obs_module_text("Value.tool_arrow"), "Arrow");
    obs_property_list_add_string(tl, obs_module_text("Value.tool_rect"), "Rect");
    obs_property_list_add_string(tl, obs_module_text("Value.tool_ellipse"), "Ellipse");
    obs_properties_add_color(an, "annot_color", LBL("annot_color"));
    obs_properties_add_float_slider(an, "annot_width", LBL("annot_width"), 1.0, 60.0, 1.0);
    obs_properties_add_float_slider(an, "annot_opacity", LBL("annot_opacity"), 0.05, 1.0, 0.05);
    obs_properties_add_button2(an, "annot_toggle", LBL("annot_toggle"), btnAnnotToggle, engine);
    obs_properties_add_button2(an, "annot_undo", LBL("annot_undo"), btnAnnotUndo, engine);
    obs_properties_add_button2(an, "annot_redo", LBL("annot_redo"), btnAnnotRedo, engine);
    obs_properties_add_button2(an, "annot_clear", LBL("annot_clear"), btnAnnotClear, engine);
    obs_properties_add_button2(an, "annot_save", LBL("annot_save"), btnAnnotSave, engine);
    obs_properties_add_group(props, "annot_group", LBL("group_annotation"), OBS_GROUP_NORMAL, an);

    return props;
}

/* ── update (UI thread) ────────────────────────────────────────────────── */
void HighlightEngine::loadRippleConfig(obs_data_t *s, const char *prefix, RippleConfig &out) {
    char key[64];
    auto D = [&](const char *suffix) {
        std::snprintf(key, sizeof(key), "%s_%s", prefix, suffix);
        return key;
    };
    float r, g, b;
    obsColor(obs_data_get_int(s, D("color")), r, g, b);
    out.colorR = r; out.colorG = g; out.colorB = b; out.colorA = 1.0f;
    out.alphaStart = static_cast<float>(obs_data_get_double(s, D("alpha_start")));
    out.alphaEnd = static_cast<float>(obs_data_get_double(s, D("alpha_end")));
    out.diamStart = static_cast<float>(obs_data_get_double(s, D("diam_start")));
    out.diamEnd = static_cast<float>(obs_data_get_double(s, D("diam_end")));
    out.lineWidth = static_cast<float>(obs_data_get_double(s, D("line_width")));
    out.duration = std::max(0.05f, static_cast<float>(obs_data_get_double(s, D("duration"))));
    out.filled = obs_data_get_bool(s, D("filled"));
    out.doubleRing = obs_data_get_bool(s, D("double_ring"));
    const char *e = obs_data_get_string(s, D("easing"));
    out.easing = (e && std::strcmp(e, "linear") == 0) ? RippleEasing::Linear : RippleEasing::EaseOutCubic;
}

void HighlightEngine::applyAnnotationSettings(obs_data_t *s) {
    const char *tool = obs_data_get_string(s, "annot_tool");
    const int64_t col = obs_data_get_int(s, "annot_color");
    const double width = obs_data_get_double(s, "annot_width");
    const double op = obs_data_get_double(s, "annot_opacity");

    /* Apply only when the value changed, so hotkey/runtime changes are not
     * overwritten by unrelated property edits. */
    if (_lastAnnotTool != (tool ? tool : "")) {
        _lastAnnotTool = tool ? tool : "";
        _annotation->setTool(annotationToolFromString(tool));
    }
    if (_lastAnnotColor != static_cast<uint32_t>(col & 0xFFFFFF)) {
        _lastAnnotColor = static_cast<uint32_t>(col & 0xFFFFFF);
        _annotation->setColor(obsToRgb(col));
    }
    if (_lastAnnotWidth != width) { _lastAnnotWidth = width; _annotation->setStrokeWidth(static_cast<float>(width)); }
    if (_lastAnnotOpacity != op)  { _lastAnnotOpacity = op;  _annotation->setOpacity(static_cast<float>(op)); }
}

void HighlightEngine::update(obs_data_t *s) {
    _master.store(obs_data_get_bool(s, "master_enabled"));
    _spotEnabled.store(obs_data_get_bool(s, "spotlight_enabled"));
    _rippleEnabled.store(obs_data_get_bool(s, "ripple_enabled"));
    _osdEnabled.store(obs_data_get_bool(s, "osd_enabled"));
    _monitorIndex.store(static_cast<int>(obs_data_get_int(s, "monitor_index")));
    const bool wantDesktop = obs_data_get_bool(s, "desktop_overlay");

    OsdConfig oc;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);

        _spot.mode = spotlightModeFromString(obs_data_get_string(s, "spotlight_mode"));
        obsColor(obs_data_get_int(s, "spotlight_color"), _spot.colorR, _spot.colorG, _spot.colorB);
        _spot.opacity = static_cast<float>(obs_data_get_double(s, "spotlight_opacity"));
        _spot.diameter = static_cast<float>(obs_data_get_double(s, "spotlight_diameter"));
        _spot.ringWidth = static_cast<float>(obs_data_get_double(s, "ring_width"));
        _spot.feather = static_cast<float>(obs_data_get_double(s, "spotlight_feather"));
        _spot.dimOpacity = static_cast<float>(obs_data_get_double(s, "dim_opacity"));
        _sx.holdToShow = obs_data_get_bool(s, "hold_to_show");
        _sx.holdVk = holdKeyToVk(obs_data_get_string(s, "hold_key"));
        _sx.hideIdle = obs_data_get_bool(s, "hide_idle");
        _sx.idleSeconds = std::max(0.5f, static_cast<float>(obs_data_get_double(s, "idle_seconds")));
        _sx.useHeldColor = obs_data_get_bool(s, "use_held_color");
        obsColor(obs_data_get_int(s, "held_color"), _sx.heldR, _sx.heldG, _sx.heldB);
        _spot.showGlow = obs_data_get_bool(s, "show_glow");
        obsColor(obs_data_get_int(s, "glow_color"), _spot.glowR, _spot.glowG, _spot.glowB);
        _spot.glowWidth = static_cast<float>(obs_data_get_double(s, "glow_width"));

        loadRippleConfig(s, "left_ripple", _rippleL);
        loadRippleConfig(s, "right_ripple", _rippleR);
        loadRippleConfig(s, "middle_ripple", _rippleM);

        const char *mode = obs_data_get_string(s, "osd_mode");
        _osdRt.shortcutsOnly = !(mode && std::strcmp(mode, "All") == 0);
        _osdRt.showMouse = obs_data_get_bool(s, "osd_show_mouse_clicks");
        _osdRt.repeat = obs_data_get_bool(s, "osd_repeat_counter");
        _osdRt.history = obs_data_get_bool(s, "osd_history");
        _osdRt.historyCount = static_cast<int>(std::max<int64_t>(1, obs_data_get_int(s, "osd_history_count")));
        _osdRt.anchorX = static_cast<float>(obs_data_get_double(s, "osd_anchor_x"));
        _osdRt.anchorY = static_cast<float>(obs_data_get_double(s, "osd_anchor_y"));
        _osdRt.excluded = parseList(obs_data_get_string(s, "osd_exclude_list"));
        _osdRt.ignored = parseIgnored(obs_data_get_string(s, "osd_ignored"));
        _osdRt.offsetX = static_cast<int>(obs_data_get_int(s, "osd_offset_x"));
        _osdRt.offsetY = static_cast<int>(obs_data_get_int(s, "osd_offset_y"));

        oc.fontFamily = obs_data_get_string(s, "osd_font_family");
        oc.fontSize = static_cast<int>(obs_data_get_int(s, "osd_font_size"));
        oc.fontBold = obs_data_get_bool(s, "osd_font_bold");
        oc.fontColor = obsToRgb(obs_data_get_int(s, "osd_font_color"));
        oc.bgColor = obsToRgb(obs_data_get_int(s, "osd_bg_color"));
        oc.bgOpacity = static_cast<uint8_t>(std::max<int64_t>(0, std::min<int64_t>(255, obs_data_get_int(s, "osd_bg_opacity"))));
        oc.cornerRadius = static_cast<int>(obs_data_get_int(s, "osd_corner_radius"));
        oc.shadow = obs_data_get_bool(s, "osd_shadow");
        oc.fadeIn = obs_data_get_bool(s, "osd_fade_in");
        oc.durationMs = static_cast<int>(obs_data_get_int(s, "osd_duration_ms"));
        oc.minWidth = static_cast<int>(obs_data_get_int(s, "osd_width"));
        oc.minHeight = static_cast<int>(obs_data_get_int(s, "osd_height"));
    }
    _osd->configure(oc);
    _osd->setEnabled(_master.load() && _osdEnabled.load());
    if (_kind != Kind::Desktop) {
        applyAnnotationSettings(s);
        _desktopFlag.store(wantDesktop);
        DesktopOverlay::onSettings(s, wantDesktop);   /* shows / hides the overlay and mirrors these settings */
    }
}

/* ── monitor mapping ───────────────────────────────────────────────────── */
void HighlightEngine::resolveMonitor(uint32_t srcW, uint32_t srcH, int32_t cx, int32_t cy,
                                     obs_source_t *capture) {
    if (_kind == Kind::Desktop) {            /* map to the union of all monitors */
        MhMonitor v;
        v.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        v.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        v.right = v.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        v.bottom = v.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
        std::lock_guard<std::mutex> lk(_monMtx);
        _mon = v;
        _monValid = true;
        return;
    }

    MhMonitor m;
    bool found = false;
    const int idx = _monitorIndex.load();

    if (idx > 0) {
        found = Monitors::byIndex(idx, m);
    } else if (_kind == Kind::Overlay) {
        /* Overlay "Auto" = primary monitor. */
        const auto list = Monitors::all();
        for (const auto &mm : list)
            if (mm.primary) { m = mm; found = true; break; }
        if (!found && !list.empty()) { m = list.front(); found = true; }
    } else {
        /* Filter "Auto": follow the Display Capture's own monitor when we can
         * read it (cached ~1 s), else fall back to a size heuristic. */
        if (capture && std::strcmp(obs_source_get_id(capture), "monitor_capture") == 0) {
            obs_data_t *cs = obs_source_get_settings(capture);
            const char *mid = obs_data_get_string(cs, "monitor_id");
            found = Monitors::byDeviceId(mid, m);
            obs_data_release(cs);
        }
        if (!found)
            found = Monitors::bestForSource(srcW, srcH, cx, cy, m);
    }

    std::lock_guard<std::mutex> lk(_monMtx);
    if (found) { _mon = m; _monValid = true; }
}

bool HighlightEngine::mapToSource(int32_t sx, int32_t sy, uint32_t srcW, uint32_t srcH,
                                  float &lx, float &ly) const {
    MhMonitor m;
    {
        std::lock_guard<std::mutex> lk(_monMtx);
        if (!_monValid || srcW == 0 || srcH == 0)
            return false;
        m = _mon;
    }
    if (m.width() <= 0 || m.height() <= 0)
        return false;
    lx = (static_cast<float>(sx - m.left) / static_cast<float>(m.width())) * static_cast<float>(srcW);
    ly = (static_cast<float>(sy - m.top) / static_cast<float>(m.height())) * static_cast<float>(srcH);
    return sx >= m.left && sx < m.right && sy >= m.top && sy < m.bottom;
}

bool HighlightEngine::currentMonitor(MhMonitor &out) const {
    std::lock_guard<std::mutex> lk(_monMtx);
    if (!_monValid)
        return false;
    out = _mon;
    return true;
}

/* ── OSD text composition ──────────────────────────────────────────────── */
bool HighlightEngine::foregroundExcluded() {
    std::vector<std::string> ex;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);
        ex = _osdRt.excluded;
    }
    if (ex.empty())
        return false;
    HWND fg = GetForegroundWindow();
    if (!fg)
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return false;
    wchar_t buf[MAX_PATH];
    DWORD n = MAX_PATH;
    std::string name;
    if (QueryFullProcessImageNameW(h, 0, buf, &n) && n > 0) {
        const wchar_t *base = std::wcsrchr(buf, L'\\');
        base = base ? base + 1 : buf;
        char u8[MAX_PATH * 3] = {0};
        if (WideCharToMultiByte(CP_UTF8, 0, base, -1, u8, sizeof(u8), nullptr, nullptr) > 0)
            name = lowerTrim(u8);
    }
    CloseHandle(h);
    return !name.empty() && std::find(ex.begin(), ex.end(), name) != ex.end();
}

void HighlightEngine::showOsdCombo(const std::string &combo) {
    OsdRuntime rt;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);
        rt = _osdRt;
    }
    if (std::find(rt.ignored.begin(), rt.ignored.end(), normaliseCombo(combo)) != rt.ignored.end())
        return; /* user asked never to show this exact shortcut */
    const uint64_t now = GetTickCount64();
    std::string shown = combo;

    if (rt.repeat && combo == _lastCombo && now - _lastComboMs < 1500) {
        ++_repeatCount;
        shown += " \xC3\x97" + std::to_string(_repeatCount); /* "x3" with a multiplication sign */
        if (rt.history && !_history.empty())
            _history.pop_back();
    } else {
        _repeatCount = 1;
    }
    _lastCombo = combo;
    _lastComboMs = now;

    std::string text;
    if (rt.history) {
        _history.push_back(shown);
        while (static_cast<int>(_history.size()) > rt.historyCount)
            _history.pop_front();
        for (size_t i = 0; i < _history.size(); ++i) {
            if (i) text += "\n";
            text += _history[i];
        }
    } else {
        _history.clear();
        text = shown;
    }
    _osd->showText(text);
}

/* ── events ────────────────────────────────────────────────────────────── */
void HighlightEngine::handleEvent(const MhEvent &ev, uint32_t srcW, uint32_t srcH) {
    const bool master = _master.load();
    float lx = 0, ly = 0;

    switch (ev.type) {
    case MhEventType::LButtonDown:
    case MhEventType::RButtonDown:
    case MhEventType::MButtonDown: {
        _heldMask |= (ev.type == MhEventType::LButtonDown) ? 1 : (ev.type == MhEventType::RButtonDown ? 2 : 4);
        _idleFor = 0.0f;
        const bool inside = mapToSource(ev.x, ev.y, srcW, srcH, lx, ly);
        const bool left = ev.type == MhEventType::LButtonDown;
        if (!inside)
            break;

        if (left && _annotation->isActive()) {
            _annotation->onMouseDown(lx, ly);
            break; /* click belongs to the annotation, no ripple */
        }
        if (master && _rippleEnabled.load()) {
            RippleConfig cfg;
            {
                std::lock_guard<std::mutex> lk(_cfgMtx);
                cfg = left ? _rippleL : (ev.type == MhEventType::RButtonDown ? _rippleR : _rippleM);
            }
            _ripples.addRipple(lx, ly, cfg);
        }
        if (master && _osdEnabled.load()) {
            bool showMouse, shortcuts;
            {
                std::lock_guard<std::mutex> lk(_cfgMtx);
                showMouse = _osdRt.showMouse;
                shortcuts = _osdRt.shortcutsOnly;
            }
            if (showMouse && (!shortcuts || (ev.modifiers & (MH_MOD_CTRL | MH_MOD_ALT | MH_MOD_SHIFT | MH_MOD_WIN))) &&
                !foregroundExcluded()) {
                const char *btn = left ? "Left Click" : (ev.type == MhEventType::RButtonDown ? "Right Click" : "Middle Click");
                showOsdCombo(modPrefix(ev.modifiers) + btn);
            }
        }
        break;
    }
    case MhEventType::LButtonUp:
        _heldMask &= ~1;
        if (_annotation->isActive()) {
            mapToSource(ev.x, ev.y, srcW, srcH, lx, ly);
            _annotation->onMouseUp(lx, ly);
        }
        break;
    case MhEventType::RButtonUp:
        _heldMask &= ~2;
        break;
    case MhEventType::MButtonUp:
        _heldMask &= ~4;
        break;
    case MhEventType::MouseMove:
        if (_annotation->isActive() && mapToSource(ev.x, ev.y, srcW, srcH, lx, ly))
            _annotation->onMouseMove(lx, ly);
        break;
    case MhEventType::KeyDown: {
        if (_annotation->isActive()) {
            if (ev.vk == VK_ESCAPE) {
                _annotation->cancelCurrent();
                _annotation->setActive(false);
                refreshSwallowState();
            } else if ((ev.modifiers & MH_MOD_CTRL) && ev.vk == 'Z') {
                _annotation->undo();
            } else if ((ev.modifiers & MH_MOD_CTRL) && ev.vk == 'Y') {
                _annotation->redo();
            }
        }
        if (!master || !_osdEnabled.load() || isModifierVk(ev.vk))
            break;
        bool shortcutsOnly;
        {
            std::lock_guard<std::mutex> lk(_cfgMtx);
            shortcutsOnly = _osdRt.shortcutsOnly;
        }
        if (shortcutsOnly && !isShortcut(ev))
            break;
        if (foregroundExcluded())
            break;
        uint16_t mods = ev.modifiers;
        /* Typing capitals in "All keys" mode: show the letter, not "Shift + H". */
        if (!shortcutsOnly && mods == MH_MOD_SHIFT && ((ev.vk >= 'A' && ev.vk <= 'Z') || (ev.vk >= '0' && ev.vk <= '9')))
            mods = 0;
        showOsdCombo(KeyLabels::combo(ev.vk, mods));
        break;
    }
    }
}

/* ── per-frame ─────────────────────────────────────────────────────────── */
void HighlightEngine::tick(float dt, uint32_t srcW, uint32_t srcH, obs_source_t *capture) {
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.25f) dt = 0.25f; /* a stalled frame must not skip whole animations */

    if (_kind != Kind::Desktop)
        InputService::heartbeat();             /* annotation fail-safe: only the real render loop may keep it alive */
    else {
        std::vector<uint8_t> bmp;
        int bw = 0, bh = 0;
        if (_osd->pollBitmap(bmp, bw, bh)) {
            _deskBmp.swap(bmp);
            _deskW = bw;
            _deskH = bh;
            _osd->beginShow();
        }
    }
    _ripples.tick(dt);
    _osd->tick(dt);

    _monRefreshTimer += dt;
    if (_monRefreshTimer > 5.0f) {
        _monRefreshTimer = 0.0f;
        Monitors::refresh();
    }

    int32_t cx = 0, cy = 0;
    InputService::getCursor(cx, cy);
    _autoRecheckTimer += dt;
    if (!_monValid || _autoRecheckTimer > 1.0f || srcW != _lastSrcW || srcH != _lastSrcH ||
        _monitorIndex.load() > 0) {
        _autoRecheckTimer = 0.0f;
        _lastSrcW = srcW;
        _lastSrcH = srcH;
        resolveMonitor(srcW, srcH, cx, cy, capture);
    }

    if (_sub) {
        _sub->wantMoves.store(_annotation->isActive(), std::memory_order_relaxed);
        MhEvent ev;
        while (_sub->ring.pop(ev))
            handleEvent(ev, srcW, srcH);
    }

    /* previews requested by the settings window */
    std::vector<PreviewReq> pv;
    {
        std::lock_guard<std::mutex> lk(_pvMtx);
        pv.swap(_pv);
    }
    float lx = 0, ly = 0;
    const bool vis = mapToSource(cx, cy, srcW, srcH, lx, ly);
    for (const PreviewReq &r : pv) {
        if (r.kind == 0) {
            RippleConfig cfg;
            {
                std::lock_guard<std::mutex> lk(_cfgMtx);
                cfg = r.button == 0 ? _rippleL : (r.button == 1 ? _rippleR : _rippleM);
            }
            _ripples.addRipple(vis ? lx : static_cast<float>(srcW) * 0.5f, vis ? ly : static_cast<float>(srcH) * 0.5f, cfg);
        } else if (_master.load() && _osdEnabled.load()) {
            _osd->showText(r.text);
        }
    }

    /* idle / hold-to-show / held-colour (graphics thread) */
    if (cx != _lastCx || cy != _lastCy) {
        _lastCx = cx;
        _lastCy = cy;
        _idleFor = 0.0f;
    } else {
        _idleFor += dt;
    }
    SpotExtra sx;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);
        sx = _sx;
    }
    _spotHidden = (sx.hideIdle && _idleFor > sx.idleSeconds) ||
                  (sx.holdToShow && !(GetAsyncKeyState(sx.holdVk) & 0x8000));
    _spotHeldNow = sx.useHeldColor && _heldMask != 0;

    std::lock_guard<std::mutex> lk(_cfgMtx);
    _spot.cursorX = lx;
    _spot.cursorY = ly;
    _spot.cursorVisible = vis;
}

bool HighlightEngine::annotationVisible() const {
    return _annotation->isActive() || _annotation->shapeCount() > 0;
}

/* ── rendering (graphics context) ──────────────────────────────────────── */
void HighlightEngine::applyUniforms(uint32_t w, uint32_t h) {
    if (!_effect)
        return;
    const bool linear = gs_get_linear_srgb();
    auto cc = [&](float c) { return linear ? srgbToLinear(c) : c; };

    SpotlightState sp;
    OsdRuntime rt;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);
        sp = _spot;
        rt.anchorX = _osdRt.anchorX;
        rt.anchorY = _osdRt.anchorY;
        rt.offsetX = _osdRt.offsetX;
        rt.offsetY = _osdRt.offsetY;
    }
    RippleUniforms ru;
    _ripples.fill(ru);

    struct vec2 v2;
    struct vec4 v4;

    vec2_set(&v2, static_cast<float>(w), static_cast<float>(h));
    gs_effect_set_vec2(_pSourceSize, &v2);

    SpotExtra sx;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);
        sx = _sx;
    }
    const bool spotOn = _master.load() && _spotEnabled.load() && sp.cursorVisible && !_spotHidden;
    if (_spotHeldNow) {
        sp.colorR = sx.heldR;
        sp.colorG = sx.heldG;
        sp.colorB = sx.heldB;
    }
    vec2_set(&v2, sp.cursorX, sp.cursorY);
    gs_effect_set_vec2(_pSpotCursor, &v2);
    gs_effect_set_int(_pSpotMode, static_cast<int>(sp.mode));
    vec4_set(&v4, cc(sp.colorR), cc(sp.colorG), cc(sp.colorB), sp.opacity);
    gs_effect_set_vec4(_pSpotColor, &v4);
    gs_effect_set_float(_pSpotDiameter, sp.diameter);
    gs_effect_set_float(_pSpotRingWidth, std::max(sp.ringWidth, 1.0f));
    gs_effect_set_float(_pSpotFeather, sp.feather);
    gs_effect_set_float(_pSpotEnabled, spotOn ? 1.0f : 0.0f);
    gs_effect_set_float(_pDimOpacity, sp.dimOpacity);
    vec4_set(&v4, cc(sp.glowR), cc(sp.glowG), cc(sp.glowB), 0.6f);
    gs_effect_set_vec4(_pGlowColor, &v4);
    gs_effect_set_float(_pGlowWidth, std::max(sp.glowWidth, 1.0f));
    gs_effect_set_float(_pGlowEnabled, (sp.showGlow && sp.mode == SpotlightMode::Ring) ? 1.0f : 0.0f);

    /* Ripple colours are sRGB values; convert like the spotlight colours. */
    if (linear) {
        for (int i = 0; i < ru.count; ++i)
            for (int k = 0; k < 3; ++k)
                ru.color[i][k] = srgbToLinear(ru.color[i][k]);
    }
    const bool rippleOn = _master.load() && _rippleEnabled.load();
    gs_effect_set_int(_pRippleCount, rippleOn ? ru.count : 0);
    gs_effect_set_val(_pRippleA, ru.a, sizeof(ru.a));
    gs_effect_set_val(_pRippleB, ru.b, sizeof(ru.b));
    gs_effect_set_val(_pRippleC, ru.c, sizeof(ru.c));
    gs_effect_set_val(_pRippleColor, ru.color, sizeof(ru.color));

    /* OSD */
    _osd->uploadPendingTexture();
    gs_texture_t *otex = _osd->getTexture();
    const bool osdOn = _master.load() && _osdEnabled.load() && _osd->isVisible() && otex;
    if (osdOn) {
        const float tw = static_cast<float>(_osd->texWidth());
        const float th = static_cast<float>(_osd->texHeight());
        float rx = rt.anchorX * static_cast<float>(w) - tw * 0.5f + static_cast<float>(rt.offsetX);
        float ry = rt.anchorY * static_cast<float>(h) - th * 0.5f + static_cast<float>(rt.offsetY);
        rx = std::max(0.0f, std::min(rx, static_cast<float>(w) - tw));
        ry = std::max(0.0f, std::min(ry, static_cast<float>(h) - th));
        vec4_set(&v4, std::floor(rx), std::floor(ry), tw, th);
        gs_effect_set_vec4(_pOsdRect, &v4);
        if (linear) gs_effect_set_texture_srgb(_pOsdTex, otex);
        else        gs_effect_set_texture(_pOsdTex, otex);
        gs_effect_set_float(_pOsdAlpha, _osd->alpha());
    } else {
        vec4_set(&v4, 0.0f, 0.0f, 1.0f, 1.0f);
        gs_effect_set_vec4(_pOsdRect, &v4);
        gs_effect_set_texture(_pOsdTex, _blank);
        gs_effect_set_float(_pOsdAlpha, 0.0f);
    }
    gs_effect_set_float(_pOsdEnabled, osdOn ? 1.0f : 0.0f);
}

void HighlightEngine::drawOverlay(uint32_t w, uint32_t h) {
    if (!_effect || !_blank || w == 0 || h == 0)
        return;
    applyUniforms(w, h);
    gs_effect_set_texture(_pImage, _blank);

    const bool prevSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(gs_get_linear_srgb());
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    while (gs_effect_loop(_effect, "Draw"))
        gs_draw_sprite(_blank, 0, w, h);
    gs_blend_state_pop();
    gs_enable_framebuffer_srgb(prevSrgb);
}

void HighlightEngine::renderAnnotation(uint32_t w, uint32_t h) {
    if (annotationVisible())
        _annotation->render(w, h);
}

obs_source_t *HighlightEngine::saveTarget() const {
    return _kind == Kind::Filter ? obs_filter_get_parent(_self) : _self;
}

void HighlightEngine::saveSize(uint32_t &w, uint32_t &h) const {
    if (_kind == Kind::Filter) {
        obs_source_t *p = obs_filter_get_parent(_self);
        w = p ? obs_source_get_base_width(p) : 0;
        h = p ? obs_source_get_base_height(p) : 0;
    } else {
        w = _lastSrcW;
        h = _lastSrcH;
    }
}

void HighlightEngine::overlaySize(uint32_t &w, uint32_t &h) {
    MhMonitor m;
    bool ok = false;
    const int idx = _monitorIndex.load();
    if (idx > 0) {
        ok = Monitors::byIndex(idx, m);
    }
    if (!ok) {
        for (const auto &mm : Monitors::all())
            if (mm.primary) { m = mm; ok = true; break; }
    }
    w = ok ? static_cast<uint32_t>(m.width()) : 1920u;
    h = ok ? static_cast<uint32_t>(m.height()) : 1080u;
    _overlayW = w;
    _overlayH = h;
}

void HighlightEngine::previewRipple(int button) {
    std::lock_guard<std::mutex> lk(_pvMtx);
    if (_pv.size() < 8)
        _pv.push_back({0, button, std::string()});
}

void HighlightEngine::previewOsd(const std::string &utf8Text) {
    std::lock_guard<std::mutex> lk(_pvMtx);
    if (_pv.size() < 8)
        _pv.push_back({1, 0, utf8Text});
}

void HighlightEngine::snapshotDesktop(DesktopVisual &out) {
    out.ripples.clear();
    MhMonitor vm;
    {
        std::lock_guard<std::mutex> lk(_monMtx);
        vm = _mon;
    }
    out.vx = vm.left;
    out.vy = vm.top;
    out.vw = vm.width();
    out.vh = vm.height();

    SpotlightState sp;
    SpotExtra sx;
    OsdRuntime rt;
    {
        std::lock_guard<std::mutex> lk(_cfgMtx);
        sp = _spot;
        sx = _sx;
        rt = _osdRt;
    }
    const bool master = _master.load();

    DVSpot &d = out.spot;
    d.visible = master && _spotEnabled.load() && sp.cursorVisible && !_spotHidden;
    d.mode = static_cast<int>(sp.mode);
    d.x = sp.cursorX;
    d.y = sp.cursorY;
    d.diameter = sp.diameter;
    d.ringWidth = std::max(sp.ringWidth, 1.0f);
    d.opacity = sp.opacity;
    d.r = _spotHeldNow ? sx.heldR : sp.colorR;
    d.g = _spotHeldNow ? sx.heldG : sp.colorG;
    d.b = _spotHeldNow ? sx.heldB : sp.colorB;
    d.glow = sp.showGlow && sp.mode == SpotlightMode::Ring;
    d.gr = sp.glowR; d.gg = sp.glowG; d.gb = sp.glowB;
    d.glowWidth = std::max(sp.glowWidth, 1.0f);
    d.dimOpacity = sp.dimOpacity;

    /* monitor under the cursor (virtual-local) - used for Dim and the keystroke anchor */
    MhMonitor cm;
    const bool haveCm = Monitors::atPoint(_lastCx, _lastCy, cm);
    if (haveCm) {
        out.curL = cm.left - vm.left;
        out.curT = cm.top - vm.top;
        out.curR = cm.right - vm.left;
        out.curB = cm.bottom - vm.top;
    } else {
        out.curL = 0; out.curT = 0; out.curR = out.vw; out.curB = out.vh;
    }

    if (master && _rippleEnabled.load()) {
        RippleUniforms ru;
        _ripples.fill(ru);
        for (int i = 0; i < ru.count; ++i) {
            DVRipple r;
            r.x = ru.a[i][0]; r.y = ru.a[i][1]; r.age = ru.a[i][2]; r.duration = ru.a[i][3];
            r.diamStart = ru.b[i][0]; r.diamEnd = ru.b[i][1]; r.lineWidth = ru.b[i][2]; r.easeOut = ru.b[i][3] > 0.5f;
            r.alphaStart = ru.c[i][0]; r.alphaEnd = ru.c[i][1]; r.filled = ru.c[i][2] > 0.5f; r.doubleRing = ru.c[i][3] > 0.5f;
            r.r = ru.color[i][0]; r.g = ru.color[i][1]; r.b = ru.color[i][2];
            out.ripples.push_back(r);
        }
    }

    DVOsd &o = out.osd;
    o.visible = master && _osdEnabled.load() && _osd->isVisible() && !_deskBmp.empty() && _deskW > 0 && _deskH > 0;
    if (o.visible) {
        o.bgra = _deskBmp.data();
        o.w = _deskW;
        o.h = _deskH;
        o.alpha = _osd->alpha();
        const float mw = static_cast<float>(out.curR - out.curL), mh = static_cast<float>(out.curB - out.curT);
        float rx = static_cast<float>(out.curL) + rt.anchorX * mw - static_cast<float>(_deskW) * 0.5f + static_cast<float>(rt.offsetX);
        float ry = static_cast<float>(out.curT) + rt.anchorY * mh - static_cast<float>(_deskH) * 0.5f + static_cast<float>(rt.offsetY);
        rx = std::max(static_cast<float>(out.curL), std::min(rx, static_cast<float>(out.curR) - static_cast<float>(_deskW)));
        ry = std::max(static_cast<float>(out.curT), std::min(ry, static_cast<float>(out.curB) - static_cast<float>(_deskH)));
        o.x = std::floor(rx);
        o.y = std::floor(ry);
    }
}
