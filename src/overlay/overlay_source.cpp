/*
 * src/overlay/overlay_source.cpp
 * Same engine as the filter - no struct casting, no duplicated logic.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <obs-module.h>
#include "overlay_source.h"
#include "../engine/highlight_engine.h"

namespace {

HighlightEngine *E(void *d) { return static_cast<HighlightEngine *>(d); }

const char *getName(void *) { return obs_module_text("OverlayName"); }

void *create(obs_data_t *settings, obs_source_t *source) {
    auto *e = new HighlightEngine(source, HighlightEngine::Kind::Overlay);
    e->update(settings);
    return e;
}

void destroy(void *data) { delete E(data); }
void update(void *data, obs_data_t *settings) { E(data)->update(settings); }
void getDefaults(obs_data_t *settings) { HighlightEngine::getDefaults(settings); }

obs_properties_t *getProperties(void *data) { return HighlightEngine::buildProperties(HighlightEngine::Kind::Overlay, E(data)); }

uint32_t getWidth(void *data) { uint32_t w, h; E(data)->overlaySize(w, h); return w; }
uint32_t getHeight(void *data) { uint32_t w, h; E(data)->overlaySize(w, h); return h; }

void videoTick(void *data, float seconds) {
    HighlightEngine *e = E(data);
    uint32_t w, h;
    e->overlaySize(w, h);
    e->tick(seconds, w, h, nullptr);
}

void videoRender(void *data, gs_effect_t *) {
    HighlightEngine *e = E(data);
    uint32_t w, h;
    e->overlaySize(w, h);
    if (!e->effectReady())
        return;
    if (e->masterEnabled())
        e->drawOverlay(w, h);
    e->renderAnnotation(w, h);
}

} // namespace

extern "C" void mh_register_overlay(void) {
    struct obs_source_info info = {};
    info.id = "mouse_highlight_overlay";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    info.get_name = getName;
    info.create = create;
    info.destroy = destroy;
    info.update = update;
    info.get_defaults = getDefaults;
    info.get_properties = getProperties;
    info.get_width = getWidth;
    info.get_height = getHeight;
    info.video_tick = videoTick;
    info.video_render = videoRender;
    obs_register_source(&info);
}
