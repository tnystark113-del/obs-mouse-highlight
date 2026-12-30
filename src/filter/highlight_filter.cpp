/*
 * src/filter/highlight_filter.cpp
 * Thin OBS glue: every piece of logic lives in HighlightEngine.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <obs-module.h>
#include "highlight_filter.h"
#include "../engine/highlight_engine.h"

namespace {

HighlightEngine *E(void *d) { return static_cast<HighlightEngine *>(d); }

const char *getName(void *) { return obs_module_text("FilterName"); }

void *create(obs_data_t *settings, obs_source_t *source) {
    auto *e = new HighlightEngine(source, HighlightEngine::Kind::Filter);
    e->update(settings);
    return e;
}

void destroy(void *data) { delete E(data); }

void update(void *data, obs_data_t *settings) { E(data)->update(settings); }

void getDefaults(obs_data_t *settings) { HighlightEngine::getDefaults(settings); }

obs_properties_t *getProperties(void *data) { return HighlightEngine::buildProperties(HighlightEngine::Kind::Filter, E(data)); }

uint32_t getWidth(void *data) {
    obs_source_t *t = obs_filter_get_target(E(data)->self());
    return t ? obs_source_get_base_width(t) : 0;
}

uint32_t getHeight(void *data) {
    obs_source_t *t = obs_filter_get_target(E(data)->self());
    return t ? obs_source_get_base_height(t) : 0;
}

void videoTick(void *data, float seconds) {
    HighlightEngine *e = E(data);
    obs_source_t *target = obs_filter_get_target(e->self());
    const uint32_t w = target ? obs_source_get_base_width(target) : 0;
    const uint32_t h = target ? obs_source_get_base_height(target) : 0;
    e->tick(seconds, w, h, obs_filter_get_parent(e->self()));
}

void videoRender(void *data, gs_effect_t *) {
    HighlightEngine *e = E(data);
    obs_source_t *self = e->self();
    obs_source_t *target = obs_filter_get_target(self);
    if (!target) {
        obs_source_skip_video_filter(self);
        return;
    }
    const uint32_t w = obs_source_get_base_width(target);
    const uint32_t h = obs_source_get_base_height(target);

    if (!w || !h || !e->effectReady() || !e->masterEnabled()) {
        obs_source_skip_video_filter(self);
        if (w && h)
            e->renderAnnotation(w, h);
        return;
    }

    if (!obs_source_process_filter_begin(self, GS_RGBA, OBS_NO_DIRECT_RENDERING))
        return; /* libobs already skipped the filter */

    e->applyUniforms(w, h);
    obs_source_process_filter_end(self, e->effect(), w, h);
    e->renderAnnotation(w, h);
}

} // namespace

extern "C" void mh_register_filter(void) {
    struct obs_source_info info = {};
    info.id = "mouse_highlight_filter";
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_VIDEO;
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
