/*
 * src/input/input_service.h
 * Global input service: ONE low-level hook thread, many subscribers.
 *
 * Every consumer (filter, overlay, click-sound source) calls subscribe() and
 * gets its OWN lock-free ring buffer, so several consumers never steal events
 * from each other.  The hook thread only copies a small struct into each
 * active subscriber's ring and returns.
 *
 * Thread ownership:
 *   Hook thread     : mouseProc / keyboardProc, dispatch()
 *   Any other thread: subscribe() / unsubscribe() (mutex protected)
 *   Consumer thread : drains ITS OWN subscription->ring
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "ring_buffer.h"
#include <atomic>
#include <cstdint>

struct InputSubscription {
    MhRingBuffer       ring;
    std::atomic<bool>  active{false};     /* hook thread pushes only while true */
    std::atomic<bool>  wantMoves{false};  /* receive MouseMove events */
    void              *wakeEvent{nullptr}; /* optional auto-reset event (HANDLE) */
};

class InputService {
public:
    /* Returns a subscription (never nullptr unless the slot pool is full).
     * The hook thread is started when the first subscriber arrives.
     * If wake is true, the subscription gets an auto-reset event that is
     * signalled after every non-move event (for low-latency consumers). */
    static InputSubscription *subscribe(bool wake);
    static void unsubscribe(InputSubscription *sub);

    /* True when the hook thread is installed and running in THIS module copy. */
    static bool hooksActive();

    /* Latest cursor position in screen pixels (hook value, else GetCursorPos). */
    static void getCursor(int32_t &x, int32_t &y);

    /* While true (and fresh heartbeats arrive) left-button events are
     * swallowed so annotation drawing does not click through. */
    static void setSwallowLeftButton(bool on);

    /* Fail-safe: the graphics tick calls this every frame. The hook only
     * swallows clicks while the heartbeat is fresh. */
    static void heartbeat();

    /* Forcefully stop the hook thread (obs_module_unload). */
    static void shutdown();

    /* Current modifier state (MH_MOD_* flags). */
    static uint16_t currentModifiers();
};
