/*
 * src/render/osd_text.cpp
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>     /* PROPID etc. - required by gdiplus.h under WIN32_LEAN_AND_MEAN */
#include <algorithm>
using std::min;         /* mingw's gdiplus headers expect min/max in scope */
using std::max;
#include <gdiplus.h>

#include <util/base.h>
#include <cstring>
#include <memory>

#include "osd_text.h"
#include "../util/text_util.h"

namespace {

Gdiplus::Color argb(uint32_t rgb, int alpha) {
    return Gdiplus::Color(static_cast<BYTE>(alpha), static_cast<BYTE>((rgb >> 16) & 0xFF),
                          static_cast<BYTE>((rgb >> 8) & 0xFF), static_cast<BYTE>(rgb & 0xFF));
}

void roundedRect(Gdiplus::GraphicsPath &path, float x, float y, float w, float h, float r) {
    r = std::max(0.0f, std::min(r, std::min(w, h) * 0.5f));
    if (r < 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
}

} // namespace

OsdText::OsdText() { _worker = std::thread(&OsdText::renderThread, this); }

OsdText::~OsdText() {
    {
        std::lock_guard<std::mutex> lk(_mtx);
        _quit = true;
    }
    _cv.notify_all();
    if (_worker.joinable())
        _worker.join();
}

void OsdText::configure(const OsdConfig &cfg) {
    std::lock_guard<std::mutex> lk(_mtx);
    _cfg = cfg;
}

void OsdText::setEnabled(bool enabled) { _enabled.store(enabled); }

void OsdText::showText(const std::string &utf8) {
    if (!_enabled.load() || utf8.empty())
        return;
    {
        std::lock_guard<std::mutex> lk(_mtx);
        _pendingText = utf8;
        _hasNewText = true;
    }
    _cv.notify_one();
}

/* ── worker thread ─────────────────────────────────────────────────────── */
void OsdText::renderThread() {
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) {
        blog(LOG_ERROR, "[mouse-highlight] GDI+ startup failed; keystroke OSD disabled");
        std::unique_lock<std::mutex> lk(_mtx);
        _cv.wait(lk, [this] { return _quit; });
        return;
    }

