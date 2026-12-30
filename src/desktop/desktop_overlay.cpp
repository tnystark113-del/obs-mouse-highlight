/*
 * src/desktop/desktop_overlay.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>

#include <util/base.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

#include "desktop_overlay.h"
#include "desktop_renderer.h"
#include "../engine/highlight_engine.h"

namespace DesktopOverlay {

namespace {

const wchar_t *CLS_FX  = L"MouseHighlightDesktopFx";
const wchar_t *CLS_DIM = L"MouseHighlightDesktopDim";
constexpr DWORD WDA_EXCLUDE = 0x00000011;      /* WDA_EXCLUDEFROMCAPTURE (Windows 10 2004+) */

std::mutex        s_ctl;                        /* serialises start / stop */
std::thread       s_thread;
std::atomic<bool> s_quit{false};
std::atomic<bool> s_running{false};

std::mutex        s_dataMtx;                    /* pending settings hand-over */
obs_data_t       *s_pending = nullptr;

LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST)
        return HTTRANSPARENT;                   /* belt and braces: never take a click */
    if (m == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

HWND makeWindow(const wchar_t *cls) {
    HWND h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                             cls, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!h)
        return nullptr;
    /* Hide it from OBS Display Capture so the effects are not recorded twice. */
    typedef BOOL(WINAPI * SetAffinityFn)(HWND, DWORD);
    SetAffinityFn fn = nullptr;
    if (HMODULE u = GetModuleHandleW(L"user32.dll"))
        fn = reinterpret_cast<SetAffinityFn>(reinterpret_cast<void *>(GetProcAddress(u, "SetWindowDisplayAffinity")));
    if (!fn || !fn(h, WDA_EXCLUDE))
        blog(LOG_WARNING, "[mouse-highlight] desktop overlay: cannot hide the overlay from screen capture "
                          "(needs Windows 10 2004 or newer); effects may appear twice in the video");
    return h;
}

struct Windows {
    HWND fx = nullptr, dim = nullptr;
    HDC memDC = nullptr;
    HBITMAP dib = nullptr, oldBmp = nullptr;
    void *bits = nullptr;
    int dibW = 0, dibH = 0;
    bool fxShown = false, dimShown = false;
    std::array<float, 16> lastSpot{};
    int lastDimKey[6] = {0, 0, 0, 0, 0, 0};
    DesktopRenderer::Rect lastRect;
    ULONGLONG lastTopmost = 0;

    bool create() {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.hInstance = inst;
        wc.lpfnWndProc = wndProc;
        wc.hCursor = nullptr;
        wc.lpszClassName = CLS_FX;
        RegisterClassExW(&wc);
        wc.lpszClassName = CLS_DIM;
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        RegisterClassExW(&wc);
        fx = makeWindow(CLS_FX);
        dim = makeWindow(CLS_DIM);
        HDC sdc = GetDC(nullptr);
        memDC = CreateCompatibleDC(sdc);
        ReleaseDC(nullptr, sdc);
        return fx && dim && memDC;
    }

    void destroy() {
        if (memDC && oldBmp) SelectObject(memDC, oldBmp);
        if (dib) DeleteObject(dib);
        if (memDC) DeleteDC(memDC);
        if (fx) DestroyWindow(fx);
        if (dim) DestroyWindow(dim);
        UnregisterClassW(CLS_FX, GetModuleHandleW(nullptr));
        UnregisterClassW(CLS_DIM, GetModuleHandleW(nullptr));
        fx = dim = nullptr; memDC = nullptr; dib = nullptr; bits = nullptr;
    }

    bool ensureDib(int w, int h) {
        if (dib && w <= dibW && h <= dibH)
            return true;
        if (dib) { SelectObject(memDC, oldBmp); DeleteObject(dib); dib = nullptr; }
        BITMAPINFO bi;
        ZeroMemory(&bi, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;             /* top-down */
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        dib = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib) { dibW = dibH = 0; return false; }
        oldBmp = static_cast<HBITMAP>(SelectObject(memDC, dib));
        dibW = w;
        dibH = h;
        return true;
    }

