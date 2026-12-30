/*
 * src/engine/highlight_engine.h
 * Shared engine used by BOTH the "Mouse Highlight" filter and the
 * "Mouse Highlight Overlay" source.  It owns all state: shader, spotlight,
 * ripples, keystroke OSD, annotation, input subscription and monitor mapping.
 *
 * Thread ownership:
 *   Graphics thread : tick(), applyUniforms(), drawOverlay(), renderAnnotation(),
 *                     the constructor/destructor's GPU work (obs_enter_graphics)
 *   UI / any thread : update(), buttons, static registry helpers
 *   Hook thread     : never touches the engine (only InputService rings)
 *
 * Colour convention: OBS colour properties are stored as 0xAABBGGRR.
 * Everything inside the engine converts that to float RGB explicitly.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>
#include <graphics/graphics.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../input/input_service.h"
#include "../render/annotation.h"
#include "../render/desktop_visual.h"
#include "../render/osd_text.h"
#include "../render/ripple_pool.h"
#include "../render/spotlight.h"
#include "../util/monitors.h"

/* 0xRRGGBB -> OBS 0xAABBGGRR integer (for defaults) */
#define MH_RGB(r, g, b) ((0xFFu << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

class HighlightEngine {
public:
    enum class Kind { Filter, Overlay, Desktop };   /* Desktop: CPU-drawn overlay on the real screen */

    HighlightEngine(obs_source_t *self, Kind kind);
    ~HighlightEngine();

    /* source_info glue */
    static void              getDefaults(obs_data_t *settings);
    static obs_properties_t *buildProperties(Kind kind, HighlightEngine *engine);

    void update(obs_data_t *settings);

    /* Graphics thread, once per frame (video_tick). srcW/srcH = size of the
     * image the effects are drawn on; capture = the filter target (may be null). */
    void tick(float seconds, uint32_t srcW, uint32_t srcH, obs_source_t *capture);

    bool         effectReady() const { return _effect != nullptr; }
    gs_effect_t *effect() const { return _effect; }
    bool         masterEnabled() const { return _master; }
    bool         annotationVisible() const;

    /* Graphics context. Sets every shader uniform for this frame. */
    void applyUniforms(uint32_t w, uint32_t h);
    /* Overlay source: draw the effect over a transparent base. */
    void drawOverlay(uint32_t w, uint32_t h);
    /* Draw annotations on top of whatever was just rendered. */
    void renderAnnotation(uint32_t w, uint32_t h);

    /* Overlay source: pixel size of the monitor it covers. */
    void overlaySize(uint32_t &w, uint32_t &h);

    /* Monitor the effects are mapped to (valid after the first tick). */
    bool currentMonitor(MhMonitor &out) const;

    AnnotationManager &annotation() { return *_annotation; }
    bool               isDesktop() const { return _kind == Kind::Desktop; }
    bool               desktopFlag() const { return _desktopFlag.load(); }

    /* Desktop kind only (call right after tick() on the same thread): fill what
     * the CPU renderer must draw, in virtual-screen-local coordinates. */
    void snapshotDesktop(DesktopVisual &out);
    OsdText &osdText() { return *_osd; }
    obs_source_t      *self() const { return _self; }
    Kind               kind() const { return _kind; }

    /* Source to render when saving an annotated PNG, and its size. */
    obs_source_t *saveTarget() const;
    void          saveSize(uint32_t &w, uint32_t &h) const;

    /* Live previews used by the settings window (thread-safe; executed on the
     * next tick).  button: 0 = left, 1 = right, 2 = middle. */
    void previewRipple(int button);
    void previewOsd(const std::string &utf8Text);

    /* Registry (every live engine). The callback runs under the registry lock:
     * keep it short and never create/destroy engines inside it. */
    static void forEach(const std::function<void(HighlightEngine &)> &fn);
    static void refreshSwallowState();

private:
    struct OsdRuntime {
        bool        enabled = true;
        bool        shortcutsOnly = true;
        bool        showMouse = true;
        bool        repeat = true;
        bool        history = false;
        int         historyCount = 3;
        float       anchorX = 0.5f, anchorY = 0.9f;
        std::vector<std::string> excluded;     /* lower-case process names */
        std::vector<std::string> ignored;      /* normalised combos never shown */
        int         offsetX = 0, offsetY = 0;
    };

