/*
 * src/audio/click_sound_source.h
 * "Mouse Click Sound" audio source: plays a click for every mouse button press.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#ifdef __cplusplus
extern "C" {
#endif

void mh_register_click_sound(void);

#ifdef __cplusplus
}

#include <obs.h>

namespace ClickSoundApi {

/* Fill `settings` with this source's default values (used by the settings window). */
void defaults(obs_data_t *settings);

/* Play the click on every Mouse Click Sound source (settings-window preview).
 * button: 0 = left, 1 = right, 2 = middle. Thread-safe. */
void previewAll(int button);

} // namespace ClickSoundApi
#endif
