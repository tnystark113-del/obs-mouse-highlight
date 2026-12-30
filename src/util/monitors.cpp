/*
 * src/util/monitors.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>
#include "monitors.h"

namespace {

std::mutex             s_mtx;
std::vector<MhMonitor> s_list;

std::string wideToUtf8(const wchar_t *w) {
    if (!w || !*w)
        return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1)
        return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(static_cast<size_t>(n - 1));
    return s;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

BOOL CALLBACK enumProc(HMONITOR hMon, HDC, LPRECT, LPARAM lp) {
    auto *out = reinterpret_cast<std::vector<MhMonitor> *>(lp);
    MONITORINFOEXW mi;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, reinterpret_cast<MONITORINFO *>(&mi)))
        return TRUE;

    MhMonitor m;
    m.left    = mi.rcMonitor.left;
    m.top     = mi.rcMonitor.top;
    m.right   = mi.rcMonitor.right;
    m.bottom  = mi.rcMonitor.bottom;
    m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    m.deviceName = wideToUtf8(mi.szDevice);

    /* The monitor interface path ("\\?\DISPLAY#...#{guid}") is what OBS stores
     * in the Display Capture "monitor_id" setting. */
    DISPLAY_DEVICEW dd;
    for (DWORD j = 0;; ++j) {
        ZeroMemory(&dd, sizeof(dd));
        dd.cb = sizeof(dd);
        if (!EnumDisplayDevicesW(mi.szDevice, j, &dd, EDD_GET_DEVICE_INTERFACE_NAME))
            break;
        if (dd.StateFlags & DISPLAY_DEVICE_ACTIVE) {
            m.deviceId = lower(wideToUtf8(dd.DeviceID));
            break;
        }
    }
    out->push_back(std::move(m));
    return TRUE;
}

} // namespace

namespace Monitors {

void refresh() {
    std::vector<MhMonitor> fresh;
    EnumDisplayMonitors(nullptr, nullptr, enumProc, reinterpret_cast<LPARAM>(&fresh));

    /* Primary first, then left-to-right, top-to-bottom: stable numbering. */
    std::stable_sort(fresh.begin(), fresh.end(), [](const MhMonitor &a, const MhMonitor &b) {
        if (a.primary != b.primary) return a.primary;
        if (a.left != b.left) return a.left < b.left;
        return a.top < b.top;
    });

    int idx = 1;
    for (auto &m : fresh) {
        m.index = idx++;
        char buf[160];
        std::snprintf(buf, sizeof(buf), "Monitor %d (%dx%d)%s", m.index, m.width(), m.height(),
                      m.primary ? " [primary]" : "");
        m.name = buf;
    }

    std::lock_guard<std::mutex> lk(s_mtx);
    s_list = std::move(fresh);
}

std::vector<MhMonitor> all() {
    {
        std::lock_guard<std::mutex> lk(s_mtx);
        if (!s_list.empty())
            return s_list;
    }
    refresh();
    std::lock_guard<std::mutex> lk(s_mtx);
    return s_list;
}

bool byIndex(int index1, MhMonitor &out) {
    for (const auto &m : all()) {
        if (m.index == index1) { out = m; return true; }
    }
    return false;
}

bool byDeviceId(const char *monitorId, MhMonitor &out) {
    if (!monitorId || !*monitorId)
        return false;
    const std::string want = lower(monitorId);
    for (const auto &m : all()) {
        if ((!m.deviceId.empty() && m.deviceId == want) || lower(m.deviceName) == want) {
            out = m;
            return true;
        }
    }
    return false;
}

bool atPoint(int32_t x, int32_t y, MhMonitor &out) {
    const auto list = all();
    for (const auto &m : list) {
        if (x >= m.left && x < m.right && y >= m.top && y < m.bottom) {
            out = m;
            return true;
        }
    }
    if (!list.empty()) { /* off-screen: nearest is primary (index 1) */
        out = list.front();
        return true;
    }
    return false;
}

bool bestForSource(uint32_t srcW, uint32_t srcH, int32_t cx, int32_t cy, MhMonitor &out) {
    const auto list = all();
    std::vector<const MhMonitor *> same;
    for (const auto &m : list) {
        if (static_cast<uint32_t>(m.width()) == srcW && static_cast<uint32_t>(m.height()) == srcH)
            same.push_back(&m);
    }
    if (same.size() == 1) { out = *same[0]; return true; }
    if (same.size() > 1) {
        for (const auto *m : same) {
            if (cx >= m->left && cx < m->right && cy >= m->top && cy < m->bottom) {
                out = *m;
                return true;
            }
        }
        out = *same[0];
        return true;
    }
    return atPoint(cx, cy, out);
}

} // namespace Monitors
