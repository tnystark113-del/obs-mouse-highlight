/*
 * src/input/input_service.cpp
 * Global input service implementation (see header for the threading model).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <util/base.h>

#include <mutex>
#include "input_service.h"

namespace {

constexpr int MH_MAX_SUBS = 16;

/* Static pool: no allocation ever happens on the hook thread, and slots are
 * never freed, so the hook thread can never touch freed memory. */
InputSubscription s_subs[MH_MAX_SUBS];
bool              s_inUse[MH_MAX_SUBS] = {};
int               s_subCount = 0;
std::mutex        s_mtx;

std::atomic<int>      s_dispatching{0};
std::atomic<bool>     s_swallowLeft{false};
std::atomic<bool>     s_leftDownSwallowed{false};
std::atomic<uint64_t> s_lastBeat{0};
std::atomic<bool>     s_running{false};
/* Diagnostics, logged when the hooks are removed. */
std::atomic<uint32_t> s_seenButtons{0}, s_seenKeys{0}, s_pushed{0}, s_dropped{0};
std::atomic<bool>     s_hookInstalled{false};
/* Keys sent by software (on-screen keyboards, remote tools, test drivers) carry
 * LLKHF_INJECTED and are ignored by default. Set the environment variable
 * OBS_MOUSE_HIGHLIGHT_ACCEPT_INJECTED=1 before starting OBS to show them. */
std::atomic<bool>     s_acceptInjected{false};

HANDLE s_thread   = nullptr;
DWORD  s_threadId = 0;
HANDLE s_ready    = nullptr;
HANDLE s_guard    = nullptr;
HHOOK  s_hMouse   = nullptr;
HHOOK  s_hKeyboard = nullptr;

constexpr uint64_t MH_HEARTBEAT_MAX_AGE_MS = 1500;

inline uint16_t modifiersNow() {
    uint16_t m = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= MH_MOD_CTRL;
    if (GetAsyncKeyState(VK_SHIFT)   & 0x8000) m |= MH_MOD_SHIFT;
    if (GetAsyncKeyState(VK_MENU)    & 0x8000) m |= MH_MOD_ALT;
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) ||
        (GetAsyncKeyState(VK_RWIN) & 0x8000)) m |= MH_MOD_WIN;
    return m;
}

/* Runs on the hook thread: copy the event into every active subscriber. */
void dispatch(const MhEvent &ev, bool isMove) {
    s_dispatching.fetch_add(1);
    for (int i = 0; i < MH_MAX_SUBS; ++i) {
        InputSubscription &sub = s_subs[i];
        if (!sub.active.load())
            continue;
        if (isMove && !sub.wantMoves.load(std::memory_order_relaxed))
            continue;
        if (sub.ring.push(ev)) s_pushed.fetch_add(1, std::memory_order_relaxed);
        else s_dropped.fetch_add(1, std::memory_order_relaxed);
        if (!isMove && sub.wakeEvent)
            SetEvent(static_cast<HANDLE>(sub.wakeEvent));
    }
    s_dispatching.fetch_sub(1);
}

