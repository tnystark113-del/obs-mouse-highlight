/*
 * src/ui/settings_model.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <obs-frontend-api.h>
#include <util/base.h>

#include <cstring>
#include <functional>

#include "settings_model.h"
#include "../actions/actions.h"
#include "../audio/click_sound_source.h"
#include "../config/presets.h"
#include "../engine/highlight_engine.h"
#include "../util/text_util.h"

namespace {

const char *FILTER_ID = "mouse_highlight_filter";
const char *SOUND_ID  = "mouse_click_sound";
const char *FILTER_NAME = "Mouse Highlight";

void forEachItem(obs_data_t *d, const std::function<void(const char *, obs_data_type, obs_data_number_type)> &fn) {
    for (obs_data_item_t *it = obs_data_first(d); it; obs_data_item_next(&it)) {
        const obs_data_type t = obs_data_item_gettype(it);
        fn(obs_data_item_get_name(it), t, t == OBS_DATA_NUMBER ? obs_data_item_numtype(it) : OBS_DATA_NUM_INVALID);
    }
}

/* Copy one value; `src` resolves defaults, so every key always gets a value. */
void copyValue(obs_data_t *src, obs_data_t *dst, const char *name, obs_data_type t, obs_data_number_type nt) {
    switch (t) {
    case OBS_DATA_STRING:  obs_data_set_string(dst, name, obs_data_get_string(src, name)); break;
    case OBS_DATA_BOOLEAN: obs_data_set_bool(dst, name, obs_data_get_bool(src, name)); break;
    case OBS_DATA_NUMBER:
        if (nt == OBS_DATA_NUM_DOUBLE) obs_data_set_double(dst, name, obs_data_get_double(src, name));
        else                           obs_data_set_int(dst, name, obs_data_get_int(src, name));
        break;
    default: break;
    }
}

void copyKeys(obs_data_t *defaults, obs_data_t *src, obs_data_t *dst) {
    forEachItem(defaults, [&](const char *n, obs_data_type t, obs_data_number_type nt) { copyValue(src, dst, n, t, nt); });
}

struct EnumSound {
    std::function<void(obs_source_t *)> *fn;
};
bool soundEnum(void *p, obs_source_t *s) {
    const char *id = obs_source_get_id(s);
    if (id && std::strcmp(id, SOUND_ID) == 0)
        (*static_cast<EnumSound *>(p)->fn)(s);
    return true;
}
void forEachSound(const std::function<void(obs_source_t *)> &fn) {
    std::function<void(obs_source_t *)> f = fn;
    EnumSound ctx{&f};
    obs_enum_sources(soundEnum, &ctx);
}

obs_source_t *findFilter(obs_source_t *parent) {
    struct Ctx { obs_source_t *found = nullptr; } ctx;
    obs_source_enum_filters(parent,
        [](obs_source_t *, obs_source_t *filter, void *p) {
            const char *id = obs_source_get_id(filter);
            auto *c = static_cast<Ctx *>(p);
            if (!c->found && id && std::strcmp(id, FILTER_ID) == 0)
                c->found = filter;
        }, &ctx);
    return ctx.found; /* borrowed: valid while the parent holds it */
}

} // namespace

SettingsModel &SettingsModel::get() {
    static SettingsModel m;
    return m;
}

/* ── lifetime ──────────────────────────────────────────────────────────── */
void SettingsModel::clearSnapshots() {
    for (auto &s : _snaps) {
        if (s.weak) obs_weak_source_release(s.weak);
        if (s.data) obs_data_release(s.data);
    }
    _snaps.clear();
}

void SettingsModel::loadDraftFrom(obs_data_t *engineSrc, obs_data_t *soundSrc) {
    if (_engDraft) obs_data_release(_engDraft);
    if (_sndDraft) obs_data_release(_sndDraft);
    _engDraft = obs_data_create();
    _sndDraft = obs_data_create();
    copyKeys(_engDefaults, engineSrc ? engineSrc : _engDefaults, _engDraft);
    copyKeys(_sndDefaults, soundSrc ? soundSrc : _sndDefaults, _sndDraft);
}

void SettingsModel::begin() {
    end();
    _engDefaults = obs_data_create();
    HighlightEngine::getDefaults(_engDefaults);
    _sndDefaults = obs_data_create();
    ClickSoundApi::defaults(_sndDefaults);
    _engKeys.clear();
    _sndKeys.clear();
    forEachItem(_engDefaults, [&](const char *n, obs_data_type, obs_data_number_type) { _engKeys.insert(n); });
    forEachItem(_sndDefaults, [&](const char *n, obs_data_type, obs_data_number_type) { _sndKeys.insert(n); });

    obs_data_t *firstEng = nullptr, *firstSnd = nullptr;

    Actions::forEachHighlightSource([&](obs_source_t *src) {
        obs_data_t *cur = obs_source_get_settings(src);
        Snapshot sn;
        sn.weak = obs_source_get_weak_source(src);
        sn.data = obs_data_create();
        copyKeys(_engDefaults, cur, sn.data);
        sn.sound = false;
        _snaps.push_back(sn);
        if (!firstEng) firstEng = cur; else obs_data_release(cur);
    });
    forEachSound([&](obs_source_t *src) {
        obs_data_t *cur = obs_source_get_settings(src);
        Snapshot sn;
        sn.weak = obs_source_get_weak_source(src);
        sn.data = obs_data_create();
        copyKeys(_sndDefaults, cur, sn.data);
        sn.sound = true;
        _snaps.push_back(sn);
        if (!firstSnd) firstSnd = cur; else obs_data_release(cur);
    });

    loadDraftFrom(firstEng, firstSnd);
    if (firstEng) obs_data_release(firstEng);
    if (firstSnd) obs_data_release(firstSnd);
    _dirty = false;
    _active = true;
}

