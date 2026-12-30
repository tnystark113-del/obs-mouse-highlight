/*
 * src/actions/actions.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

#include <util/base.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <vector>

#include "actions.h"
#include "../config/presets.h"
#include "../engine/highlight_engine.h"
#include "../util/text_util.h"

namespace {

const char *FILTER_ID  = "mouse_highlight_filter";
const char *OVERLAY_ID = "mouse_highlight_overlay";

struct EnumCtx {
    const std::function<void(obs_source_t *)> *fn;
};

void filterCb(obs_source_t *, obs_source_t *filter, void *param) {
    auto *ctx = static_cast<EnumCtx *>(param);
    const char *id = obs_source_get_id(filter);
    if (id && std::strcmp(id, FILTER_ID) == 0)
        (*ctx->fn)(filter);
}

bool sourceCb(void *param, obs_source_t *src) {
    auto *ctx = static_cast<EnumCtx *>(param);
    const char *id = obs_source_get_id(src);
    if (id && std::strcmp(id, OVERLAY_ID) == 0)
        (*ctx->fn)(src);
    obs_source_enum_filters(src, filterCb, ctx);
    return true;
}

std::string picturesDir() {
    PWSTR wp = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &wp)) && wp)
        base = wp;
    if (wp)
        CoTaskMemFree(wp);
    if (base.empty()) {
        wchar_t tmp[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, tmp);
        base.assign(tmp, n);
    }
    std::wstring dir = base + L"\\OBS Mouse Highlight";
    CreateDirectoryW(dir.c_str(), nullptr);

    char u8[MAX_PATH * 4] = {0};
    WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, u8, sizeof(u8), nullptr, nullptr);
    return u8;
}

} // namespace

namespace Actions {

void forEachHighlightSource(const std::function<void(obs_source_t *)> &fn) {
    EnumCtx ctx{&fn};
    obs_enum_sources(sourceCb, &ctx);
    obs_enum_scenes(sourceCb, &ctx);
}

bool readBool(const char *key, bool fallback) {
    bool value = fallback, found = false;
    forEachHighlightSource([&](obs_source_t *src) {
        if (found)
            return;
        obs_data_t *s = obs_source_get_settings(src);
        value = obs_data_get_bool(s, key);
        obs_data_release(s);
        found = true;
    });
    return value;
}

void setBoolEverywhere(const char *key, bool value) {
    forEachHighlightSource([&](obs_source_t *src) {
        obs_data_t *s = obs_source_get_settings(src);
        obs_data_set_bool(s, key, value);
        obs_source_update(src, s);
        obs_data_release(s);
    });
}

bool toggleBoolEverywhere(const char *key) {
    const bool nv = !readBool(key, true);
    setBoolEverywhere(key, nv);
    return nv;
}

void applyPresetEverywhere(const std::string &name) {
    forEachHighlightSource([&](obs_source_t *src) {
        obs_data_t *s = obs_source_get_settings(src);
        if (Presets::apply(name.c_str(), s))
            obs_source_update(src, s);
        obs_data_release(s);
    });
}

bool annotationAnyActive() {
    bool any = false;
    HighlightEngine::forEach([&](HighlightEngine &e) { any = any || (!e.isDesktop() && e.annotation().isActive()); });
    return any;
}

void annotationToggle() {
    const bool target = !annotationAnyActive();
    HighlightEngine::forEach([&](HighlightEngine &e) { if (!e.isDesktop()) e.annotation().setActive(target); });
    HighlightEngine::refreshSwallowState();
}

void annotationUndo()  { HighlightEngine::forEach([](HighlightEngine &e) { if (!e.isDesktop()) e.annotation().undo(); }); }
void annotationRedo()  { HighlightEngine::forEach([](HighlightEngine &e) { if (!e.isDesktop()) e.annotation().redo(); }); }
void annotationClear() { HighlightEngine::forEach([](HighlightEngine &e) { if (!e.isDesktop()) e.annotation().clear(); }); }

void annotationSetTool(const char *toolId) {
    const AnnotationTool t = annotationToolFromString(toolId);
    HighlightEngine::forEach([&](HighlightEngine &e) { if (!e.isDesktop()) e.annotation().setTool(t); });
}

bool saveAnnotationPng(HighlightEngine *e) {
    if (!e)
        return false;
    obs_source_t *target = e->saveTarget();
    uint32_t w = 0, h = 0;
    e->saveSize(w, h);
    if (!target || !w || !h) {
        blog(LOG_WARNING, "[mouse-highlight] save annotation: source has no size yet");
        return false;
    }
    char stamp[64];
    std::time_t t = std::time(nullptr);
    std::tm tmv;
    localtime_s(&tmv, &t);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &tmv);

    char name[128];
    static int counter = 0;
    std::snprintf(name, sizeof(name), "annotation_%s_%d.png", stamp, ++counter);
    const std::string path = picturesDir() + "\\" + name;

    const bool ok = AnnotationManager::saveSourceToPng(target, path, w, h);
    if (ok)
        blog(LOG_INFO, "[mouse-highlight] annotation saved: %s", path.c_str());
    else
        blog(LOG_WARNING, "[mouse-highlight] could not save annotation to %s", path.c_str());
    return ok;
}

void annotationSaveAll() {
    /* One PNG per engine that actually has strokes.  If nothing has been drawn
     * yet but annotation mode is on, save the first active engine so the
     * hotkey never silently does nothing. */
    std::vector<HighlightEngine *> withShapes, active;
    HighlightEngine::forEach([&](HighlightEngine &e) {
        if (e.isDesktop()) return;
        if (e.annotation().shapeCount() > 0)
            withShapes.push_back(&e);
        else if (e.annotation().isActive())
            active.push_back(&e);
    });
    std::vector<HighlightEngine *> todo = withShapes;
    if (todo.empty() && !active.empty())
        todo.push_back(active.front());

    /* Saving takes the graphics lock and renders sources, so it runs outside
     * the registry lock. The engines stay alive because OBS destroys sources
     * on the UI thread, and hotkeys/buttons run there or are serialised by it. */
    for (HighlightEngine *e : todo)
        saveAnnotationPng(e);
}

} // namespace Actions