    static std::array<float, 16> spotKey(const DesktopVisual &v) {
        const DVSpot &s = v.spot;
        return {s.visible ? 1.0f : 0.0f, static_cast<float>(s.mode), s.x, s.y, s.diameter, s.ringWidth, s.opacity,
                s.r, s.g, s.b, s.glow ? 1.0f : 0.0f, s.glowWidth, s.gr, s.gg, s.gb, 0.0f};
    }

    void updateFx(const DesktopVisual &v) {
        const DesktopRenderer::Rect b = DesktopRenderer::bounds(v);
        if (b.empty()) {
            if (fxShown) { ShowWindow(fx, SW_HIDE); fxShown = false; }
            lastSpot = spotKey(v);
            return;
        }
        const bool animating = !v.ripples.empty() || v.osd.visible;
        const auto key = spotKey(v);
        const bool moved = key != lastSpot || b.l != lastRect.l || b.t != lastRect.t || b.r != lastRect.r || b.b != lastRect.b;
        if (!animating && !moved && fxShown)
            return;                              /* nothing changed: leave the window alone */
        lastSpot = key;
        lastRect = b;

        /* Quantise the size so the DIB is re-created rarely while ripples grow. */
        const int W = ((b.r - b.l) + 63) & ~63, H = ((b.b - b.t) + 63) & ~63;
        if (!ensureDib(W, H))
            return;
        if (!DesktopRenderer::draw(static_cast<uint8_t *>(bits), dibW, dibH, b.l, b.t, v))
            return;
        POINT pt = {v.vx + b.l, v.vy + b.t};
        SIZE sz = {W, H};                        /* only the part we need (the DIB may be larger) */
        POINT src = {0, 0};
        BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(fx, nullptr, &pt, &sz, memDC, &src, 0, &bf, ULW_ALPHA);
        if (!fxShown) { ShowWindow(fx, SW_SHOWNOACTIVATE); fxShown = true; }
    }

    void updateDim(const DesktopVisual &v) {
        const DVSpot &s = v.spot;
        if (!(s.visible && s.mode == 3)) {
            if (dimShown) { ShowWindow(dim, SW_HIDE); dimShown = false; std::memset(lastDimKey, 0, sizeof(lastDimKey)); }
            return;
        }
        const int x = v.vx + v.curL, y = v.vy + v.curT, w = v.curR - v.curL, h = v.curB - v.curT;
        if (w <= 0 || h <= 0)
            return;
        const int cx = static_cast<int>(std::lround(s.x)) - v.curL, cy = static_cast<int>(std::lround(s.y)) - v.curT;
        const int R = static_cast<int>(std::lround(s.diameter * 0.5f));
        const int alpha = static_cast<int>(std::lround(std::max(0.0f, std::min(1.0f, s.dimOpacity)) * 255.0f));
        const int key[6] = {x * 31 + y, w * 31 + h, cx, cy, R, alpha};
        if (dimShown && std::memcmp(key, lastDimKey, sizeof(key)) == 0)
            return;
        std::memcpy(lastDimKey, key, sizeof(key));

        SetWindowPos(dim, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
        SetLayeredWindowAttributes(dim, 0, static_cast<BYTE>(alpha), LWA_ALPHA);
        /* the hole: the dim window minus a circle around the cursor */
        HRGN full = CreateRectRgn(0, 0, w, h);
        HRGN hole = CreateEllipticRgn(cx - R, cy - R, cx + R, cy + R);
        CombineRgn(full, full, hole, RGN_DIFF);
        DeleteObject(hole);
        SetWindowRgn(dim, full, TRUE);           /* the system owns `full` now */
        if (!dimShown) { ShowWindow(dim, SW_SHOWNOACTIVATE); dimShown = true; }
    }

    void update(const DesktopVisual &v) {
        if (v.vw <= 0 || v.vh <= 0)
            return;
        updateDim(v);
        updateFx(v);
        const ULONGLONG now = GetTickCount64();
        if (now - lastTopmost > 3000) {          /* stay above other topmost windows */
            lastTopmost = now;
            if (dimShown) SetWindowPos(dim, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            if (fxShown)  SetWindowPos(fx, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
};

void threadMain() {
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) {
        blog(LOG_ERROR, "[mouse-highlight] desktop overlay: GDI+ startup failed");
        return;
    }
    {
        Windows win;
        if (!win.create())
            blog(LOG_ERROR, "[mouse-highlight] desktop overlay: could not create the overlay windows");
        else
            blog(LOG_INFO, "[mouse-highlight] desktop overlay started");

        HighlightEngine eng(nullptr, HighlightEngine::Kind::Desktop);
        LARGE_INTEGER freq, last;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&last);

        while (!s_quit.load()) {
            obs_data_t *pend = nullptr;
            {
                std::lock_guard<std::mutex> lk(s_dataMtx);
                pend = s_pending;
                s_pending = nullptr;
            }
            if (pend) {
                eng.update(pend);
                obs_data_release(pend);
            }

            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }

            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            const float dt = static_cast<float>(static_cast<double>(now.QuadPart - last.QuadPart) / static_cast<double>(freq.QuadPart));
            last = now;

            const uint32_t vw = static_cast<uint32_t>(std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN)));
            const uint32_t vh = static_cast<uint32_t>(std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN)));
            eng.tick(dt, vw, vh, nullptr);

