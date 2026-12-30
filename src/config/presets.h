/*
 * src/config/presets.h
 * Built-in presets.  A preset only overwrites the keys it lists.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>
#include <string>
#include <vector>

namespace Presets {

/* Stable ids: "Presentation", "Tutorial", "Minimal", "HighContrast". */
const std::vector<std::string> &names();

/* Writes the preset's values into `settings`. Returns false for unknown names. */
bool apply(const char *name, obs_data_t *settings);

} // namespace Presets
