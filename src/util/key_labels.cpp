/*
 * src/util/key_labels.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cctype>
#include <cstdio>

#include "key_labels.h"
#include "../input/ring_buffer.h"   /* MH_MOD_* */

namespace KeyLabels {

bool isModifierVk(uint8_t vk) {
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN:
        return true;
    default:
        return false;
    }
}

std::string keyName(uint8_t vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
    switch (vk) {
    case VK_RETURN: return "Enter";
    case VK_ESCAPE: return "Esc";
    case VK_TAB: return "Tab";
    case VK_SPACE: return "Space";
    case VK_BACK: return "Backspace";
    case VK_DELETE: return "Delete";
    case VK_INSERT: return "Insert";
    case VK_HOME: return "Home";
    case VK_END: return "End";
    case VK_PRIOR: return "Page Up";
    case VK_NEXT: return "Page Down";
    case VK_LEFT: return "\xE2\x86\x90";   /* left arrow */
    case VK_UP: return "\xE2\x86\x91";
    case VK_RIGHT: return "\xE2\x86\x92";
    case VK_DOWN: return "\xE2\x86\x93";
    case VK_SNAPSHOT: return "Print Screen";
    case VK_PAUSE: return "Pause";
    case VK_CAPITAL: return "Caps Lock";
    case VK_NUMLOCK: return "Num Lock";
    case VK_SCROLL: return "Scroll Lock";
    case VK_APPS: return "Context Menu";
    case VK_MULTIPLY: return "Num *";
    case VK_ADD: return "Num +";
    case VK_SUBTRACT: return "Num -";
    case VK_DIVIDE: return "Num /";
    case VK_DECIMAL: return "Num .";
    case VK_VOLUME_MUTE: return "Volume Mute";
    case VK_VOLUME_DOWN: return "Volume Down";
    case VK_VOLUME_UP: return "Volume Up";
    case VK_MEDIA_NEXT_TRACK: return "Next Track";
    case VK_MEDIA_PREV_TRACK: return "Previous Track";
    case VK_MEDIA_PLAY_PAUSE: return "Play/Pause";
    case VK_MEDIA_STOP: return "Stop";
    default: break;
    }
    UINT ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR);
    if (ch != 0 && !(ch & 0x80000000u) && ch < 0x10000) {
        wchar_t w[2] = {static_cast<wchar_t>(ch), 0};
        char u8[8] = {0};
        if (WideCharToMultiByte(CP_UTF8, 0, w, -1, u8, sizeof(u8), nullptr, nullptr) > 0)
            return u8;
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "Key %u", static_cast<unsigned>(vk));
    return buf;
}

std::string modPrefix(uint16_t mods) {
    std::string s;
    if (mods & MH_MOD_CTRL)  s += "Ctrl + ";
    if (mods & MH_MOD_SHIFT) s += "Shift + ";
    if (mods & MH_MOD_ALT)   s += "Alt + ";
    if (mods & MH_MOD_WIN)   s += "Win + ";
    return s;
}

std::string combo(uint8_t vk, uint16_t mods) {
    /* The Copilot key on new keyboards is sent by Windows as Shift + Win + F23.
     * Remapped to Right Ctrl it arrives as a normal Ctrl (-> "Ctrl + X"); remapped
     * to the Context key it arrives as VK_APPS (-> "Context Menu").  Neither needs
     * special handling. */
    if (vk == VK_F23 && (mods & MH_MOD_WIN) && (mods & MH_MOD_SHIFT) && !(mods & (MH_MOD_CTRL | MH_MOD_ALT)))
        return "Copilot Key";
    return modPrefix(mods) + keyName(vk);
}

std::string mouseCombo(int button, uint16_t mods) {
    const char *b = button == 0 ? "Left Click" : (button == 1 ? "Right Click" : "Middle Click");
    return modPrefix(mods) + b;
}

std::string normaliseCombo(const std::string &s) {
    std::string r;
    for (unsigned char ch : s)
        if (!std::isspace(ch))
            r.push_back(static_cast<char>(std::tolower(ch)));
    return r;
}

} // namespace KeyLabels