            DesktopVisual v;
            eng.snapshotDesktop(v);
            if (win.fx)
                win.update(v);

            MsgWaitForMultipleObjects(0, nullptr, FALSE, 8, QS_ALLINPUT);
        }
        win.destroy();
        blog(LOG_INFO, "[mouse-highlight] desktop overlay stopped");
    } /* engine and windows are destroyed before GDI+ shuts down */
    Gdiplus::GdiplusShutdown(token);
}

bool anyoneWantsIt() {
    bool any = false;
    HighlightEngine::forEach([&](HighlightEngine &e) { if (!e.isDesktop() && e.desktopFlag()) any = true; });
    return any;
}

/* caller holds s_ctl */
void startLocked() {
    if (s_running.load())
        return;
    s_quit.store(false);
    s_running.store(true);
    s_thread = std::thread(threadMain);
}

/* caller holds s_ctl (never s_dataMtx: the thread takes that one) */
void stopLocked() {
    if (!s_running.load())
        return;
    s_quit.store(true);
    if (s_thread.joinable())
        s_thread.join();
    s_running.store(false);
    std::lock_guard<std::mutex> lk(s_dataMtx);
    if (s_pending) { obs_data_release(s_pending); s_pending = nullptr; }
}

} // namespace

void onSettings(obs_data_t *settings, bool wantDesktop) {
    std::lock_guard<std::mutex> ctl(s_ctl);
    if (wantDesktop) {
        /* Mirror this source's settings (defaults first: the copy has no defaults of its own). */
        obs_data_t *copy = obs_data_create();
        HighlightEngine::getDefaults(copy);
        obs_data_apply(copy, settings);
        {
            std::lock_guard<std::mutex> lk(s_dataMtx);
            if (s_pending) obs_data_release(s_pending);
            s_pending = copy;
        }
        startLocked();
    } else if (!anyoneWantsIt()) {
        stopLocked();
    }
}

void onEngineRemoved() {
    std::lock_guard<std::mutex> ctl(s_ctl);
    if (!anyoneWantsIt())
        stopLocked();
}

void shutdown() {
    std::lock_guard<std::mutex> ctl(s_ctl);
    stopLocked();
}

bool isRunning() { return s_running.load(); }

} // namespace DesktopOverlay
