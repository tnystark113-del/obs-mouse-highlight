/*
 * src/render/osd_text.h
 * Keystroke OSD text renderer.
 *
 * Text is rendered on a background worker thread with GDI+ into a CPU bitmap
 * (auto-sized to the text), then uploaded to a gs_texture_t inside the OBS
 * graphics context.
 *
 * Thread ownership:
 *   Worker thread   : renderThread(), drawText()
 *   Graphics thread : tick(), uploadPendingTexture(), getTexture(), alpha()
 *   Any thread      : configure(), setEnabled(), showText()  (mutex protected)
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>
#include <graphics/graphics.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct OsdConfig {
    std::string fontFamily   = "Segoe UI";
    int         fontSize     = 22;
    bool        fontBold     = false;
    uint32_t    fontColor    = 0xFFFFFF;  /* 0xRRGGBB */
    uint32_t    bgColor      = 0x1A1A2E;  /* 0xRRGGBB */
    uint8_t     bgOpacity    = 200;       /* 0-255 */
    int         cornerRadius = 8;
    bool        shadow       = true;
    bool        fadeIn       = true;
    int         durationMs   = 2000;
    int         minWidth     = 0;         /* 0 = fit to text */
    int         minHeight    = 0;
};

class OsdText {
public:
    OsdText();
    ~OsdText();

    void configure(const OsdConfig &cfg);
    void setEnabled(bool enabled);

    /* Show text (UTF-8, '\n' separates lines). Thread-safe. */
    void showText(const std::string &utf8);

    /* Graphics thread. */
    void tick(float deltaSeconds);
    void uploadPendingTexture();   /* needs the graphics context */
    bool pollBitmap(std::vector<uint8_t> &bgra, int &w, int &h); /* CPU path (desktop overlay) */
    void beginShow();              /* start the visible period for new text */
    void destroyGpu();             /* needs the graphics context */

    gs_texture_t *getTexture() const { return _gsTex; }
    int   texWidth()  const { return _texW; }
    int   texHeight() const { return _texH; }
    float alpha()     const { return _alpha; }
    bool  isVisible() const { return _visible; }

private:
    void renderThread();

    OsdConfig               _cfg;           /* guarded by _mtx */
    std::atomic<bool>       _enabled{false};

    std::mutex              _mtx;
    std::condition_variable _cv;
    std::string             _pendingText;
    bool                    _hasNewText{false};
    bool                    _quit{false};
    std::thread             _worker;

    std::mutex              _bmpMtx;
    std::vector<uint8_t>    _bmpBgra;       /* top-down BGRA */
    int                     _bmpW{0}, _bmpH{0};
    bool                    _bmpReady{false};

    /* graphics thread only */
    gs_texture_t *_gsTex{nullptr};
    int           _texW{0}, _texH{0};
    bool          _visible{false};
    float         _alpha{0.0f};
    float         _remaining{0.0f};
    float         _age{0.0f};
    bool          _fadeIn{true};
    int           _durationMs{2000};
};