    struct SpotExtra {                          /* v1.1 spotlight options */
        bool  holdToShow = false;
        int   holdVk = 0x11;                    /* VK_CONTROL */
        bool  hideIdle = false;
        float idleSeconds = 3.0f;
        bool  useHeldColor = false;
        float heldR = 1.0f, heldG = 1.0f, heldB = 1.0f;
    };

    struct PreviewReq { int kind; int button; std::string text; };

    void handleEvent(const MhEvent &ev, uint32_t srcW, uint32_t srcH);
    void showOsdCombo(const std::string &combo);
    bool foregroundExcluded();
    void resolveMonitor(uint32_t srcW, uint32_t srcH, int32_t cx, int32_t cy, obs_source_t *capture);
    bool mapToSource(int32_t sx, int32_t sy, uint32_t srcW, uint32_t srcH, float &lx, float &ly) const;
    void loadRippleConfig(obs_data_t *s, const char *prefix, RippleConfig &out);
    void applyAnnotationSettings(obs_data_t *s);

    obs_source_t *_self;
    Kind          _kind;

    /* GPU */
    gs_effect_t  *_effect = nullptr;
    gs_texture_t *_blank = nullptr;
    gs_eparam_t *_pImage = nullptr, *_pOsdTex = nullptr, *_pSourceSize = nullptr,
                *_pSpotCursor = nullptr, *_pSpotMode = nullptr, *_pSpotColor = nullptr,
                *_pSpotDiameter = nullptr, *_pSpotRingWidth = nullptr, *_pSpotFeather = nullptr,
                *_pSpotEnabled = nullptr, *_pDimOpacity = nullptr, *_pGlowColor = nullptr,
                *_pGlowWidth = nullptr, *_pGlowEnabled = nullptr, *_pRippleA = nullptr,
                *_pRippleB = nullptr, *_pRippleC = nullptr, *_pRippleColor = nullptr,
                *_pRippleCount = nullptr, *_pOsdRect = nullptr, *_pOsdEnabled = nullptr,
                *_pOsdAlpha = nullptr;

    /* settings (UI thread writes, graphics thread reads; plain values) */
    std::atomic<bool> _master{true};
    std::atomic<bool> _spotEnabled{true};
    std::atomic<bool> _rippleEnabled{true};
    std::atomic<bool> _osdEnabled{true};
    std::atomic<int>  _monitorIndex{0};
    std::mutex        _cfgMtx;                 /* guards the structs below */
    SpotlightState    _spot;
    RippleConfig      _rippleL, _rippleR, _rippleM;
    OsdRuntime        _osdRt;
    SpotExtra         _sx;
    uint32_t          _overlayW = 0, _overlayH = 0;

    /* runtime (graphics thread) */
    RipplePool        _ripples;
    std::unique_ptr<OsdText>           _osd;
    std::unique_ptr<AnnotationManager> _annotation;
    InputSubscription *_sub = nullptr;

    mutable std::mutex _monMtx;
    MhMonitor          _mon;
    bool               _monValid = false;
    float              _monRefreshTimer = 0.0f;
    float              _autoRecheckTimer = 0.0f;
    uint32_t           _lastSrcW = 0, _lastSrcH = 0;

    /* graphics-thread state for the v1.1 spotlight options */
    int               _heldMask = 0;           /* bit0 L, bit1 R, bit2 M */
    float             _idleFor = 0.0f;
    int32_t           _lastCx = -1000000, _lastCy = -1000000;
    bool              _spotHidden = false;
    bool              _spotHeldNow = false;

    std::atomic<bool>       _desktopFlag{false};   /* this source asked for the desktop overlay */
    std::vector<uint8_t>    _deskBmp;               /* Desktop kind: latest keystroke bitmap (BGRA) */
    int                     _deskW = 0, _deskH = 0;

    std::mutex              _pvMtx;
    std::vector<PreviewReq> _pv;

    std::string               _lastCombo;
    uint64_t                  _lastComboMs = 0;
    int                       _repeatCount = 1;
    std::deque<std::string>   _history;

    std::string               _lastAnnotTool;
    uint32_t                  _lastAnnotColor = 0xFFFFFFFFu;
    double                    _lastAnnotWidth = -1.0, _lastAnnotOpacity = -1.0;
};