    for (;;) {
        std::string text;
        OsdConfig cfg;
        {
            std::unique_lock<std::mutex> lk(_mtx);
            _cv.wait(lk, [this] { return _quit || _hasNewText; });
            if (_quit)
                break;
            text = _pendingText;
            cfg = _cfg;
            _hasNewText = false;
        }

        const std::wstring wtext = mhUtf8ToWide(text);
        if (wtext.empty())
            continue;

        const std::wstring wfam = mhUtf8ToWide(cfg.fontFamily);
        const float fsz = static_cast<float>(std::max(6, cfg.fontSize));

        /* Font with fallback (a missing family would otherwise draw nothing). */
        std::unique_ptr<Gdiplus::FontFamily> family(new Gdiplus::FontFamily(wfam.c_str()));
        if (!family->IsAvailable())
            family.reset(new Gdiplus::FontFamily(L"Segoe UI"));
        if (!family->IsAvailable())
            family.reset(Gdiplus::FontFamily::GenericSansSerif()->Clone());
        const int style = cfg.fontBold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
        Gdiplus::Font font(family.get(), fsz, style, Gdiplus::UnitPixel);

        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

        /* Measure. */
        Gdiplus::Bitmap probe(1, 1, PixelFormat32bppARGB);
        Gdiplus::Graphics pg(&probe);
        pg.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        Gdiplus::RectF bounds;
        pg.MeasureString(wtext.c_str(), -1, &font, Gdiplus::PointF(0, 0), &fmt, &bounds);

        const float padX = fsz * 0.9f;
        const float padY = fsz * 0.45f;
        int w = static_cast<int>(bounds.Width + padX * 2.0f + 0.5f);
        int h = static_cast<int>(bounds.Height + padY * 2.0f + 0.5f);
        w = std::max(std::max(w, cfg.minWidth), 16);
        h = std::max(std::max(h, cfg.minHeight), 16);
        w = std::min(w, 4096);
        h = std::min(h, 2048);

        Gdiplus::Bitmap bmp(w, h, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics g(&bmp);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            /* Grayscale AA: ClearType is wrong on a transparent bitmap. */
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            g.Clear(Gdiplus::Color(0, 0, 0, 0));

            Gdiplus::GraphicsPath path;
            roundedRect(path, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f,
                        static_cast<float>(cfg.cornerRadius));
            Gdiplus::SolidBrush bg(argb(cfg.bgColor, cfg.bgOpacity));
            g.FillPath(&bg, &path);

            const Gdiplus::RectF box(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
            if (cfg.shadow) {
                Gdiplus::SolidBrush sh(Gdiplus::Color(140, 0, 0, 0));
                Gdiplus::RectF sbox = box;
                sbox.X += 2.0f;
                sbox.Y += 2.0f;
                g.DrawString(wtext.c_str(), -1, &font, sbox, &fmt, &sh);
            }
            Gdiplus::SolidBrush fg(argb(cfg.fontColor, 255));
            g.DrawString(wtext.c_str(), -1, &font, box, &fmt, &fg);
        }

        Gdiplus::BitmapData bd;
        const Gdiplus::Rect lockRect(0, 0, w, h);
        if (bmp.LockBits(&lockRect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
            std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
            const uint8_t *src = static_cast<const uint8_t *>(bd.Scan0);
            const int stride = bd.Stride; /* may be negative for bottom-up bitmaps */
            for (int y = 0; y < h; ++y) {
                const uint8_t *row = src + static_cast<ptrdiff_t>(y) * stride;
                std::memcpy(&out[static_cast<size_t>(y) * static_cast<size_t>(w) * 4u], row,
                            static_cast<size_t>(w) * 4u);
            }
            bmp.UnlockBits(&bd);

            blog(LOG_DEBUG, "[mouse-highlight] osd: rendered %dx%d (text %.0fx%.0f, font \"%s\")", w, h,
                 static_cast<double>(bounds.Width), static_cast<double>(bounds.Height), cfg.fontFamily.c_str());
            std::lock_guard<std::mutex> lk(_bmpMtx);
            _bmpBgra.swap(out);
            _bmpW = w;
            _bmpH = h;
            _bmpReady = true;
        }
    }

    Gdiplus::GdiplusShutdown(token);
}

/* ── graphics thread ───────────────────────────────────────────────────── */
void OsdText::uploadPendingTexture() {
    std::vector<uint8_t> data;
    int w = 0, h = 0;
    {
        std::lock_guard<std::mutex> lk(_bmpMtx);
        if (!_bmpReady)
            return;
        data.swap(_bmpBgra);
        w = _bmpW;
        h = _bmpH;
        _bmpReady = false;
    }
    if (w <= 0 || h <= 0 || data.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u)
        return;

    if (_gsTex && (_texW != w || _texH != h)) {
        gs_texture_destroy(_gsTex);
        _gsTex = nullptr;
    }
    if (!_gsTex) {
        const uint8_t *planes[1] = {data.data()};
        _gsTex = gs_texture_create(static_cast<uint32_t>(w), static_cast<uint32_t>(h), GS_BGRA, 1, planes,
                                   GS_DYNAMIC);
        _texW = w;
        _texH = h;
    } else {
        gs_texture_set_image(_gsTex, data.data(), static_cast<uint32_t>(w) * 4u, false);
    }
    if (!_gsTex) {
        _texW = _texH = 0;
        return;
    }

    blog(LOG_DEBUG, "[mouse-highlight] osd: texture uploaded %dx%d", w, h);
    beginShow();
}

/* Start the visible period (duration + fade-in) for freshly rendered text. */
void OsdText::beginShow() {
    int duration;
    bool fadeIn;
    {
        std::lock_guard<std::mutex> lk(_mtx);
        duration = _cfg.durationMs;
        fadeIn = _cfg.fadeIn;
    }
    _durationMs = std::max(100, duration);
    _fadeIn = fadeIn;
    _remaining = static_cast<float>(_durationMs) / 1000.0f;
    _age = 0.0f;
    _visible = true;
    _alpha = fadeIn ? 0.0f : 1.0f;
}

/* CPU path (desktop overlay): take the rendered bitmap instead of uploading it
 * to the GPU.  Returns true when a new bitmap was available. */
bool OsdText::pollBitmap(std::vector<uint8_t> &bgra, int &w, int &h) {
    std::lock_guard<std::mutex> lk(_bmpMtx);
    if (!_bmpReady)
        return false;
    bgra.swap(_bmpBgra);
    w = _bmpW;
    h = _bmpH;
    _bmpReady = false;
    return w > 0 && h > 0 && bgra.size() >= static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
}

void OsdText::tick(float dt) {
    if (!_visible)
        return;
    if (dt < 0.0f)
        dt = 0.0f;
    _age += dt;
    _remaining -= dt;
    if (_remaining <= 0.0f) {
        _visible = false;
        _alpha = 0.0f;
        return;
    }
    const float fadeInTime = 0.12f;
    const float fadeOutTime = 0.30f;
    float a = 1.0f;
    if (_fadeIn && _age < fadeInTime)
        a = _age / fadeInTime;
    if (_remaining < fadeOutTime)
        a = std::min(a, _remaining / fadeOutTime);
    _alpha = std::max(0.0f, std::min(1.0f, a));
}

void OsdText::destroyGpu() {
    if (_gsTex) {
        gs_texture_destroy(_gsTex);
        _gsTex = nullptr;
    }
    _texW = _texH = 0;
    _visible = false;
}
