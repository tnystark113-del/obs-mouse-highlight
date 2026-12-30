/*
 * src/util/key_labels.h
 * The ONE place that turns a key / modifier state into the text the keystroke
 * display shows ("Ctrl + Shift + P").  The settings window's shortcut recorder
 * uses the same functions, so recorded shortcuts always match what appears on
 * screen exactly.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <cstdint>
#include <string>

namespace KeyLabels {

bool        isModifierVk(uint8_t vk);              /* Shift / Ctrl / Alt / Win keys */
std::string keyName(uint8_t vk);                   /* "P", "F5", "Enter", arrows ... */
std::string modPrefix(uint16_t mods);              /* "Ctrl + Shift + " (MH_MOD_* flags) */
std::string combo(uint8_t vk, uint16_t mods);      /* what the keystroke display shows */
std::string mouseCombo(int button, uint16_t mods); /* 0 left / 1 right / 2 middle -> "Ctrl + Left Click" */

/* "Ctrl + Z" -> "ctrl+z": exact-match key for comparing shortcuts. */
std::string normaliseCombo(const std::string &s);

} // namespace KeyLabels
