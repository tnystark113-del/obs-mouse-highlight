/*
 * src/ui/settings_model.h
 * Draft / Apply / Save / Cancel logic behind the Tools-menu settings window.
 *
 * Semantics (same as the AutoHotkey v1.1 settings window):
 *   - Editing changes a DRAFT.  The draft is pushed live to every Mouse
 *     Highlight filter / overlay / click-sound source so changes can be seen
 *     immediately in the OBS preview.
 *   - Apply  : commit the draft (it becomes the new baseline) and ask OBS to save.
 *   - Save   : Apply, then close.
 *   - Cancel : restore every source to the baseline it had when the window
 *              opened (or at the last Apply) and close.
 *   - Reset Defaults only changes the draft; nothing is committed until Apply.
 *
 * Thread: UI thread only (the window runs on OBS's UI thread).
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

class SettingsModel {
public:
    static SettingsModel &get();

    /* Load the draft from the first existing source (or defaults) and take
     * baseline snapshots of every target.  Call when the window opens. */
    void begin();
    void end();

    /* Typed draft access. The right dataset (engine / click sound) is chosen by key. */
    bool        getBool(const char *key) const;
    int64_t     getInt(const char *key) const;
    double      getDouble(const char *key) const;
    std::string getString(const char *key) const;
    void setBool(const char *key, bool v);
    void setInt(const char *key, int64_t v);
    void setDouble(const char *key, double v);
    void setString(const char *key, const std::string &v);

    /* Push the draft to every target (live preview). */
    void applyLive();
    /* Make the draft the new baseline and ask OBS to save. */
    void commit();
    /* Restore every target to the baseline and reload the draft from it. */
    void revert();
    /* Draft := factory defaults (call applyLive() afterwards to preview). */
    void resetDefaults();
    bool applyPreset(const std::string &presetName);
    bool dirty() const { return _dirty; }

    /* Targets */
    int highlightCount() const;
    int soundCount() const;
    std::vector<std::string> displayCaptureNames() const;
    bool hasFilter(const std::string &captureName) const;
    bool addFilter(const std::string &captureName);
    bool removeFilter(const std::string &captureName);
    bool addSoundSourceToCurrentScene();

    bool exportToFile(const std::string &utf8Path) const;
    bool importFromFile(const std::string &utf8Path);

private:
    struct Snapshot {
        obs_weak_source_t *weak = nullptr;
        obs_data_t        *data = nullptr;
        bool               sound = false;
    };

    SettingsModel() = default;
    obs_data_t *datasetFor(const char *key) const;
    void loadDraftFrom(obs_data_t *engineSrc, obs_data_t *soundSrc);
    void clearSnapshots();

    obs_data_t *_engDraft = nullptr, *_sndDraft = nullptr;
    obs_data_t *_engDefaults = nullptr, *_sndDefaults = nullptr;
    std::set<std::string> _engKeys, _sndKeys;
    std::vector<Snapshot> _snaps;
    bool _dirty = false;
    bool _active = false;
};