void SettingsModel::end() {
    clearSnapshots();
    if (_engDraft)    { obs_data_release(_engDraft);    _engDraft = nullptr; }
    if (_sndDraft)    { obs_data_release(_sndDraft);    _sndDraft = nullptr; }
    if (_engDefaults) { obs_data_release(_engDefaults); _engDefaults = nullptr; }
    if (_sndDefaults) { obs_data_release(_sndDefaults); _sndDefaults = nullptr; }
    _active = false;
    _dirty = false;
}

/* ── draft access ──────────────────────────────────────────────────────── */
obs_data_t *SettingsModel::datasetFor(const char *key) const {
    return _sndKeys.count(key) ? _sndDraft : _engDraft;
}

bool SettingsModel::getBool(const char *k) const { return _active && obs_data_get_bool(datasetFor(k), k); }
int64_t SettingsModel::getInt(const char *k) const { return _active ? obs_data_get_int(datasetFor(k), k) : 0; }
double SettingsModel::getDouble(const char *k) const { return _active ? obs_data_get_double(datasetFor(k), k) : 0.0; }
std::string SettingsModel::getString(const char *k) const {
    return _active ? std::string(obs_data_get_string(datasetFor(k), k)) : std::string();
}
void SettingsModel::setBool(const char *k, bool v)   { if (_active) { obs_data_set_bool(datasetFor(k), k, v); _dirty = true; } }
void SettingsModel::setInt(const char *k, int64_t v) { if (_active) { obs_data_set_int(datasetFor(k), k, v); _dirty = true; } }
void SettingsModel::setDouble(const char *k, double v) { if (_active) { obs_data_set_double(datasetFor(k), k, v); _dirty = true; } }
void SettingsModel::setString(const char *k, const std::string &v) {
    if (_active) { obs_data_set_string(datasetFor(k), k, v.c_str()); _dirty = true; }
}

/* ── apply / commit / revert ───────────────────────────────────────────── */
void SettingsModel::applyLive() {
    if (!_active)
        return;
    Actions::forEachHighlightSource([&](obs_source_t *src) {
        obs_data_t *s = obs_source_get_settings(src);
        copyKeys(_engDefaults, _engDraft, s);
        obs_source_update(src, s);
        obs_data_release(s);
    });
    forEachSound([&](obs_source_t *src) {
        obs_data_t *s = obs_source_get_settings(src);
        copyKeys(_sndDefaults, _sndDraft, s);
        obs_source_update(src, s);
        obs_data_release(s);
    });
}

void SettingsModel::commit() {
    if (!_active)
        return;
    applyLive();
    /* new baseline = draft; sources created after begin() get one too */
    clearSnapshots();
    Actions::forEachHighlightSource([&](obs_source_t *src) {
        Snapshot sn;
        sn.weak = obs_source_get_weak_source(src);
        sn.data = obs_data_create();
        copyKeys(_engDefaults, _engDraft, sn.data);
        _snaps.push_back(sn);
    });
    forEachSound([&](obs_source_t *src) {
        Snapshot sn;
        sn.weak = obs_source_get_weak_source(src);
        sn.data = obs_data_create();
        copyKeys(_sndDefaults, _sndDraft, sn.data);
        sn.sound = true;
        _snaps.push_back(sn);
    });
    _dirty = false;
    obs_frontend_save();
}

void SettingsModel::revert() {
    if (!_active)
        return;
    obs_data_t *firstEng = nullptr, *firstSnd = nullptr;
    for (auto &sn : _snaps) {
        obs_source_t *src = obs_weak_source_get_source(sn.weak);
        if (!src)
            continue; /* source was deleted while the window was open */
        obs_source_update(src, sn.data);
        if (sn.sound ? !firstSnd : !firstEng)
            (sn.sound ? firstSnd : firstEng) = sn.data;
        obs_source_release(src);
    }
    loadDraftFrom(firstEng, firstSnd);
    _dirty = false;
}

void SettingsModel::resetDefaults() {
    if (!_active)
        return;
    loadDraftFrom(nullptr, nullptr);
    _dirty = true;
}

bool SettingsModel::applyPreset(const std::string &name) {
    if (!_active)
        return false;
    const bool ok = Presets::apply(name.c_str(), _engDraft);
    if (ok)
        _dirty = true;
    return ok;
}

