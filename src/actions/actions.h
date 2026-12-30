/*
 * src/actions/actions.h
 * Cross-instance actions used by hotkeys, the dock and the property buttons.
 * No Qt dependency: this file is part of every build flavour.
 *
 * NOTE: filters are NOT returned by obs_enum_sources(); they must be reached
 * through obs_source_enum_filters() on every source and scene.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>
#include <functional>
#include <string>

class HighlightEngine;

namespace Actions {

/* Calls fn for every "Mouse Highlight" filter and overlay source in OBS. */
void forEachHighlightSource(const std::function<void(obs_source_t *)> &fn);

/* Bool setting helpers: change the setting on every highlight source. */
void setBoolEverywhere(const char *key, bool value);
bool toggleBoolEverywhere(const char *key); /* returns the new value */
bool readBool(const char *key, bool fallback);

void applyPresetEverywhere(const std::string &presetName);

/* Annotation (all engines). */
void annotationToggle();
void annotationUndo();
void annotationRedo();
void annotationClear();
void annotationSaveAll();
bool annotationAnyActive();
void annotationSetTool(const char *toolId);

/* Save one engine's annotated frame as PNG into Pictures\OBS Mouse Highlight. */
bool saveAnnotationPng(HighlightEngine *engine);

} // namespace Actions
