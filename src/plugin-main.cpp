/*
 * src/plugin-main.cpp
 * Module entry point for the OBS Mouse Highlight plugin.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <obs-module.h>
#include <util/base.h>

#include "actions/frontend_init.h"
#include "audio/click_sound_source.h"
#include "desktop/desktop_overlay.h"
#include "filter/highlight_filter.h"
#include "input/input_service.h"
#include "overlay/overlay_source.h"

#ifndef PLUGIN_VERSION
#define PLUGIN_VERSION "0.0.0"
#endif

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-mouse-highlight", "en-US")

MODULE_EXPORT const char *obs_module_description(void) { return obs_module_text("Description"); }
MODULE_EXPORT const char *obs_module_name(void) { return "Mouse Highlight"; }

bool obs_module_load(void) {
    mh_register_filter();
    mh_register_overlay();
    mh_register_click_sound();
    mh_frontend_init();
    blog(LOG_INFO, "[mouse-highlight] loaded (version %s)", PLUGIN_VERSION);
    return true;
}

void obs_module_unload(void) {
    mh_frontend_shutdown();
    DesktopOverlay::shutdown();
    InputService::shutdown();
    blog(LOG_INFO, "[mouse-highlight] unloaded");
}
