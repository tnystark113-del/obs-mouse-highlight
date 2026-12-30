/*
 * src/ui/settings_window.cpp
 *
 * A self-contained, custom-drawn dark settings window.  Every control (check
 * box, slider, drop-down, colour swatch, button, tab) is drawn and handled
 * here; only text fields use native EDIT children.
 *
 * Semantics follow the AutoHotkey v1.1 window: edits are a DRAFT that is shown
 * live in OBS; Apply commits, Save = Apply + close, Cancel/Esc/close reverts.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/base.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "settings_window.h"
#include "settings_model.h"
#include "../actions/actions.h"
#include "../audio/click_sound_source.h"
#include "../engine/highlight_engine.h"
#include "../input/input_service.h"
#include "../util/key_labels.h"
#include "../util/monitors.h"
#include "../util/text_util.h"

namespace {

/* ── theme ─────────────────────────────────────────────────────────────── */
const COLORREF C_BG      = RGB(26, 26, 46);
const COLORREF C_PANEL   = RGB(34, 34, 56);
const COLORREF C_CTRL    = RGB(46, 46, 72);
const COLORREF C_HOT     = RGB(64, 64, 98);
const COLORREF C_BORDER  = RGB(74, 74, 108);
const COLORREF C_TEXT    = RGB(228, 228, 236);
const COLORREF C_DIM     = RGB(146, 146, 176);
const COLORREF C_ACCENT  = RGB(96, 140, 255);
const COLORREF C_ACCENT2 = RGB(124, 164, 255);
const COLORREF C_WARN    = RGB(255, 190, 90);

