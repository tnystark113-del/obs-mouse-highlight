/*
 * src/util/monitors.h
 * Monitor enumeration (physical pixels, virtual-desktop coordinates).
 * All functions are thread-safe and hand out COPIES, never pointers.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct MhMonitor {
    int32_t     left   = 0;
    int32_t     top    = 0;
    int32_t     right  = 0;
    int32_t     bottom = 0;
    int         index  = 0;        /* 1-based, as shown in the Monitor list */
    bool        primary = false;
    std::string name;              /* "Monitor 1 (2560x1440) [primary]" */
    std::string deviceName;        /* GDI name, e.g. \\.\DISPLAY1 (UTF-8) */
    std::string deviceId;          /* monitor interface path, lower-case (UTF-8) */

    int32_t width()  const { return right - left; }
    int32_t height() const { return bottom - top; }
};

namespace Monitors {

/* Re-enumerate monitors. Safe to call from any thread, any time. */
void refresh();

std::vector<MhMonitor> all();

/* index1 is 1-based. */
bool byIndex(int index1, MhMonitor &out);

/* Match OBS Display Capture's "monitor_id" setting (device interface path or
 * GDI device name, compared case-insensitively). */
bool byDeviceId(const char *monitorId, MhMonitor &out);

bool atPoint(int32_t x, int32_t y, MhMonitor &out);

/* Heuristic for "Auto": prefer a monitor whose resolution equals the source
 * size; if several match, take the one under (cx, cy); otherwise the monitor
 * under the cursor. */
bool bestForSource(uint32_t srcW, uint32_t srcH, int32_t cx, int32_t cy, MhMonitor &out);

} // namespace Monitors