/* ── targets ───────────────────────────────────────────────────────────── */
int SettingsModel::highlightCount() const {
    int n = 0;
    Actions::forEachHighlightSource([&](obs_source_t *) { ++n; });
    return n;
}

int SettingsModel::soundCount() const {
    int n = 0;
    forEachSound([&](obs_source_t *) { ++n; });
    return n;
}

std::vector<std::string> SettingsModel::displayCaptureNames() const {
    std::vector<std::string> names;
    obs_enum_sources(
        [](void *p, obs_source_t *s) {
            const char *id = obs_source_get_id(s);
            if (id && std::strcmp(id, "monitor_capture") == 0)
                static_cast<std::vector<std::string> *>(p)->push_back(obs_source_get_name(s));
            return true;
        }, &names);
    return names;
}

bool SettingsModel::hasFilter(const std::string &captureName) const {
    obs_source_t *src = obs_get_source_by_name(captureName.c_str());
    if (!src)
        return false;
    const bool has = findFilter(src) != nullptr;
    obs_source_release(src);
    return has;
}

bool SettingsModel::addFilter(const std::string &captureName) {
    obs_source_t *src = obs_get_source_by_name(captureName.c_str());
    if (!src)
        return false;
    bool ok = false;
    if (!findFilter(src)) {
        obs_data_t *s = obs_data_create();
        if (_active)
            copyKeys(_engDefaults, _engDraft, s);
        obs_source_t *f = obs_source_create(FILTER_ID, FILTER_NAME, s, nullptr);
        obs_data_release(s);
        if (f) {
            obs_source_filter_add(src, f);
            obs_source_release(f);
            ok = true;
        }
    }
    obs_source_release(src);
    return ok;
}

bool SettingsModel::removeFilter(const std::string &captureName) {
    obs_source_t *src = obs_get_source_by_name(captureName.c_str());
    if (!src)
        return false;
    bool ok = false;
    if (obs_source_t *f = findFilter(src)) {
        obs_source_get_ref(f);
        obs_source_filter_remove(src, f);
        obs_source_release(f);
        ok = true;
    }
    obs_source_release(src);
    return ok;
}

bool SettingsModel::addSoundSourceToCurrentScene() {
    if (obs_source_t *existing = obs_get_source_by_name("Mouse Click Sound")) {
        obs_source_release(existing);
        return false;
    }
    obs_data_t *s = obs_data_create();
    if (_active)
        copyKeys(_sndDefaults, _sndDraft, s);
    obs_source_t *snd = obs_source_create(SOUND_ID, "Mouse Click Sound", s, nullptr);
    obs_data_release(s);
    if (!snd)
        return false;
    bool added = false;
    if (obs_source_t *sceneSrc = obs_frontend_get_current_scene()) {
        if (obs_scene_t *scene = obs_scene_from_source(sceneSrc)) {
            obs_scene_add(scene, snd);
            added = true;
        }
        obs_source_release(sceneSrc);
    }
    obs_source_release(snd);
    return added;
}

/* ── export / import ───────────────────────────────────────────────────── */
bool SettingsModel::exportToFile(const std::string &utf8Path) const {
    if (!_active)
        return false;
    obs_data_t *all = obs_data_create();
    copyKeys(_engDefaults, _engDraft, all);
    copyKeys(_sndDefaults, _sndDraft, all);
    const char *json = obs_data_get_json_pretty(all);
    bool ok = false;
    if (json) {
        const std::wstring w = mhUtf8ToWide(utf8Path);
        HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD wrote = 0;
            const DWORD len = static_cast<DWORD>(std::strlen(json));
            ok = WriteFile(h, json, len, &wrote, nullptr) && wrote == len;
            CloseHandle(h);
        }
    }
    obs_data_release(all);
    return ok;
}

bool SettingsModel::importFromFile(const std::string &utf8Path) {
    if (!_active)
        return false;
    const std::wstring w = mhUtf8ToWide(utf8Path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER sz;
    std::string text;
    if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (4 << 20)) {
        text.resize(static_cast<size_t>(sz.QuadPart));
        DWORD got = 0;
        if (!ReadFile(h, &text[0], static_cast<DWORD>(text.size()), &got, nullptr) || got != text.size())
            text.clear();
    }
    CloseHandle(h);
    if (text.empty())
        return false;

    obs_data_t *in = obs_data_create_from_json(text.c_str());
    if (!in)
        return false;
    int copied = 0;
    auto take = [&](obs_data_t *defaults, obs_data_t *draft) {
        forEachItem(defaults, [&](const char *n, obs_data_type t, obs_data_number_type nt) {
            if (obs_data_has_user_value(in, n)) {
                copyValue(in, draft, n, t, nt);
                ++copied;
            }
        });
    };
    take(_engDefaults, _engDraft);
    take(_sndDefaults, _sndDraft);
    obs_data_release(in);
    if (copied > 0)
        _dirty = true;
    return copied > 0;
}
