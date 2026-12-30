/*
 * src/input/ring_buffer.h
 * Lock-free single-producer / single-consumer ring buffer for input events.
 *
 * Each InputSubscription owns ONE ring:
 *   Producer: the input hook thread (WH_MOUSE_LL / WH_KEYBOARD_LL callbacks)
 *   Consumer: exactly one OBS thread (graphics tick or the click-sound thread)
 *
 * Synchronisation: std::atomic head/tail with acquire/release ordering.
 * No mutex. No allocation.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

/* Maximum queued events before new ones are dropped (power of two). */
static constexpr size_t MH_RING_CAPACITY = 256;

enum class MhEventType : uint8_t {
    MouseMove   = 0,
    LButtonDown = 1,
    RButtonDown = 2,
    MButtonDown = 3,
    KeyDown     = 4,
    LButtonUp   = 5,
    RButtonUp   = 6,
    MButtonUp   = 7,
};

struct MhEvent {
    MhEventType type;
    uint8_t     vk;          /* virtual-key code (key events) */
    uint16_t    modifiers;   /* MH_MOD_* flags */
    int32_t     x;           /* screen coords (mouse events) */
    int32_t     y;
    uint64_t    ts_ms;       /* GetTickCount64() at hook time */
};

/* Modifier bit flags stored in MhEvent::modifiers */
static constexpr uint16_t MH_MOD_CTRL  = 0x0001;
static constexpr uint16_t MH_MOD_SHIFT = 0x0002;
static constexpr uint16_t MH_MOD_ALT   = 0x0004;
static constexpr uint16_t MH_MOD_WIN   = 0x0008;

class MhRingBuffer {
public:
    MhRingBuffer() : _head(0), _tail(0) {}

    /* Producer side (hook thread only). Returns false if full (event dropped). */
    bool push(const MhEvent &ev) noexcept {
        size_t head = _head.load(std::memory_order_relaxed);
        size_t next = (head + 1) & (MH_RING_CAPACITY - 1);
        if (next == _tail.load(std::memory_order_acquire))
            return false;
        _buf[head] = ev;
        _head.store(next, std::memory_order_release);
        return true;
    }

    /* Consumer side (one thread only). Returns false when empty. */
    bool pop(MhEvent &out) noexcept {
        size_t tail = _tail.load(std::memory_order_relaxed);
        if (tail == _head.load(std::memory_order_acquire))
            return false;
        out = _buf[tail];
        _tail.store((tail + 1) & (MH_RING_CAPACITY - 1),
                    std::memory_order_release);
        return true;
    }

    bool empty() const noexcept {
        return _tail.load(std::memory_order_acquire) ==
               _head.load(std::memory_order_acquire);
    }

    /* NOT thread-safe: only call while neither producer nor consumer is active. */
    void clear() noexcept {
        _head.store(0, std::memory_order_relaxed);
        _tail.store(0, std::memory_order_relaxed);
    }

private:
    static_assert((MH_RING_CAPACITY & (MH_RING_CAPACITY - 1)) == 0,
                  "MH_RING_CAPACITY must be a power of two");

    MhEvent _buf[MH_RING_CAPACITY];
    alignas(64) std::atomic<size_t> _head;
    alignas(64) std::atomic<size_t> _tail;
};