LRESULT CALLBACK mouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        const MSLLHOOKSTRUCT *ms = reinterpret_cast<const MSLLHOOKSTRUCT *>(lp);
        MhEvent ev{};
        ev.x = ms->pt.x;
        ev.y = ms->pt.y;
        bool have = false, isMove = false;
        switch (wp) {
        case WM_MOUSEMOVE:   ev.type = MhEventType::MouseMove;   have = true; isMove = true; break;
        case WM_LBUTTONDOWN: ev.type = MhEventType::LButtonDown; have = true; break;
        case WM_LBUTTONUP:   ev.type = MhEventType::LButtonUp;   have = true; break;
        case WM_RBUTTONDOWN: ev.type = MhEventType::RButtonDown; have = true; break;
        case WM_RBUTTONUP:   ev.type = MhEventType::RButtonUp;   have = true; break;
        case WM_MBUTTONDOWN: ev.type = MhEventType::MButtonDown; have = true; break;
        case WM_MBUTTONUP:   ev.type = MhEventType::MButtonUp;   have = true; break;
        default: break;
        }
        if (have) {
            if (!isMove) s_seenButtons.fetch_add(1, std::memory_order_relaxed);
            if (!isMove) {
                ev.modifiers = modifiersNow();
                ev.ts_ms = GetTickCount64();
            }
            dispatch(ev, isMove);

            /* Annotation mode: swallow the left button so drawing does not
             * click through to the app underneath.  Fail-safes: never swallow
             * injected input, and only while the graphics thread is alive
             * (fresh heartbeat).  An UP is swallowed only if its DOWN was. */
            const bool injected = (ms->flags & LLMHF_INJECTED) != 0;
            if (wp == WM_LBUTTONDOWN) {
                if (s_swallowLeft.load(std::memory_order_relaxed) && !injected &&
                    GetTickCount64() - s_lastBeat.load(std::memory_order_relaxed) <
                        MH_HEARTBEAT_MAX_AGE_MS) {
                    s_leftDownSwallowed.store(true, std::memory_order_relaxed);
                    return 1;
                }
            } else if (wp == WM_LBUTTONUP) {
                if (s_leftDownSwallowed.exchange(false, std::memory_order_relaxed))
                    return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK keyboardProc(int code, WPARAM wp, LPARAM lp) {
    /* WM_SYSKEYDOWN is what Windows sends while Alt is held (Alt+Tab, Alt+F4 ...). */
    if (code == HC_ACTION && (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN)) {
        const KBDLLHOOKSTRUCT *kb = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
        if (!(kb->flags & LLKHF_INJECTED) || s_acceptInjected.load(std::memory_order_relaxed)) {
            s_seenKeys.fetch_add(1, std::memory_order_relaxed);
            MhEvent ev{};
            ev.type = MhEventType::KeyDown;
            ev.vk = static_cast<uint8_t>(kb->vkCode & 0xFF);
            ev.modifiers = modifiersNow();
            ev.ts_ms = GetTickCount64();
            dispatch(ev, false);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

DWORD WINAPI hookThread(LPVOID) {
    MSG msg;
    /* Force creation of this thread's message queue BEFORE we signal ready,
     * so PostThreadMessage(WM_QUIT) can never be lost. */
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&mouseProc), &self);

    s_hMouse    = SetWindowsHookExW(WH_MOUSE_LL, mouseProc, self, 0);
    s_hKeyboard = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardProc, self, 0);
    s_hookInstalled.store(s_hMouse != nullptr && s_hKeyboard != nullptr);
    if (!s_hookInstalled.load())
        blog(LOG_ERROR, "[mouse-highlight] SetWindowsHookEx failed (mouse=%p keyboard=%p err=%lu)",
             (void *)s_hMouse, (void *)s_hKeyboard, GetLastError());

    SetEvent(s_ready);

    if (s_hookInstalled.load()) {
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (s_hMouse)    { UnhookWindowsHookEx(s_hMouse);    s_hMouse = nullptr; }
    if (s_hKeyboard) { UnhookWindowsHookEx(s_hKeyboard); s_hKeyboard = nullptr; }
    return 0;
}

/* Caller holds s_mtx. */
bool startThreadLocked() {
    if (s_running.load())
        return true;

    /* Double-load guard: a second copy of this DLL (e.g. installed in both the
     * legacy and the new OBS 33 plugin folder) must not install a second hook,
     * because two low-level hooks can stall mouse input. */
    s_guard = CreateMutexW(nullptr, FALSE, L"Local\\obs-mouse-highlight-input-hook-v1");
    if (!s_guard) {
        blog(LOG_WARNING, "[mouse-highlight] guard mutex failed (err=%lu); input hooks disabled",
             GetLastError());
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        blog(LOG_WARNING, "[mouse-highlight] another copy of the plugin already owns the "
                          "input hooks; this copy will not install hooks. "
                          "Remove the duplicate plugin install.");
        CloseHandle(s_guard);
        s_guard = nullptr;
        return false;
    }

    s_hookInstalled.store(false);
    wchar_t envBuf[8] = {0};
    s_acceptInjected.store(GetEnvironmentVariableW(L"OBS_MOUSE_HIGHLIGHT_ACCEPT_INJECTED", envBuf, 8) > 0 && envBuf[0] == L'1');
    s_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s_thread = CreateThread(nullptr, 0, hookThread, nullptr, 0, &s_threadId);
    if (!s_ready || !s_thread) {
        blog(LOG_ERROR, "[mouse-highlight] could not create the hook thread (err=%lu)", GetLastError());
        if (s_ready)  { CloseHandle(s_ready);  s_ready = nullptr; }
        if (s_thread) { CloseHandle(s_thread); s_thread = nullptr; }
        CloseHandle(s_guard); s_guard = nullptr;
        return false;
    }

    DWORD w = WaitForSingleObject(s_ready, 3000);
    CloseHandle(s_ready);
    s_ready = nullptr;

    if (w != WAIT_OBJECT_0 || !s_hookInstalled.load()) {
        if (w == WAIT_OBJECT_0)
            WaitForSingleObject(s_thread, 2000); /* thread exits by itself */
        else
            PostThreadMessageW(s_threadId, WM_QUIT, 0, 0);
        CloseHandle(s_thread); s_thread = nullptr;
        CloseHandle(s_guard);  s_guard = nullptr;
        return false;
    }

    s_running.store(true);
    blog(LOG_INFO, "[mouse-highlight] input hooks installed");
    return true;
}

/* Caller holds s_mtx. */
void stopThreadLocked() {
    if (s_thread) {
        PostThreadMessageW(s_threadId, WM_QUIT, 0, 0);
        if (WaitForSingleObject(s_thread, 3000) == WAIT_TIMEOUT)
            blog(LOG_ERROR, "[mouse-highlight] hook thread did not stop within 3 s");
        CloseHandle(s_thread);
        s_thread = nullptr;
    }
    if (s_guard) { CloseHandle(s_guard); s_guard = nullptr; }
    if (s_running.exchange(false))
        blog(LOG_INFO, "[mouse-highlight] input hooks removed (button events=%u, key events=%u, delivered=%u, dropped=%u)",
             s_seenButtons.load(), s_seenKeys.load(), s_pushed.load(), s_dropped.load());
    s_swallowLeft.store(false);
    s_leftDownSwallowed.store(false);
}

void waitDispatchIdle() {
    for (int i = 0; i < 100 && s_dispatching.load() != 0; ++i)
        Sleep(1);
}

} // namespace

/* ── public API ────────────────────────────────────────────────────────── */

InputSubscription *InputService::subscribe(bool wake) {
    std::lock_guard<std::mutex> lk(s_mtx);
    int slot = -1;
    for (int i = 0; i < MH_MAX_SUBS; ++i) {
        if (!s_inUse[i]) { slot = i; break; }
    }
    if (slot < 0) {
        blog(LOG_ERROR, "[mouse-highlight] too many input subscribers (max %d)", MH_MAX_SUBS);
        return nullptr;
    }

    InputSubscription &s = s_subs[slot];
    s.ring.clear();
    s.wantMoves.store(false);
    s.wakeEvent = wake ? CreateEventW(nullptr, FALSE, FALSE, nullptr) : nullptr;
    s_inUse[slot] = true;

    if (s_subCount++ == 0)
        startThreadLocked();

    s.active.store(true);
    return &s;
}

void InputService::unsubscribe(InputSubscription *sub) {
    if (!sub)
        return;
    std::lock_guard<std::mutex> lk(s_mtx);
    const ptrdiff_t slot = sub - s_subs;
    if (slot < 0 || slot >= MH_MAX_SUBS || !s_inUse[slot])
        return;

    sub->active.store(false);
    waitDispatchIdle();
    if (sub->wakeEvent) {
        CloseHandle(static_cast<HANDLE>(sub->wakeEvent));
        sub->wakeEvent = nullptr;
    }
    sub->ring.clear();
    s_inUse[slot] = false;

    if (--s_subCount <= 0) {
        s_subCount = 0;
        stopThreadLocked();
    }
}

bool InputService::hooksActive() { return s_running.load(); }

void InputService::getCursor(int32_t &x, int32_t &y) {
    POINT p{0, 0};
    if (GetCursorPos(&p)) {
        x = p.x;
        y = p.y;
    }
}

void InputService::setSwallowLeftButton(bool on) {
    s_swallowLeft.store(on);
    if (!on)
        s_lastBeat.store(0);
}

void InputService::heartbeat() { s_lastBeat.store(GetTickCount64(), std::memory_order_relaxed); }

uint16_t InputService::currentModifiers() { return modifiersNow(); }

void InputService::shutdown() {
    std::lock_guard<std::mutex> lk(s_mtx);
    for (int i = 0; i < MH_MAX_SUBS; ++i)
        s_subs[i].active.store(false);
    waitDispatchIdle();
    stopThreadLocked();
    for (int i = 0; i < MH_MAX_SUBS; ++i) {
        if (s_subs[i].wakeEvent) {
            CloseHandle(static_cast<HANDLE>(s_subs[i].wakeEvent));
            s_subs[i].wakeEvent = nullptr;
        }
        s_inUse[i] = false;
    }
    s_subCount = 0;
}