inline Gdiplus::Color gp(COLORREF c, BYTE a = 255) { return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

std::wstring T(const char *key) { return mhUtf8ToWide(obs_module_text(key)); }

std::string toUtf8(const std::wstring &w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

/* ── widget model ──────────────────────────────────────────────────────── */
enum class WT { Header, Label, Note, Check, Slider, Combo, Color, Button, Edit, Multi };

struct Item {
    std::wstring text;   /* shown */
    std::string  value;  /* stored */
};

struct Widget {
    WT          type = WT::Label;
    int         page = 0;
    int         x = 0, y = 0, w = 0, h = 0;   /* logical px */
    std::string key;                          /* model key; "~x" = per-ripple key */
    std::wstring text;                        /* label / button text */
    std::function<std::wstring()> textFn;     /* dynamic text (Label/Note/Button) */
    double      mn = 0, mx = 1, step = 1;
    int         decimals = 0;
    bool        percent = false;
    std::wstring unit;
    std::vector<Item> items;
    std::function<std::vector<Item>()> itemsFn;
    std::function<std::string()> getStr;      /* local (non-model) combo state */
    std::function<void(const std::string &)> setStr;
    std::function<void()> action;             /* Button */
    std::function<bool()> activeFn;           /* Button: drawn highlighted while true (toggle) */
    std::function<COLORREF()> colorFn;        /* Label/Note: dynamic text colour */
    bool        primary = false;              /* accent-coloured button */
    HWND        hwnd = nullptr;               /* Edit/Multi */
    bool        hot = false, down = false;
};

struct Tab { const char *key; };
const Tab TABS[] = {{"Gui.tab_general"}, {"Gui.tab_spotlight"}, {"Gui.tab_ripple"}, {"Gui.tab_sound"},
                    {"Gui.tab_keys"},    {"Gui.tab_ignored"},   {"Gui.tab_annot"},  {"Gui.tab_presets"},
                    {"Gui.tab_about"}};
constexpr int TAB_COUNT = 9;

constexpr int WIN_W = 800, WIN_H = 640;            /* logical client size */
constexpr int TAB_H = 42, BAR_H = 52;
constexpr int COL_X[2] = {26, 414}, COL_W = 360;
constexpr int ROW_H = 30, HDR_H = 40, LABEL_W = 150;

const wchar_t *CLS_MAIN  = L"MouseHighlightSettingsWindow";
const wchar_t *CLS_POPUP = L"MouseHighlightSettingsPopup";

enum { WM_MH_SELECT_TAB = WM_APP + 1, WM_MH_ACT = WM_APP + 2, WM_MH_QUERY = WM_APP + 3 };

struct ActMsg {            /* test / automation hook */
    const char *key;       /* widget key (or "~" prefixed, or button text key) */
    const char *value;     /* slider number / combo value / nullptr */
};

/* ── window state (single instance, UI thread) ─────────────────────────── */
struct State {
    HWND hwnd = nullptr, owner = nullptr, popup = nullptr;
    ULONG_PTR gdipToken = 0;
    double S = 1.0;
    HFONT fNorm = nullptr, fBold = nullptr, fHead = nullptr, fSmall = nullptr;
    HBRUSH bgBrush = nullptr, editBrush = nullptr;
    int page = 0;
    int hotTab = -1;
    std::vector<Widget> widgets;
    int ripBtn = 0;                       /* 0 L, 1 R, 2 M (Click Ripple tab) */
    std::string capSel;                   /* selected Display Capture name */
    bool updating = false;                /* ignore EN_CHANGE while populating */
    int dragW = -1;                       /* slider being dragged */
    DWORD lastApply = 0, lastPreview = 0;
    bool recording = false;               /* Ignored tab: shortcut recorder running */
    InputSubscription *recSub = nullptr;
    std::wstring toast;                   /* transient status line */
    DWORD toastUntil = 0;
};
State *g = nullptr;

inline int px(int v) { return static_cast<int>(std::lround(v * g->S)); }

SettingsModel &M() { return SettingsModel::get(); }

/* "~color" -> "left_ripple_color" for the selected ripple button */
std::string keyFor(const Widget &w) {
    if (!w.key.empty() && w.key[0] == '~') {
        static const char *pfx[3] = {"left_ripple", "right_ripple", "middle_ripple"};
        return std::string(pfx[g->ripBtn]) + "_" + w.key.substr(1);
    }
    return w.key;
}

void toast(const std::wstring &s) {
    g->toast = s;
    g->toastUntil = GetTickCount() + 3500;
    InvalidateRect(g->hwnd, nullptr, FALSE);
    SetTimer(g->hwnd, 1, 3600, nullptr);
}

/* ── geometry helpers ─────────────────────────────────────────────────── */
RECT devRect(const Widget &w) {
    RECT r;
    r.left = px(w.x);
    r.top = px(TAB_H + 8 + w.y);
    r.right = px(w.x + w.w);
    r.bottom = px(TAB_H + 8 + w.y + w.h);
    return r;
}

/* The interactive part of a labelled row (right of the label). */
RECT ctrlRect(const Widget &w) {
    RECT r = devRect(w);
    if (w.type == WT::Check || w.type == WT::Button || w.type == WT::Header || w.type == WT::Note ||
        w.type == WT::Label)
        return r;
    r.left += px(LABEL_W);
    return r;
}

bool inRect(const RECT &r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

/* Slider track rectangle (inside ctrlRect, leaving room for the value text). */
RECT trackRect(const Widget &w) {
    RECT r = ctrlRect(w);
    r.left += px(8);          /* keep the thumb inside the row */
    r.right -= px(62);
    return r;
}

std::wstring fmtValue(const Widget &w, double v) {
    wchar_t buf[48];
    if (w.percent) {
        swprintf(buf, 48, L"%d%%", static_cast<int>(std::lround(v * 100.0)));
    } else if (w.decimals > 0) {
        swprintf(buf, 48, L"%.*f", w.decimals, v);
    } else {
        swprintf(buf, 48, L"%d", static_cast<int>(std::lround(v)));
    }
    return std::wstring(buf) + w.unit;
}

double sliderGet(const Widget &w) {
    const std::string k = keyFor(w);
    return M().getDouble(k.c_str());   /* ints read fine through get_double */
}

void sliderSet(const Widget &w, double v) {
    v = std::max(w.mn, std::min(w.mx, v));
    v = std::round(v / w.step) * w.step;
    const std::string k = keyFor(w);
    /* keep the stored type: integer settings stay integers */
    if (w.step >= 1.0 && w.decimals == 0 && !w.percent) M().setInt(k.c_str(), static_cast<int64_t>(std::llround(v)));
    else                                               M().setDouble(k.c_str(), v);
}

std::string comboValue(const Widget &w) {
    if (w.getStr) return w.getStr();
    return M().getString(keyFor(w).c_str());
}

std::vector<Item> comboItems(const Widget &w) { return w.itemsFn ? w.itemsFn() : w.items; }

std::wstring comboText(const Widget &w) {
    const std::string cur = comboValue(w);
    for (const auto &it : comboItems(w))
        if (it.value == cur) return it.text;
    return std::wstring();
}

COLORREF colorGet(const Widget &w) {
    const int64_t v = M().getInt(keyFor(w).c_str());
    return static_cast<COLORREF>(v & 0xFFFFFF);   /* OBS 0xAABBGGRR low 24 bits == COLORREF */
}

} // namespace

namespace {

/* ── change handling: live apply + previews ───────────────────────────── */
int buttonFromKey(const std::string &k) {
    if (k.rfind("right_", 0) == 0) return 1;
    if (k.rfind("middle_", 0) == 0) return 2;
    return 0;
}

void applyLiveThrottled(bool force) {
    const DWORD now = GetTickCount();
    if (force || now - g->lastApply > 30) {
        g->lastApply = now;
        M().applyLive();
    }
}

void firePreview(const std::string &key, bool force) {
    const DWORD now = GetTickCount();
    if (!force && now - g->lastPreview < 140)
        return;
    g->lastPreview = now;
    if (key.find("_ripple_") != std::string::npos) {
        const int b = buttonFromKey(key);
        HighlightEngine::forEach([&](HighlightEngine &e) { e.previewRipple(b); });
    } else if (key.rfind("osd_", 0) == 0 && key != "osd_ignored") {
        HighlightEngine::forEach([&](HighlightEngine &e) { e.previewOsd("[ Preview ] Ctrl + Shift + P"); });
    } else if (key.size() > 7 && key.compare(key.size() - 7, 7, "_volume") == 0) {
        ClickSoundApi::previewAll(buttonFromKey(key));
    }
}

void changed(const std::string &key, bool finalChange) {
    applyLiveThrottled(finalChange);
    firePreview(key, finalChange);
    if (g && g->hwnd)
        InvalidateRect(g->hwnd, nullptr, FALSE);
}

/* ── layout helpers ───────────────────────────────────────────────────── */
int g_ycur[TAB_COUNT][2];

Widget &addW(Widget w, int page, int col, int height, int xoff = 0, int width = -1) {
    w.page = page;
    w.x = COL_X[col] + xoff;
    w.y = g_ycur[page][col];
    w.w = width < 0 ? COL_W : width;
    w.h = height;
    g->widgets.push_back(std::move(w));
    return g->widgets.back();
}

void advance(int page, int col, int h) { g_ycur[page][col] += h; }

void header(int page, int col, const char *textKey) {
    Widget w; w.type = WT::Header; w.text = T(textKey);
    addW(std::move(w), page, col, HDR_H);
    advance(page, col, HDR_H);
}
void gap(int page, int col, int h) { advance(page, col, h); }

void note(int page, int col, const char *textKey, int h) {
    Widget w; w.type = WT::Note; w.text = T(textKey);
    addW(std::move(w), page, col, h);
    advance(page, col, h);
}
void labelFn(int page, int col, std::function<std::wstring()> fn, int h = ROW_H) {
    Widget w; w.type = WT::Label; w.textFn = std::move(fn);
    addW(std::move(w), page, col, h);
    advance(page, col, h);
}
void check(int page, int col, const char *key, const char *textKey) {
    Widget w; w.type = WT::Check; w.key = key; w.text = T(textKey);
    addW(std::move(w), page, col, ROW_H);
    advance(page, col, ROW_H);
}
void slider(int page, int col, const char *key, const char *textKey, double mn, double mx, double step,
            int decimals, bool percent, const wchar_t *unit = L"") {
    Widget w; w.type = WT::Slider; w.key = key; w.text = T(textKey);
    w.mn = mn; w.mx = mx; w.step = step; w.decimals = decimals; w.percent = percent; w.unit = unit;
    addW(std::move(w), page, col, ROW_H);
    advance(page, col, ROW_H);
}
Widget &combo(int page, int col, const char *key, const char *textKey, std::vector<Item> items) {
    Widget w; w.type = WT::Combo; w.key = key; w.text = T(textKey); w.items = std::move(items);
    Widget &r = addW(std::move(w), page, col, ROW_H);
    advance(page, col, ROW_H);
    return r;
}
void colorw(int page, int col, const char *key, const char *textKey) {
    Widget w; w.type = WT::Color; w.key = key; w.text = T(textKey);
    addW(std::move(w), page, col, ROW_H);
    advance(page, col, ROW_H);
}
Widget &editw(int page, int col, const char *key, const char *textKey, WT type = WT::Edit, int h = ROW_H) {
    Widget w; w.type = type; w.key = key; w.text = T(textKey);
    Widget &r = addW(std::move(w), page, col, h);
    advance(page, col, h);
    return r;
}
/* Button on its own row spanning `width`; `advanceRow` false lets two buttons share a row. */
void button(int page, int col, const char *textKey, std::function<void()> fn, bool primary = false,
            int xoff = 0, int width = -1, bool advanceRow = true) {
    Widget w; w.type = WT::Button; w.text = T(textKey); w.action = std::move(fn); w.primary = primary;
    addW(std::move(w), page, col, ROW_H - 2, xoff, width);
    if (advanceRow) advance(page, col, ROW_H + 4);
}

std::vector<Item> modeItems(std::initializer_list<std::pair<const char *, const char *>> l) {
    std::vector<Item> v;
    for (auto &p : l) v.push_back({T(p.first), p.second});
    return v;
}

/* ── pages ─────────────────────────────────────────────────────────────── */
void populate();   /* defined below */

void doApply() {
    M().commit();
    toast(T("Gui.toast_applied"));
}

void closeWindow() { if (g && g->hwnd) DestroyWindow(g->hwnd); }

void doCancel() {
    M().revert();
    closeWindow();
}

void doSave() {
    M().commit();
    closeWindow();
}

std::wstring pickFile(bool save, const wchar_t *filter, const wchar_t *defExt) {
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g->hwnd;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    return ok ? std::wstring(buf) : std::wstring();
}


/* ── shortcut recorder (Ignored tab) ─────────────────────────────────────
 * Listens to the plugin's global key hook, so it also sees combos a normal
 * window never receives (Ctrl+S in another app, F5, Alt+Tab, the Copilot key).
 * Names come from KeyLabels - exactly what the keystroke display shows. */
std::vector<std::string> splitLines(const std::string &s) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == '\n' || ch == '\r') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string joinLines(const std::vector<std::string> &v) {
    std::string r;
    for (size_t i = 0; i < v.size(); ++i) { if (i) r += "\n"; r += v[i]; }
    return r;
}

void stopRecording() {
    if (!g || !g->recording) return;
    g->recording = false;
    if (g->hwnd) KillTimer(g->hwnd, 2);
    if (g->recSub) { InputService::unsubscribe(g->recSub); g->recSub = nullptr; }
    if (g->hwnd) InvalidateRect(g->hwnd, nullptr, FALSE);
}

void addIgnored(const std::string &label) {
    std::vector<std::string> lines = splitLines(M().getString("osd_ignored"));
    const std::string n = KeyLabels::normaliseCombo(label);
    for (const auto &l : lines) {
        if (KeyLabels::normaliseCombo(l) == n) {
            toast(T("Gui.already_listed") + mhUtf8ToWide(label));
            return;
        }
    }
    lines.push_back(label);
    M().setString("osd_ignored", joinLines(lines));
    populate();
    changed("osd_ignored", true);
    toast(T("Gui.recorded_prefix") + mhUtf8ToWide(label));
}

void startRecording() {
    if (g->recording) return;
    g->recSub = InputService::subscribe(false);
    if (!g->recSub || !InputService::hooksActive()) {
        if (g->recSub) { InputService::unsubscribe(g->recSub); g->recSub = nullptr; }
        toast(T("Gui.hooks_unavailable"));
        return;
    }
    g->recording = true;
    SetFocus(g->hwnd);                 /* keys must not be typed into a text field */
    SetTimer(g->hwnd, 2, 25, nullptr);
    InvalidateRect(g->hwnd, nullptr, FALSE);
}

void pollRecorder() {
    if (!g || !g->recSub) return;
    MhEvent ev;
    while (g && g->recSub && g->recSub->ring.pop(ev)) {
        const uint16_t anyMod = MH_MOD_CTRL | MH_MOD_ALT | MH_MOD_SHIFT | MH_MOD_WIN;
        switch (ev.type) {
        case MhEventType::KeyDown:
            if (!KeyLabels::isModifierVk(ev.vk)) addIgnored(KeyLabels::combo(ev.vk, ev.modifiers));
            break;
        case MhEventType::LButtonDown:
        case MhEventType::RButtonDown:
        case MhEventType::MButtonDown:
            /* plain clicks are ignored: they would record the click on the Stop button */
            if (ev.modifiers & anyMod) {
                const int b = ev.type == MhEventType::LButtonDown ? 0 : (ev.type == MhEventType::RButtonDown ? 1 : 2);
                addIgnored(KeyLabels::mouseCombo(b, ev.modifiers));
            }
            break;
        default: break;
        }
    }
}

void removeLastIgnored() {
    std::vector<std::string> lines = splitLines(M().getString("osd_ignored"));
    if (lines.empty()) { toast(T("Gui.nothing_to_remove")); return; }
    lines.pop_back();
    M().setString("osd_ignored", joinLines(lines));
    populate();
    changed("osd_ignored", true);
}

void clearIgnored() {
    if (splitLines(M().getString("osd_ignored")).empty()) { toast(T("Gui.nothing_to_remove")); return; }
    M().setString("osd_ignored", "");
    populate();
    changed("osd_ignored", true);
    toast(T("Gui.toast_cleared"));
}

void buildPages() {
    for (auto &row : g_ycur) row[0] = row[1] = 0;
    g->widgets.clear();

    /* ---------------- 0: General ---------------- */
    header(0, 0, "Gui.hdr_modules");
    check(0, 0, "master_enabled", "Gui.master_enabled");
    check(0, 0, "spotlight_enabled", "Gui.spotlight_enabled");
    check(0, 0, "ripple_enabled", "Gui.ripple_enabled");
    check(0, 0, "osd_enabled", "Gui.osd_enabled");
    check(0, 0, "desktop_overlay", "Gui.desktop_overlay");
    {
        Widget &c = combo(0, 0, "monitor_index", "Gui.monitor", {});
        c.itemsFn = [] {
            std::vector<Item> v;
            v.push_back({T("Value.monitor_auto"), "0"});
            for (const auto &m : Monitors::all())
                v.push_back({mhUtf8ToWide(m.name), std::to_string(m.index)});
            return v;
        };
        c.getStr = [] { return std::to_string(M().getInt("monitor_index")); };
        c.setStr = [](const std::string &v) { M().setInt("monitor_index", std::atoi(v.c_str())); changed("monitor_index", true); };
    }
    gap(0, 0, 8);
    note(0, 0, "Gui.note_general", 56);
    note(0, 0, "Gui.note_desktop", 130);

    header(0, 1, "Gui.hdr_sources");
    labelFn(0, 1, [] {
        wchar_t b[200];
        swprintf(b, 200, T("Gui.status_fmt").c_str(), M().highlightCount(), M().soundCount());
        return std::wstring(b);
    });
    {
        Widget &c = combo(0, 1, "", "Gui.capture_source", {});
        c.itemsFn = [] {
            std::vector<Item> v;
            for (const auto &n : M().displayCaptureNames()) v.push_back({mhUtf8ToWide(n), n});
            return v;
        };
        c.getStr = [] {
            if (g->capSel.empty()) {
                auto names = M().displayCaptureNames();
                if (!names.empty()) g->capSel = names.front();
            }
            return g->capSel;
        };
        c.setStr = [](const std::string &v) { g->capSel = v; };
    }
    button(0, 1, "Gui.add_filter", [] {
        if (g->capSel.empty()) { toast(T("Gui.toast_no_capture")); return; }
        if (M().addFilter(g->capSel)) { M().applyLive(); toast(T("Gui.toast_filter_added")); }
        else toast(T("Gui.toast_filter_exists"));
        InvalidateRect(g->hwnd, nullptr, FALSE);
    });
    button(0, 1, "Gui.remove_filter", [] {
        if (M().removeFilter(g->capSel)) toast(T("Gui.toast_filter_removed"));
        else toast(T("Gui.toast_no_filter"));
        InvalidateRect(g->hwnd, nullptr, FALSE);
    });
    button(0, 1, "Gui.add_sound", [] {
        if (M().addSoundSourceToCurrentScene()) { M().applyLive(); toast(T("Gui.toast_sound_added")); }
        else toast(T("Gui.toast_sound_exists"));
        InvalidateRect(g->hwnd, nullptr, FALSE);
    });
    button(0, 1, "Gui.refresh", [] {
        Monitors::refresh();
        g->capSel.clear();
        InvalidateRect(g->hwnd, nullptr, FALSE);
    });

    /* ---------------- 1: Spotlight ---------------- */
    header(1, 0, "Gui.hdr_spotlight");
    combo(1, 0, "spotlight_mode", "Gui.spot_mode",
          modeItems({{"Value.mode_ring", "Ring"}, {"Value.mode_filled", "Filled"},
                     {"Value.mode_crosshair", "Crosshair"}, {"Value.mode_dim", "Dim"}}));
    colorw(1, 0, "spotlight_color", "Gui.color");
    slider(1, 0, "spotlight_opacity", "Gui.opacity", 0, 1, 0.01, 2, true);
    slider(1, 0, "spotlight_diameter", "Gui.diameter", 10, 600, 1, 0, false, L" px");
    slider(1, 0, "ring_width", "Gui.ring_width", 1, 120, 1, 0, false, L" px");
    slider(1, 0, "spotlight_feather", "Gui.feather", 0, 60, 1, 0, false, L" px");
    slider(1, 0, "dim_opacity", "Gui.dim_opacity", 0, 1, 0.01, 2, true);
    check(1, 0, "show_glow", "Gui.glow");
    colorw(1, 0, "glow_color", "Gui.glow_color");
    slider(1, 0, "glow_width", "Gui.glow_width", 1, 40, 1, 0, false, L" px");

    header(1, 1, "Gui.hdr_behaviour");
    check(1, 1, "hold_to_show", "Gui.hold_to_show");
    {
        std::vector<Item> v;
        for (const char *k : {"Ctrl", "Alt", "Shift", "Win", "CapsLock", "RightCtrl", "RightAlt", "Space", "F9", "F10", "F11", "F12"})
            v.push_back({mhUtf8ToWide(k), k});
        combo(1, 1, "hold_key", "Gui.hold_key", std::move(v));
    }
    check(1, 1, "hide_idle", "Gui.hide_idle");
    slider(1, 1, "idle_seconds", "Gui.idle_seconds", 0.5, 60, 0.5, 1, false, L" s");
    check(1, 1, "use_held_color", "Gui.use_held_color");
    colorw(1, 1, "held_color", "Gui.held_color");
    gap(1, 1, 8);
    note(1, 1, "Gui.note_spot", 90);

    /* ---------------- 2: Click ripple ---------------- */
    header(2, 0, "Gui.hdr_ripple");
    {
        Widget &c = combo(2, 0, "", "Gui.ripple_button",
                          modeItems({{"Gui.btn_left", "0"}, {"Gui.btn_right", "1"}, {"Gui.btn_middle", "2"}}));
        c.getStr = [] { return std::to_string(g->ripBtn); };
        c.setStr = [](const std::string &v) { g->ripBtn = std::atoi(v.c_str()) % 3; InvalidateRect(g->hwnd, nullptr, FALSE); };
    }
    colorw(2, 0, "~color", "Gui.color");
    slider(2, 0, "~alpha_start", "Gui.alpha_start", 0, 1, 0.01, 2, true);
    slider(2, 0, "~alpha_end", "Gui.alpha_end", 0, 1, 0.01, 2, true);
    slider(2, 0, "~diam_start", "Gui.diam_start", 2, 600, 1, 0, false, L" px");
    slider(2, 0, "~diam_end", "Gui.diam_end", 2, 800, 1, 0, false, L" px");
    slider(2, 0, "~line_width", "Gui.line_width", 1, 60, 1, 0, false, L" px");
    slider(2, 0, "~duration", "Gui.duration", 0.05, 3, 0.05, 2, false, L" s");
    combo(2, 0, "~easing", "Gui.easing", modeItems({{"Value.linear", "linear"}, {"Value.ease_out", "ease_out"}}));
    check(2, 0, "~filled", "Gui.filled");
    check(2, 0, "~double_ring", "Gui.double_ring");

    header(2, 1, "Gui.hdr_test");
    button(2, 1, "Gui.test_ripple", [] {
        const int b = g->ripBtn;
        HighlightEngine::forEach([&](HighlightEngine &e) { e.previewRipple(b); });
    }, true);
    gap(2, 1, 6);
    note(2, 1, "Gui.note_ripple", 120);

    /* ---------------- 3: Click sound ---------------- */
    header(3, 0, "Gui.hdr_sound");
    check(3, 0, "master_sound", "Gui.master_sound");
    {
        Widget &e = editw(3, 0, "wav_path", "Gui.wav_path");
        e.w = COL_W;
    }
    button(3, 0, "Gui.browse", [] {
        std::wstring f = pickFile(false, L"WAV\0*.wav\0\0", L"wav");
        if (!f.empty()) {
            M().setString("wav_path", toUtf8(f));
            populate();
            changed("wav_path", true);
        }
    });
    check(3, 0, "left_enabled", "Gui.snd_left");
    slider(3, 0, "left_volume", "Gui.volume", 0, 100, 1, 0, false, L"%");
    check(3, 0, "right_enabled", "Gui.snd_right");
    slider(3, 0, "right_volume", "Gui.volume", 0, 100, 1, 0, false, L"%");
    check(3, 0, "middle_enabled", "Gui.snd_middle");
    slider(3, 0, "middle_volume", "Gui.volume", 0, 100, 1, 0, false, L"%");

    header(3, 1, "Gui.hdr_test");
    button(3, 1, "Gui.test_left",   [] { M().applyLive(); ClickSoundApi::previewAll(0); }, true);
    button(3, 1, "Gui.test_right",  [] { M().applyLive(); ClickSoundApi::previewAll(1); }, true);
    button(3, 1, "Gui.test_middle", [] { M().applyLive(); ClickSoundApi::previewAll(2); }, true);
    gap(3, 1, 8);
    note(3, 1, "Gui.note_sound", 150);

    /* ---------------- 4: Keystrokes ---------------- */
    header(4, 0, "Gui.hdr_keys");
    combo(4, 0, "osd_mode", "Gui.osd_mode", modeItems({{"Value.osd_shortcuts", "Shortcuts"}, {"Value.osd_all", "All"}}));
    check(4, 0, "osd_show_mouse_clicks", "Gui.osd_mouse");
    check(4, 0, "osd_repeat_counter", "Gui.osd_repeat");
    check(4, 0, "osd_history", "Gui.osd_history");
    slider(4, 0, "osd_history_count", "Gui.osd_history_count", 1, 10, 1, 0, false);
    editw(4, 0, "osd_font_family", "Gui.osd_font");
    slider(4, 0, "osd_font_size", "Gui.osd_font_size", 8, 120, 1, 0, false, L" px");
    check(4, 0, "osd_font_bold", "Gui.osd_bold");
    colorw(4, 0, "osd_font_color", "Gui.osd_text_color");
    colorw(4, 0, "osd_bg_color", "Gui.osd_bg_color");
    slider(4, 0, "osd_bg_opacity", "Gui.osd_bg_opacity", 0, 255, 1, 0, false);
    slider(4, 0, "osd_corner_radius", "Gui.osd_corner", 0, 40, 1, 0, false, L" px");
    check(4, 0, "osd_shadow", "Gui.osd_shadow");
    check(4, 0, "osd_fade_in", "Gui.osd_fade");
    slider(4, 0, "osd_duration_ms", "Gui.osd_duration", 200, 20000, 100, 0, false, L" ms");

    header(4, 1, "Gui.hdr_position");
    {
        struct P { const char *id; double x, y; };
        static const P presets[] = {{"TopLeft", 0, 0}, {"TopCenter", .5, 0}, {"TopRight", 1, 0},
                                    {"MiddleLeft", 0, .5}, {"Center", .5, .5}, {"MiddleRight", 1, .5},
                                    {"BottomLeft", 0, 1}, {"BottomCenter", .5, 1}, {"BottomRight", 1, 1}};
        std::vector<Item> v;
        v.push_back({T("Gui.anchor_custom"), "Custom"});
        for (const auto &p : presets) v.push_back({T((std::string("Gui.anchor_") + p.id).c_str()), p.id});
        Widget &c = combo(4, 1, "", "Gui.osd_anchor", std::move(v));
        c.getStr = [] {
            const double ax = M().getDouble("osd_anchor_x"), ay = M().getDouble("osd_anchor_y");
            for (const auto &p : presets)
                if (std::fabs(p.x - ax) < 0.005 && std::fabs(p.y - ay) < 0.005) return std::string(p.id);
            return std::string("Custom");
        };
        c.setStr = [](const std::string &id) {
            for (const auto &p : presets)
                if (id == p.id) { M().setDouble("osd_anchor_x", p.x); M().setDouble("osd_anchor_y", p.y); }
            changed("osd_anchor_x", true);
        };
    }
    slider(4, 1, "osd_anchor_x", "Gui.osd_ax", 0, 1, 0.01, 2, true);
    slider(4, 1, "osd_anchor_y", "Gui.osd_ay", 0, 1, 0.01, 2, true);
    slider(4, 1, "osd_offset_x", "Gui.osd_ox", -1000, 1000, 1, 0, false, L" px");
    slider(4, 1, "osd_offset_y", "Gui.osd_oy", -1000, 1000, 1, 0, false, L" px");
    slider(4, 1, "osd_width", "Gui.osd_minw", 0, 3840, 10, 0, false, L" px");
    slider(4, 1, "osd_height", "Gui.osd_minh", 0, 1000, 5, 0, false, L" px");
    editw(4, 1, "osd_exclude_list", "Gui.osd_exclude");
    gap(4, 1, 4);
    button(4, 1, "Gui.test_osd", [] {
        HighlightEngine::forEach([&](HighlightEngine &e) { e.previewOsd("[ Preview ] Ctrl + Shift + P"); });
    }, true);
    note(4, 1, "Gui.note_keys", 110);

    /* ---------------- 5: Ignored shortcuts ---------------- */
    header(5, 0, "Gui.hdr_ignored");
    note(5, 0, "Gui.note_ignored", 78);
    editw(5, 0, "osd_ignored", "Gui.ignored_list", WT::Multi, 230);
    gap(5, 0, 8);
    {
        Widget w; w.type = WT::Button;
        w.textFn = [] { return T(g->recording ? "Gui.record_stop" : "Gui.record_start"); };
        w.activeFn = [] { return g->recording; };
        w.action = [] { if (g->recording) stopRecording(); else startRecording(); };
        addW(std::move(w), 5, 0, ROW_H - 2);
        advance(5, 0, ROW_H + 4);
    }
    button(5, 0, "Gui.remove_last", [] { removeLastIgnored(); }, false, 0, 172, false);
    button(5, 0, "Gui.clear_all", [] { clearIgnored(); }, false, 188, 172);
    {
        Widget w; w.type = WT::Note;
        w.textFn = [] { return g->recording ? T("Gui.recording_hint") : std::wstring(); };
        w.colorFn = [] { return C_WARN; };
        addW(std::move(w), 5, 0, 60);
        advance(5, 0, 60);
    }
    header(5, 1, "Gui.hdr_examples");
    note(5, 1, "Gui.note_ignored_examples", 210);

    /* ---------------- 6: Annotation ---------------- */
    header(6, 0, "Gui.hdr_annot");
    combo(6, 0, "annot_tool", "Gui.annot_tool",
          modeItems({{"Value.tool_pen", "Pen"}, {"Value.tool_highlighter", "Highlighter"}, {"Value.tool_line", "Line"},
                     {"Value.tool_arrow", "Arrow"}, {"Value.tool_rect", "Rect"}, {"Value.tool_ellipse", "Ellipse"}}));
    colorw(6, 0, "annot_color", "Gui.color");
    slider(6, 0, "annot_width", "Gui.line_width", 1, 60, 1, 0, false, L" px");
    slider(6, 0, "annot_opacity", "Gui.opacity", 0.05, 1, 0.05, 2, true);
    header(6, 1, "Gui.hdr_annot_actions");
    button(6, 1, "Gui.annot_toggle", [] { Actions::annotationToggle(); }, true);
    button(6, 1, "Gui.annot_undo",   [] { Actions::annotationUndo(); }, false, 0, 172, false);
    button(6, 1, "Gui.annot_redo",   [] { Actions::annotationRedo(); }, false, 188, 172);
    button(6, 1, "Gui.annot_clear",  [] { Actions::annotationClear(); }, false, 0, 172, false);
    button(6, 1, "Gui.annot_save",   [] { Actions::annotationSaveAll(); }, false, 188, 172);
    gap(6, 1, 8);
    note(6, 1, "Gui.note_annot", 190);

    /* ---------------- 7: Presets ---------------- */
    header(7, 0, "Gui.hdr_presets");
    for (const char *id : {"Presentation", "Tutorial", "Minimal", "HighContrast"}) {
        Widget w; w.type = WT::Button;
        w.text = T((std::string("Preset.") + id).c_str());
        const std::string pid = id;
        w.action = [pid] {
            if (M().applyPreset(pid)) { populate(); M().applyLive(); toast(T("Gui.toast_preset")); }
            InvalidateRect(g->hwnd, nullptr, FALSE);
        };
        addW(std::move(w), 7, 0, ROW_H - 2);
        advance(7, 0, ROW_H + 4);
    }
    gap(7, 0, 10);
    button(7, 0, "Gui.reset_defaults_all", [] {
        M().resetDefaults();
        populate();
        M().applyLive();
        toast(T("Gui.toast_reset"));
        InvalidateRect(g->hwnd, nullptr, FALSE);
    });
    header(7, 1, "Gui.hdr_about_presets");
    note(7, 1, "Gui.note_presets", 150);

    /* ---------------- 8: About ---------------- */
    header(8, 0, "Gui.hdr_about");
    note(8, 0, "Gui.about_text", 330);
    header(8, 1, "Gui.hdr_hotkeys");
    note(8, 1, "Gui.note_hotkeys", 200);
}

} // namespace

namespace {

/* ── painting ──────────────────────────────────────────────────────────── */
void roundPath(Gdiplus::GraphicsPath &p, const RECT &r, int rad) {
    const float x = static_cast<float>(r.left), y = static_cast<float>(r.top);
    const float w = static_cast<float>(r.right - r.left - 1), h = static_cast<float>(r.bottom - r.top - 1);
    const float d = static_cast<float>(rad) * 2.0f;
    if (rad <= 0 || w < d || h < d) { p.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

void fillRound(Gdiplus::Graphics &gr, const RECT &r, int rad, COLORREF fill, COLORREF border = CLR_INVALID) {
    Gdiplus::GraphicsPath path;
    roundPath(path, r, px(rad));
    Gdiplus::SolidBrush b(gp(fill));
    gr.FillPath(&b, &path);
    if (border != CLR_INVALID) {
        Gdiplus::Pen pen(gp(border), 1.0f);
        gr.DrawPath(&pen, &path);
    }
}

void text(HDC dc, const std::wstring &s, RECT r, UINT fmt, COLORREF col, HFONT f) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, col);
    HGDIOBJ old = SelectObject(dc, f);
    DrawTextW(dc, s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_NOPREFIX);
    SelectObject(dc, old);
}

bool visibleOnPage(const Widget &w) { return w.page == g->page || w.page == -1; }

void paintWidget(HDC dc, Gdiplus::Graphics &gr, const Widget &w) {
    RECT r = devRect(w);
    const int pad = px(2);
    RECT labelR = r;
    labelR.right = r.left + px(LABEL_W) - px(8);

    switch (w.type) {
    case WT::Header: {
        RECT t = r; t.bottom -= px(10);
        text(dc, w.text, t, DT_LEFT | DT_BOTTOM | DT_SINGLELINE, C_TEXT, g->fHead);
        Gdiplus::SolidBrush b(gp(C_ACCENT));
        gr.FillRectangle(&b, r.left, r.bottom - px(8), px(36), px(2));
        break;
    }
    case WT::Label: {
        text(dc, w.textFn ? w.textFn() : w.text, r, DT_LEFT | DT_VCENTER | DT_SINGLELINE,
             w.colorFn ? w.colorFn() : C_DIM, g->fNorm);
        break;
    }
    case WT::Note: {
        text(dc, w.textFn ? w.textFn() : w.text, r, DT_LEFT | DT_TOP | DT_WORDBREAK,
             w.colorFn ? w.colorFn() : C_DIM, g->fSmall);
        break;
    }
    case WT::Check: {
        const int bs = px(18);
        RECT box = {r.left, r.top + (r.bottom - r.top - bs) / 2, r.left + bs, r.top + (r.bottom - r.top - bs) / 2 + bs};
        const bool on = M().getBool(keyFor(w).c_str());
        fillRound(gr, box, 4, on ? C_ACCENT : C_CTRL, on ? C_ACCENT : C_BORDER);
        if (w.hot) { Gdiplus::Pen pen(gp(C_ACCENT2), 1.5f); Gdiplus::GraphicsPath p; roundPath(p, box, px(4)); gr.DrawPath(&pen, &p); }
        if (on) {
            Gdiplus::Pen tick(gp(RGB(255, 255, 255)), static_cast<Gdiplus::REAL>(2.0 * g->S));
            gr.DrawLine(&tick, box.left + bs * 0.24f, box.top + bs * 0.54f, box.left + bs * 0.43f, box.top + bs * 0.74f);
            gr.DrawLine(&tick, box.left + bs * 0.43f, box.top + bs * 0.74f, box.left + bs * 0.78f, box.top + bs * 0.28f);
        }
        gr.Flush(Gdiplus::FlushIntentionSync);
        RECT t = r; t.left += bs + px(10);
        text(dc, w.text, t, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_TEXT, g->fNorm);
        break;
    }
    case WT::Slider: {
        text(dc, w.text, labelR, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_TEXT, g->fNorm);
        RECT tr = trackRect(w);
        const double v = std::max(w.mn, std::min(w.mx, sliderGet(w)));
        const double t = (w.mx > w.mn) ? (v - w.mn) / (w.mx - w.mn) : 0.0;
        const int cy = (tr.top + tr.bottom) / 2, th = px(4), thumb = px(7);
        RECT bar = {tr.left, cy - th / 2, tr.right, cy + th / 2 + 1};
        fillRound(gr, bar, 2, C_CTRL);
        RECT fillr = {tr.left, bar.top, tr.left + static_cast<int>((tr.right - tr.left) * t), bar.bottom};
        if (fillr.right > fillr.left) fillRound(gr, fillr, 2, C_ACCENT);
        const int tx = tr.left + static_cast<int>((tr.right - tr.left) * t);
        const bool drag = (&w == &g->widgets[std::max(0, g->dragW)] && g->dragW >= 0);
        Gdiplus::SolidBrush tb(gp((w.hot || drag) ? C_ACCENT2 : RGB(235, 235, 245)));
        gr.FillEllipse(&tb, tx - thumb, cy - thumb, thumb * 2, thumb * 2);
        gr.Flush(Gdiplus::FlushIntentionSync);
        RECT vr = ctrlRect(w); vr.left = tr.right + px(8);
        text(dc, fmtValue(w, v), vr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, C_DIM, g->fNorm);
        break;
    }
    case WT::Combo: {
        text(dc, w.text, labelR, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_TEXT, g->fNorm);
        RECT c = ctrlRect(w);
        c.top += pad; c.bottom -= pad;
        fillRound(gr, c, 5, w.hot ? C_HOT : C_CTRL, C_BORDER);
        const int ax = c.right - px(16), ay = (c.top + c.bottom) / 2;
        Gdiplus::PointF tri[3] = {{static_cast<float>(ax - px(4)), static_cast<float>(ay - px(2))},
                                  {static_cast<float>(ax + px(4)), static_cast<float>(ay - px(2))},
                                  {static_cast<float>(ax), static_cast<float>(ay + px(3))}};
        Gdiplus::SolidBrush ab(gp(C_DIM));
        gr.FillPolygon(&ab, tri, 3);
        gr.Flush(Gdiplus::FlushIntentionSync);
        RECT t = c; t.left += px(10); t.right -= px(26);
        text(dc, comboText(w), t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, C_TEXT, g->fNorm);
        break;
    }
    case WT::Color: {
        text(dc, w.text, labelR, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_TEXT, g->fNorm);
        RECT c = ctrlRect(w);
        RECT sw = {c.left, c.top + pad + px(1), c.left + px(52), c.bottom - pad - px(1)};
        const COLORREF col = colorGet(w);
        fillRound(gr, sw, 4, col, w.hot ? C_ACCENT2 : C_BORDER);
        gr.Flush(Gdiplus::FlushIntentionSync);
        wchar_t hex[16];
        swprintf(hex, 16, L"#%02X%02X%02X", GetRValue(col), GetGValue(col), GetBValue(col));
        RECT t = c; t.left = sw.right + px(10);
        text(dc, hex, t, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_DIM, g->fNorm);
        break;
    }
    case WT::Button: {
        const bool prim = w.primary || (w.activeFn && w.activeFn());
        COLORREF fill = prim ? C_ACCENT : C_CTRL;
        if (w.down) fill = prim ? RGB(70, 110, 220) : C_BORDER;
        else if (w.hot) fill = prim ? C_ACCENT2 : C_HOT;
        fillRound(gr, r, 6, fill, prim ? fill : C_BORDER);
        gr.Flush(Gdiplus::FlushIntentionSync);
        const std::wstring label = w.textFn ? w.textFn() : w.text;
        text(dc, label, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE, prim ? RGB(255, 255, 255) : C_TEXT, g->fNorm);
        break;
    }
    case WT::Edit:
    case WT::Multi: {
        if (w.type == WT::Edit)
            text(dc, w.text, labelR, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_TEXT, g->fNorm);
        RECT c = ctrlRect(w);
        if (w.type == WT::Multi) c = r;
        if (w.type == WT::Edit) { c.top += pad; c.bottom -= pad; }
        fillRound(gr, c, 5, RGB(30, 30, 50), C_BORDER);
        gr.Flush(Gdiplus::FlushIntentionSync);
        break;
    }
    }
}

void paintAll(HDC target, const RECT &client) {
    const int W = client.right - client.left, H = client.bottom - client.top;
    HDC mem = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, W, H);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(mem, &client, bg);
    DeleteObject(bg);

    {
        Gdiplus::Graphics gr(mem);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

        /* content panel */
        RECT panel = {px(10), px(TAB_H), W - px(10), H - px(BAR_H)};
        fillRound(gr, panel, 8, C_PANEL);

        /* tabs */
        const int tabW = (W - px(24)) / TAB_COUNT;
        for (int i = 0; i < TAB_COUNT; ++i) {
            RECT t = {px(12) + i * tabW, px(4), px(12) + (i + 1) * tabW, px(TAB_H)};
            if (i == g->hotTab && i != g->page) fillRound(gr, t, 6, C_HOT);
            if (i == g->page) {
                Gdiplus::SolidBrush b(gp(C_ACCENT));
                gr.FillRectangle(&b, t.left + px(8), t.bottom - px(3), t.right - t.left - px(16), px(3));
            }
            gr.Flush(Gdiplus::FlushIntentionSync);
            text(mem, T(TABS[i].key), t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
                 i == g->page ? C_TEXT : C_DIM, i == g->page ? g->fBold : g->fNorm);
        }

        /* bottom separator */
        Gdiplus::Pen sep(gp(C_BORDER), 1.0f);
        gr.DrawLine(&sep, px(10), H - px(BAR_H), W - px(10), H - px(BAR_H));
        gr.Flush(Gdiplus::FlushIntentionSync);

        for (const Widget &w : g->widgets)
            if (visibleOnPage(w))
                paintWidget(mem, gr, w);
        gr.Flush(Gdiplus::FlushIntentionSync);

        /* status line: full width, just above the button bar (the gap between the
         * button groups is far too narrow for messages like "Added: Ctrl + Left Click") */
        RECT st = {px(26), H - px(BAR_H) - px(30), W - px(26), H - px(BAR_H) - px(8)};
        if (g->toastUntil > GetTickCount())
            text(mem, g->toast, st, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, C_ACCENT2, g->fNorm);
        else if (M().dirty())
            text(mem, T("Gui.unsaved"), st, DT_LEFT | DT_VCENTER | DT_SINGLELINE, C_WARN, g->fNorm);
    }

    BitBlt(target, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

} // namespace

namespace {

/* ── bottom bar ────────────────────────────────────────────────────────── */
void buildBar() {
    const int y = WIN_H - BAR_H - TAB_H - 8 + 12;
    auto bar = [&](const char *textKey, int x, int w, bool primary, std::function<void()> fn) {
        Widget b; b.type = WT::Button; b.page = -1; b.text = T(textKey); b.action = std::move(fn);
        b.primary = primary; b.x = x; b.y = y; b.w = w; b.h = 30;
        g->widgets.push_back(std::move(b));
    };
    bar("Gui.reset_defaults", 14, 132, false, [] {
        M().resetDefaults(); populate(); M().applyLive(); toast(T("Gui.toast_reset"));
    });
    bar("Gui.export", 154, 84, false, [] {
        std::wstring f = pickFile(true, L"JSON\0*.json\0\0", L"json");
        if (f.empty()) return;
        toast(M().exportToFile(toUtf8(f)) ? T("Gui.toast_exported") : T("Gui.toast_export_failed"));
    });
    bar("Gui.import", 246, 84, false, [] {
        std::wstring f = pickFile(false, L"JSON\0*.json\0\0", L"json");
        if (f.empty()) return;
        if (M().importFromFile(toUtf8(f))) { populate(); M().applyLive(); toast(T("Gui.toast_imported")); }
        else toast(T("Gui.toast_import_failed"));
    });
    bar("Gui.apply", WIN_W - 14 - 3 * 100 - 2 * 8, 100, false, [] { doApply(); });
    bar("Gui.save",  WIN_W - 14 - 2 * 100 - 8,     100, true,  [] { doSave(); });
    bar("Gui.cancel", WIN_W - 14 - 100,            100, false, [] { doCancel(); });
}

/* ── native text fields ───────────────────────────────────────────────── */
std::wstring toEdit(const std::string &utf8) {
    std::string n;
    for (size_t i = 0; i < utf8.size(); ++i) {   /* \n -> \r\n for EDIT */
        if (utf8[i] == '\r') continue;
        if (utf8[i] == '\n') n += "\r\n"; else n.push_back(utf8[i]);
    }
    return mhUtf8ToWide(n);
}

void placeEdits() {
    for (Widget &w : g->widgets) {
        if (!w.hwnd) continue;
        RECT c = (w.type == WT::Multi) ? devRect(w) : ctrlRect(w);
        if (w.type == WT::Multi) InflateRect(&c, -px(8), -px(8));
        else { c.left += px(8); c.right -= px(8); c.top += px(2) + px(5); c.bottom -= px(2) + px(5); }
        MoveWindow(w.hwnd, c.left, c.top, c.right - c.left, c.bottom - c.top, TRUE);
        ShowWindow(w.hwnd, visibleOnPage(w) ? SW_SHOW : SW_HIDE);
    }
}

void createEdits() {
    for (size_t i = 0; i < g->widgets.size(); ++i) {
        Widget &w = g->widgets[i];
        if (w.type != WT::Edit && w.type != WT::Multi) continue;
        DWORD style = WS_CHILD | ES_AUTOHSCROLL;
        if (w.type == WT::Multi) style |= ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL;
        w.hwnd = CreateWindowExW(0, L"EDIT", L"", style, 0, 0, 10, 10, g->hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(2000 + i)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(w.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g->fNorm), TRUE);
    }
}

void populate() {
    if (!g) return;
    g->updating = true;
    for (Widget &w : g->widgets)
        if (w.hwnd)
            SetWindowTextW(w.hwnd, toEdit(M().getString(w.key.c_str())).c_str());
    g->updating = false;
    if (g->hwnd) InvalidateRect(g->hwnd, nullptr, FALSE);
}

void setPage(int p) {
    if (p < 0 || p >= TAB_COUNT) return;
    if (p != g->page) stopRecording();
    g->page = p;
    placeEdits();
    InvalidateRect(g->hwnd, nullptr, FALSE);
}

/* ── choosing values ──────────────────────────────────────────────────── */
void chooseCombo(Widget &w, const std::string &value) {
    if (w.setStr) {
        w.setStr(value);
    } else {
        const std::string k = keyFor(w);
        M().setString(k.c_str(), value);
        changed(k, true);
        return;
    }
    if (g) InvalidateRect(g->hwnd, nullptr, FALSE);
}

void pickColor(Widget &w) {
    static COLORREF custom[16];
    CHOOSECOLORW cc;
    ZeroMemory(&cc, sizeof(cc));
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = g->hwnd;
    cc.rgbResult = colorGet(w);
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc) && g) {
        const std::string k = keyFor(w);
        M().setInt(k.c_str(), static_cast<int64_t>(0xFF000000u | (cc.rgbResult & 0xFFFFFFu)));
        changed(k, true);
    }
}

/* ── drop-down popup (own window; dark) ───────────────────────────────── */
struct Popup {
    HWND hwnd = nullptr;
    std::vector<Item> items;
    int widgetIdx = -1, hover = -1, scroll = 0, visible = 0, itemH = 0;
    std::string current;
};
Popup *pp = nullptr;

void closePopup() {
    if (!pp) return;
    Popup *p = pp;
    pp = nullptr;
    if (GetCapture() == p->hwnd) ReleaseCapture();
    DestroyWindow(p->hwnd);
    delete p;
}

LRESULT CALLBACK popupProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (pp) {
            RECT cr; GetClientRect(h, &cr);
            HBRUSH b = CreateSolidBrush(C_CTRL); FillRect(dc, &cr, b); DeleteObject(b);
            for (int i = 0; i < pp->visible; ++i) {
                const int idx = i + pp->scroll;
                if (idx >= static_cast<int>(pp->items.size())) break;
                RECT ir = {1, 1 + i * pp->itemH, cr.right - 1, 1 + (i + 1) * pp->itemH};
                if (idx == pp->hover) {
                    HBRUSH hb = CreateSolidBrush(C_HOT); FillRect(dc, &ir, hb); DeleteObject(hb);
                }
                if (pp->items[idx].value == pp->current) {
                    RECT mark = {ir.left, ir.top + 4, ir.left + 3, ir.bottom - 4};
                    HBRUSH ab = CreateSolidBrush(C_ACCENT); FillRect(dc, &mark, ab); DeleteObject(ab);
                }
                RECT tr = ir; tr.left += 12; tr.right -= 8;
                text(dc, pp->items[idx].text, tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, C_TEXT, g->fNorm);
            }
            HPEN pen = CreatePen(PS_SOLID, 1, C_BORDER);
            HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, 0, 0, cr.right, cr.bottom);
            SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (pp) {
            const int y = GET_Y_LPARAM(lp), x = GET_X_LPARAM(lp);
            RECT cr; GetClientRect(h, &cr);
            int hv = -1;
            if (x >= 0 && x < cr.right && y >= 1) hv = (y - 1) / pp->itemH + pp->scroll;
            if (hv >= static_cast<int>(pp->items.size()) || (y - 1) / pp->itemH >= pp->visible) hv = -1;
            if (hv != pp->hover) { pp->hover = hv; InvalidateRect(h, nullptr, FALSE); }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (pp && static_cast<int>(pp->items.size()) > pp->visible) {
            pp->scroll -= GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
            pp->scroll = std::max(0, std::min(pp->scroll, static_cast<int>(pp->items.size()) - pp->visible));
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
        if (!pp) return 0;
        RECT cr; GetClientRect(h, &cr);
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        const bool inside = x >= 0 && y >= 0 && x < cr.right && y < cr.bottom;
        if (m == WM_LBUTTONUP && inside && pp->hover < 0) return 0;   /* release on padding: ignore */
        if (inside && pp->hover >= 0) {
            const int widgetIdx = pp->widgetIdx;
            const std::string value = pp->items[pp->hover].value;
            closePopup();
            if (g && widgetIdx >= 0 && widgetIdx < static_cast<int>(g->widgets.size()))
                chooseCombo(g->widgets[widgetIdx], value);
        } else if (m == WM_LBUTTONDOWN && !inside) {
            closePopup();
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (pp && pp->hwnd == h && reinterpret_cast<HWND>(lp) != h) {
            Popup *p = pp; pp = nullptr; DestroyWindow(p->hwnd); delete p;
        }
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

void openPopup(int idx) {
    closePopup();
    Widget &w = g->widgets[idx];
    auto *p = new Popup();
    p->items = comboItems(w);
    p->widgetIdx = idx;
    p->current = comboValue(w);
    p->itemH = px(28);
    p->visible = std::min(static_cast<int>(p->items.size()), 10);
    if (p->items.empty()) { delete p; return; }
    for (size_t i = 0; i < p->items.size(); ++i)
        if (p->items[i].value == p->current) { p->hover = static_cast<int>(i); }
    if (p->hover >= p->visible) p->scroll = p->hover - p->visible + 1;

    RECT c = ctrlRect(w);
    POINT tl = {c.left, c.bottom - px(2)};
    ClientToScreen(g->hwnd, &tl);
    const int wpx = c.right - c.left, hpx = p->visible * p->itemH + 2;
    RECT work; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HMONITOR mon = MonitorFromPoint(tl, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi; mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
    int y = tl.y;
    if (y + hpx > work.bottom) y = tl.y - (c.bottom - c.top) - hpx + px(4);   /* open upwards */
    pp = p;
    p->hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, CLS_POPUP, L"", WS_POPUP,
                              tl.x, y, wpx, hpx, g->hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(p->hwnd, SW_SHOWNOACTIVATE);
    SetCapture(p->hwnd);
}

/* ── hit testing / interaction ────────────────────────────────────────── */
int hitWidget(int x, int y) {
    for (int i = static_cast<int>(g->widgets.size()) - 1; i >= 0; --i) {
        const Widget &w = g->widgets[i];
        if (!visibleOnPage(w)) continue;
        RECT r;
        switch (w.type) {
        case WT::Check: case WT::Button: r = devRect(w); break;
        case WT::Slider: case WT::Combo: case WT::Color: r = ctrlRect(w); break;
        default: continue;
        }
        if (inRect(r, x, y)) return i;
    }
    return -1;
}

int hitTab(int x, int y) {
    RECT cr; GetClientRect(g->hwnd, &cr);
    const int tabW = (cr.right - px(24)) / TAB_COUNT;
    if (y < px(4) || y > px(TAB_H) || x < px(12)) return -1;
    const int i = (x - px(12)) / tabW;
    return (i >= 0 && i < TAB_COUNT) ? i : -1;
}

void dragSlider(int idx, int x) {
    const Widget &w = g->widgets[idx];
    const RECT tr = trackRect(w);
    const double t = std::max(0.0, std::min(1.0, static_cast<double>(x - tr.left) / std::max(1, static_cast<int>(tr.right - tr.left))));
    sliderSet(w, w.mn + t * (w.mx - w.mn));
    changed(keyFor(w), false);
}

void clickWidget(int idx) {
    Widget &w = g->widgets[idx];
    switch (w.type) {
    case WT::Check: {
        const std::string k = keyFor(w);
        M().setBool(k.c_str(), !M().getBool(k.c_str()));
        changed(k, true);
        break;
    }
    case WT::Combo: openPopup(idx); break;
    case WT::Color: pickColor(w); break;
    default: break;
    }
}

/* Test / automation hook (WM_MH_ACT). Returns 1 if a widget was found. */
LRESULT automate(const ActMsg &a) {
    if (!a.key) return 0;
    const std::string key = a.key;
    for (size_t i = 0; i < g->widgets.size(); ++i) {
        Widget &w = g->widgets[i];
        const bool byText = key.rfind("text:", 0) == 0;
        const std::wstring curText = w.textFn ? w.textFn() : w.text;   /* toggle buttons change their label */
        if (byText ? (curText != T(key.c_str() + 5)) : (w.key != key)) continue;
        if (w.page >= 0 && w.page != g->page) setPage(w.page);
        const std::string val = a.value ? a.value : "";
        switch (w.type) {
        case WT::Check:
            if (a.value) M().setBool(keyFor(w).c_str(), val == "1"); else M().setBool(keyFor(w).c_str(), !M().getBool(keyFor(w).c_str()));
            changed(keyFor(w), true);
            return 1;
        case WT::Slider: sliderSet(w, std::atof(val.c_str())); changed(keyFor(w), true); return 1;
        case WT::Combo: chooseCombo(w, val); return 1;
        case WT::Color: M().setInt(keyFor(w).c_str(), static_cast<int64_t>(0xFF000000u | (std::strtoul(val.c_str(), nullptr, 16) & 0xFFFFFFu)));
                        changed(keyFor(w), true); return 1;
        case WT::Edit: case WT::Multi:
            M().setString(w.key.c_str(), val); populate(); changed(w.key, true); return 1;
        case WT::Button: { auto fn = w.action; if (fn) fn(); return 1; }
        default: return 0;
        }
    }
    return 0;
}

/* ── main window procedure ────────────────────────────────────────────── */
void trackLeave() {
    TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, g->hwnd, 0};
    TrackMouseEvent(&t);
}

LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (!g) return DefWindowProcW(h, m, wp, lp);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT cr; GetClientRect(h, &cr);
        paintAll(dc, cr);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {            /* screen-capture tools, PrintWindow, automated tests */
        HDC dc = reinterpret_cast<HDC>(wp);
        RECT cr; GetClientRect(h, &cr);
        paintAll(dc, cr);
        for (const Widget &w : g->widgets) {          /* native EDITs are not captured: draw their text */
            if (!w.hwnd || !visibleOnPage(w)) continue;
            RECT r;
            GetWindowRect(w.hwnd, &r);
            MapWindowPoints(nullptr, h, reinterpret_cast<POINT *>(&r), 2);
            const int n = GetWindowTextLengthW(w.hwnd);
            std::wstring t(static_cast<size_t>(n) + 1, L'\0');
            GetWindowTextW(w.hwnd, &t[0], n + 1);
            t.resize(static_cast<size_t>(n));
            text(dc, t, r, (w.type == WT::Multi ? DT_LEFT | DT_TOP | DT_WORDBREAK : DT_LEFT | DT_VCENTER | DT_SINGLELINE),
                 C_TEXT, g->fNorm);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        trackLeave();
        if (g->dragW >= 0) { dragSlider(g->dragW, x); return 0; }
        bool dirty = false;
        const int hw = hitWidget(x, y), ht = hitTab(x, y);
        for (int i = 0; i < static_cast<int>(g->widgets.size()); ++i) {
            const bool hot = (i == hw);
            if (g->widgets[i].hot != hot) { g->widgets[i].hot = hot; dirty = true; }
        }
        if (g->hotTab != ht) { g->hotTab = ht; dirty = true; }
        if (dirty) InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSELEAVE:
        for (auto &w : g->widgets) { w.hot = false; w.down = false; }
        g->hotTab = -1;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        SetFocus(h);
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        const int ht = hitTab(x, y);
        if (ht >= 0) { setPage(ht); return 0; }
        const int i = hitWidget(x, y);
        if (i < 0) return 0;
        Widget &w = g->widgets[i];
        if (w.type == WT::Slider) { g->dragW = i; SetCapture(h); dragSlider(i, x); }
        else if (w.type == WT::Button) { w.down = true; SetCapture(h); InvalidateRect(h, nullptr, FALSE); }
        else clickWidget(i);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g->dragW >= 0) {
            g->dragW = -1;
            ReleaseCapture();
            changed("", true);
            M().applyLive();
            return 0;
        }
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        for (int i = 0; i < static_cast<int>(g->widgets.size()); ++i) {
            Widget &w = g->widgets[i];
            if (w.type == WT::Button && w.down) {
                w.down = false;
                if (GetCapture() == h) ReleaseCapture();
                InvalidateRect(h, nullptr, FALSE);
                if (hitWidget(x, y) == i) {
                    auto fn = w.action;   /* copy: the action may destroy this window */
                    if (fn) fn();
                }
                return 0;
            }
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (g->dragW >= 0 && reinterpret_cast<HWND>(lp) != h) g->dragW = -1;
        return 0;
    case WM_KEYDOWN:
        if (g->recording) return 0;                      /* recorded globally; Esc must not close the window */
        if (wp == VK_ESCAPE) { doCancel(); return 0; }
        break;
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (g->recording) return 0;                      /* Alt must not activate the window menu */
        break;
    case WM_SYSCOMMAND:
        if (g->recording && (wp & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE && !g->updating) {
            const int id = LOWORD(wp) - 2000;
            if (id >= 0 && id < static_cast<int>(g->widgets.size()) && g->widgets[id].hwnd) {
                Widget &w = g->widgets[id];
                const int n = GetWindowTextLengthW(w.hwnd);
                std::wstring s(static_cast<size_t>(n) + 1, L'\0');
                GetWindowTextW(w.hwnd, &s[0], n + 1);
                s.resize(static_cast<size_t>(n));
                M().setString(w.key.c_str(), toUtf8(s));
                changed(w.key, false);
            }
        }
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetTextColor(dc, C_TEXT);
        SetBkColor(dc, RGB(30, 30, 50));
        return reinterpret_cast<LRESULT>(g->editBrush);
    }
    case WM_TIMER:
        if (wp == 1) { KillTimer(h, 1); InvalidateRect(h, nullptr, FALSE); }
        else if (wp == 2) pollRecorder();
        return 0;
    case WM_MH_QUERY: {               /* automation: "export:<path>" / "import:<path>" (no file dialog) */
        const char *cmd = reinterpret_cast<const char *>(lp);
        if (cmd && std::strncmp(cmd, "export:", 7) == 0)
            return M().exportToFile(cmd + 7) ? 1 : 0;
        if (cmd && std::strncmp(cmd, "import:", 7) == 0) {
            const bool ok = M().importFromFile(cmd + 7);
            if (ok) { populate(); M().applyLive(); }
            return ok ? 1 : 0;
        }
        return 0;
    }
    case WM_MH_SELECT_TAB: setPage(static_cast<int>(wp)); return 1;
    case WM_MH_ACT: return automate(*reinterpret_cast<const ActMsg *>(lp));
    case WM_CLOSE:
        doCancel();
        return 0;
    case WM_DESTROY: {
        stopRecording();
        closePopup();
        M().end();
        for (HFONT f : {g->fNorm, g->fBold, g->fHead, g->fSmall}) if (f) DeleteObject(f);
        if (g->bgBrush) DeleteObject(g->bgBrush);
        if (g->editBrush) DeleteObject(g->editBrush);
        const ULONG_PTR tok = g->gdipToken;
        delete g;
        g = nullptr;
        Gdiplus::GdiplusShutdown(tok);
        return 0;
    }
    }
    return DefWindowProcW(h, m, wp, lp);
}

HFONT mkFont(int px_, bool bold) {
    return CreateFontW(-px_, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

UINT dpiFor(HWND ref) {
    typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
    if (HMODULE u = GetModuleHandleW(L"user32.dll"))
        if (auto fn = reinterpret_cast<GetDpiForWindowFn>(reinterpret_cast<void *>(GetProcAddress(u, "GetDpiForWindow"))))
            if (ref) { UINT d = fn(ref); if (d) return d; }
    HDC dc = GetDC(nullptr);
    const UINT d = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
    ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

} // namespace

/* ── public API ──────────────────────────────────────────────────────── */
namespace SettingsWindow {

bool isOpen() { return g && g->hwnd; }

void show() {
    if (g && g->hwnd) {
        if (IsIconic(g->hwnd)) ShowWindow(g->hwnd, SW_RESTORE);
        ShowWindow(g->hwnd, SW_SHOW);
        SetForegroundWindow(g->hwnd);
        return;
    }

    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool classes = false;
    if (!classes) {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpfnWndProc = mainProc;
        wc.lpszClassName = CLS_MAIN;
        RegisterClassExW(&wc);
        wc.lpfnWndProc = popupProc;
        wc.lpszClassName = CLS_POPUP;
        wc.style = CS_DROPSHADOW;
        RegisterClassExW(&wc);
        classes = true;
    }

    g = new State();
    Gdiplus::GdiplusStartupInput gsi;
    if (Gdiplus::GdiplusStartup(&g->gdipToken, &gsi, nullptr) != Gdiplus::Ok) {
        blog(LOG_ERROR, "[mouse-highlight] settings window: GDI+ startup failed");
        delete g; g = nullptr;
        return;
    }

    g->owner = static_cast<HWND>(obs_frontend_get_main_window_handle());
    g->S = static_cast<double>(dpiFor(g->owner)) / 96.0;
    g->fNorm = mkFont(px(13), false);
    g->fBold = mkFont(px(13), true);
    g->fHead = mkFont(px(17), true);
    g->fSmall = mkFont(px(12), false);
    g->bgBrush = CreateSolidBrush(C_BG);
    g->editBrush = CreateSolidBrush(RGB(30, 30, 50));

    M().begin();
    Monitors::refresh();
    buildPages();
    buildBar();

    RECT want = {0, 0, px(WIN_W), px(WIN_H)};
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&want, style, FALSE, 0);
    const int ww = want.right - want.left, wh = want.bottom - want.top;

    RECT area; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    if (g->owner) {
        HMONITOR mon = MonitorFromWindow(g->owner, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi; mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) area = mi.rcWork;
    }
    const int x = area.left + std::max(0, (static_cast<int>(area.right - area.left) - ww) / 2);
    const int y = area.top + std::max(0, (static_cast<int>(area.bottom - area.top) - wh) / 2);

    g->hwnd = CreateWindowExW(0, CLS_MAIN, T("Gui.title").c_str(), style, x, y, ww, wh, g->owner, nullptr, inst, nullptr);
    if (!g->hwnd) {
        blog(LOG_ERROR, "[mouse-highlight] settings window: CreateWindow failed (%lu)", GetLastError());
        M().end();
        const ULONG_PTR tok = g->gdipToken;
        delete g; g = nullptr;
        Gdiplus::GdiplusShutdown(tok);
        return;
    }

    /* dark title bar (Windows 10 1809+ / 11) */
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
        typedef HRESULT(WINAPI * SetAttrFn)(HWND, DWORD, LPCVOID, DWORD);
        if (auto fn = reinterpret_cast<SetAttrFn>(reinterpret_cast<void *>(GetProcAddress(dwm, "DwmSetWindowAttribute")))) {
            const BOOL on = TRUE;
            if (FAILED(fn(g->hwnd, 20, &on, sizeof(on)))) fn(g->hwnd, 19, &on, sizeof(on));
        }
        FreeLibrary(dwm);
    }

    createEdits();
    populate();
    placeEdits();
    ShowWindow(g->hwnd, SW_SHOW);
    SetForegroundWindow(g->hwnd);
    UpdateWindow(g->hwnd);
}

void close() {
    if (g && g->hwnd) {
        M().revert();
        DestroyWindow(g->hwnd);
    }
}

} // namespace SettingsWindow

extern "C" void mh_open_settings(void) { SettingsWindow::show(); }
