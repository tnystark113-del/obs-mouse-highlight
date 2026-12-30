/*
 * src/actions/frontend_init.cpp
 *
 * Registers the global OBS hotkeys, persists their bindings, and creates the
 * dock once OBS has finished loading.
 *
 * OBS does NOT persist bindings of hotkeys registered by plugins on its own:
 * we save/load them with obs_hotkey_save()/obs_hotkey_load() in the scene
 * collection save callback.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/base.h>

#include <cstdint>
#include <cstdio>

#include "actions.h"
#include "frontend_init.h"
#include "../ui/settings_window.h"

namespace {

struct HotkeyDef {
    const char *id;       /* stable name + locale suffix "Hk.<id>" */
    obs_hotkey_id handle;
};

enum HkIndex {
    HK_PAUSE_ALL, HK_SPOTLIGHT, HK_RIPPLE, HK_OSD,
    HK_ANNOT_TOGGLE, HK_ANNOT_UNDO, HK_ANNOT_REDO, HK_ANNOT_CLEAR, HK_ANNOT_SAVE,
    HK_COUNT
};

HotkeyDef s_hk[HK_COUNT] = {
    {"PauseAll", OBS_INVALID_HOTKEY_ID},     {"ToggleSpotlight", OBS_INVALID_HOTKEY_ID},
    {"ToggleRipple", OBS_INVALID_HOTKEY_ID}, {"ToggleOsd", OBS_INVALID_HOTKEY_ID},
    {"AnnotToggle", OBS_INVALID_HOTKEY_ID},  {"AnnotUndo", OBS_INVALID_HOTKEY_ID},
    {"AnnotRedo", OBS_INVALID_HOTKEY_ID},    {"AnnotClear", OBS_INVALID_HOTKEY_ID},
    {"AnnotSave", OBS_INVALID_HOTKEY_ID},
};

bool s_initialised = false;

void onHotkey(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed) {
    if (!pressed)
        return;
    switch (static_cast<int>(reinterpret_cast<intptr_t>(data))) {
    case HK_PAUSE_ALL:     Actions::toggleBoolEverywhere("master_enabled"); break;
    case HK_SPOTLIGHT:     Actions::toggleBoolEverywhere("spotlight_enabled"); break;
    case HK_RIPPLE:        Actions::toggleBoolEverywhere("ripple_enabled"); break;
    case HK_OSD:           Actions::toggleBoolEverywhere("osd_enabled"); break;
    case HK_ANNOT_TOGGLE:  Actions::annotationToggle(); break;
    case HK_ANNOT_UNDO:    Actions::annotationUndo(); break;
    case HK_ANNOT_REDO:    Actions::annotationRedo(); break;
    case HK_ANNOT_CLEAR:   Actions::annotationClear(); break;
    case HK_ANNOT_SAVE:    Actions::annotationSaveAll(); break;
    default: break;
    }
}

void saveLoadCb(obs_data_t *saveData, bool saving, void *) {
    for (int i = 0; i < HK_COUNT; ++i) {
        if (s_hk[i].handle == OBS_INVALID_HOTKEY_ID)
            continue;
        char key[96];
        std::snprintf(key, sizeof(key), "mouse_highlight_hotkey_%s", s_hk[i].id);
        if (saving) {
            obs_data_array_t *arr = obs_hotkey_save(s_hk[i].handle);
            obs_data_set_array(saveData, key, arr);
            obs_data_array_release(arr);
        } else {
            obs_data_array_t *arr = obs_data_get_array(saveData, key);
            if (arr) {
                obs_hotkey_load(s_hk[i].handle, arr);
                obs_data_array_release(arr);
            }
        }
    }
}

void toolsMenuCb(void *) { SettingsWindow::show(); }

void eventCb(enum obs_frontend_event event, void *) {
#ifdef MH_WITH_QT
    if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
        mh_dock_init();
    else if (event == OBS_FRONTEND_EVENT_EXIT)
        mh_dock_shutdown();
#else
    (void)event;
#endif
}

} // namespace

void mh_frontend_init(void) {
    if (s_initialised)
        return;
    s_initialised = true;

    for (int i = 0; i < HK_COUNT; ++i) {
        char name[96], descKey[96];
        std::snprintf(name, sizeof(name), "mouse_highlight.%s", s_hk[i].id);
        std::snprintf(descKey, sizeof(descKey), "Hk.%s", s_hk[i].id);
        s_hk[i].handle = obs_hotkey_register_frontend(name, obs_module_text(descKey), onHotkey,
                                                      reinterpret_cast<void *>(static_cast<intptr_t>(i)));
    }
    obs_frontend_add_save_callback(saveLoadCb, nullptr);
    obs_frontend_add_event_callback(eventCb, nullptr);
    /* Tools > "Mouse Highlight Settings..." opens the separate settings window. */
    obs_frontend_add_tools_menu_item(obs_module_text("ToolsMenu"), toolsMenuCb, nullptr);
}

void mh_frontend_shutdown(void) {
    if (!s_initialised)
        return;
    s_initialised = false;
    SettingsWindow::close();
    obs_frontend_remove_event_callback(eventCb, nullptr);
    obs_frontend_remove_save_callback(saveLoadCb, nullptr);
    for (int i = 0; i < HK_COUNT; ++i) {
        if (s_hk[i].handle != OBS_INVALID_HOTKEY_ID)
            obs_hotkey_unregister(s_hk[i].handle);
        s_hk[i].handle = OBS_INVALID_HOTKEY_ID;
    }
}
