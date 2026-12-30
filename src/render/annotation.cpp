/*
 * src/render/annotation.cpp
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
#include <util/platform.h>

#include <cmath>
#include <cstring>

#include "annotation.h"
#include "../util/text_util.h"

namespace {

struct V2 { float x, y; };

inline float srgbToLinear(float c) {
    return (c <= 0.04045f) ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

/* Append a triangle list ribbon for the polyline `pts` (width w). */
void ribbon(std::vector<V2> &tris, const std::vector<V2> &pts, float w) {
    const size_t n = pts.size();
    if (n < 2)
        return;
    const float hw = std::max(w, 1.0f) * 0.5f;
    std::vector<V2> left(n), right(n);
    for (size_t i = 0; i < n; ++i) {
        V2 a = pts[i == 0 ? 0 : i - 1];
        V2 b = pts[i + 1 < n ? i + 1 : n - 1];
        float dx = b.x - a.x, dy = b.y - a.y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-4f) { dx = 1.0f; dy = 0.0f; len = 1.0f; }
        dx /= len; dy /= len;
        const float nx = -dy * hw, ny = dx * hw;
        left[i]  = {pts[i].x + nx, pts[i].y + ny};
        right[i] = {pts[i].x - nx, pts[i].y - ny};
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        tris.push_back(left[i]);  tris.push_back(right[i]);  tris.push_back(left[i + 1]);
        tris.push_back(right[i]); tris.push_back(right[i + 1]); tris.push_back(left[i + 1]);
    }
}

void disc(std::vector<V2> &tris, V2 c, float r) {
    const int seg = 14;
    for (int i = 0; i < seg; ++i) {
        const float a0 = 6.2831853f * static_cast<float>(i) / seg;
        const float a1 = 6.2831853f * static_cast<float>(i + 1) / seg;
        tris.push_back(c);
        tris.push_back({c.x + std::cos(a0) * r, c.y + std::sin(a0) * r});
        tris.push_back({c.x + std::cos(a1) * r, c.y + std::sin(a1) * r});
    }
}

void buildGeometry(const AnnotationShape &s, std::vector<V2> &tris) {
    const auto &p = s.points;
    if (p.empty())
        return;
    const float w = s.strokeWidth;
    std::vector<V2> line;

    switch (s.tool) {
    case AnnotationTool::Pen:
    case AnnotationTool::Highlighter: {
        for (const auto &pt : p) {
            if (line.empty() || std::fabs(pt.x - line.back().x) + std::fabs(pt.y - line.back().y) >= 1.0f)
                line.push_back({pt.x, pt.y});
        }
        if (line.size() == 1)
            disc(tris, line[0], std::max(w, 1.0f) * 0.5f);
        else
            ribbon(tris, line, w);
        if (s.tool == AnnotationTool::Pen && !line.empty()) { /* round caps */
            disc(tris, line.front(), w * 0.5f);
            disc(tris, line.back(), w * 0.5f);
        }
        break;
    }
    case AnnotationTool::Line:
    case AnnotationTool::Arrow: {
        if (p.size() < 2)
            return;
        const V2 a{p.front().x, p.front().y}, b{p.back().x, p.back().y};
        ribbon(tris, {a, b}, w);
        disc(tris, a, w * 0.5f);
        disc(tris, b, w * 0.5f);
        if (s.tool == AnnotationTool::Arrow) {
            float dx = a.x - b.x, dy = a.y - b.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len > 1.0f) {
                dx /= len; dy /= len;
                const float head = std::min(len * 0.5f, std::max(18.0f, w * 4.0f));
                const float ang = 0.5236f; /* 30 deg */
                for (int sgn = -1; sgn <= 1; sgn += 2) {
                    const float c = std::cos(ang * sgn), sn = std::sin(ang * sgn);
                    const V2 tip{b.x + (dx * c - dy * sn) * head, b.y + (dx * sn + dy * c) * head};
                    ribbon(tris, {b, tip}, w);
                    disc(tris, tip, w * 0.5f);
                }
            }
        }
        break;
    }
    case AnnotationTool::Rect: {
        if (p.size() < 2)
            return;
        const float x0 = std::min(p.front().x, p.back().x), x1 = std::max(p.front().x, p.back().x);
        const float y0 = std::min(p.front().y, p.back().y), y1 = std::max(p.front().y, p.back().y);
        ribbon(tris, {{x0 - w * 0.5f, y0}, {x1 + w * 0.5f, y0}}, w);
        ribbon(tris, {{x0 - w * 0.5f, y1}, {x1 + w * 0.5f, y1}}, w);
        ribbon(tris, {{x0, y0}, {x0, y1}}, w);
        ribbon(tris, {{x1, y0}, {x1, y1}}, w);
        break;
    }
    case AnnotationTool::Ellipse: {
        if (p.size() < 2)
            return;
        const float cx = (p.front().x + p.back().x) * 0.5f, cy = (p.front().y + p.back().y) * 0.5f;
        const float rx = std::fabs(p.back().x - p.front().x) * 0.5f;
        const float ry = std::fabs(p.back().y - p.front().y) * 0.5f;
        const int seg = 72;
        for (int i = 0; i <= seg + 1; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / seg;
            line.push_back({cx + std::cos(a) * rx, cy + std::sin(a) * ry});
        }
        ribbon(tris, line, w);
        break;
    }
    }
}

bool pngEncoderClsid(CLSID *out) {
    UINT num = 0, size = 0;
    if (Gdiplus::GetImageEncodersSize(&num, &size) != Gdiplus::Ok || size == 0)
        return false;
    std::vector<uint8_t> buf(size);
    auto *info = reinterpret_cast<Gdiplus::ImageCodecInfo *>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok)
        return false;
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, L"image/png") == 0) {
            *out = info[i].Clsid;
            return true;
        }
    }
    return false;
}

} // namespace

AnnotationTool annotationToolFromString(const char *s) {
    if (!s) return AnnotationTool::Pen;
    if (!strcmp(s, "Highlighter")) return AnnotationTool::Highlighter;
    if (!strcmp(s, "Line"))        return AnnotationTool::Line;
    if (!strcmp(s, "Arrow"))       return AnnotationTool::Arrow;
    if (!strcmp(s, "Rect"))        return AnnotationTool::Rect;
    if (!strcmp(s, "Ellipse"))     return AnnotationTool::Ellipse;
    return AnnotationTool::Pen;
}

const char *annotationToolToString(AnnotationTool t) {
    switch (t) {
    case AnnotationTool::Highlighter: return "Highlighter";
    case AnnotationTool::Line:        return "Line";
    case AnnotationTool::Arrow:       return "Arrow";
    case AnnotationTool::Rect:        return "Rect";
    case AnnotationTool::Ellipse:     return "Ellipse";
    default:                          return "Pen";
    }
}

AnnotationManager::AnnotationManager() = default;
AnnotationManager::~AnnotationManager() = default;

void AnnotationManager::initGpu() {
    std::lock_guard<std::mutex> lk(_mtx);
    if (!_cache)
        _cache = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
    _dirty = true;
}

void AnnotationManager::destroyGpu() {
    std::lock_guard<std::mutex> lk(_mtx);
    if (_cache) {
        gs_texrender_destroy(_cache);
        _cache = nullptr;
    }
    _cw = _ch = 0;
}

bool AnnotationManager::isActive() const { std::lock_guard<std::mutex> lk(_mtx); return _active; }

void AnnotationManager::setActive(bool a) {
    std::lock_guard<std::mutex> lk(_mtx);
    if (_active == a)
        return;
    _active = a;
    _drawing = false;
    _current.points.clear();
}

void AnnotationManager::cancelCurrent() {
    std::lock_guard<std::mutex> lk(_mtx);
    _drawing = false;
    _current.points.clear();
}

void AnnotationManager::setTool(AnnotationTool t) { std::lock_guard<std::mutex> lk(_mtx); _tool = t; }
AnnotationTool AnnotationManager::getTool() const { std::lock_guard<std::mutex> lk(_mtx); return _tool; }
void AnnotationManager::setColor(uint32_t rgb) { std::lock_guard<std::mutex> lk(_mtx); _color = rgb & 0xFFFFFF; }
void AnnotationManager::setStrokeWidth(float w) { std::lock_guard<std::mutex> lk(_mtx); _stroke = std::max(1.0f, std::min(w, 200.0f)); }
float AnnotationManager::getStrokeWidth() const { std::lock_guard<std::mutex> lk(_mtx); return _stroke; }
void AnnotationManager::setOpacity(float o) { std::lock_guard<std::mutex> lk(_mtx); _opacity = std::max(0.05f, std::min(o, 1.0f)); }

void AnnotationManager::undo() {
    std::lock_guard<std::mutex> lk(_mtx);
    if (_shapes.empty())
        return;
    _redo.push_back(std::move(_shapes.back()));
    _shapes.pop_back();
    _dirty = true;
}

void AnnotationManager::redo() {
    std::lock_guard<std::mutex> lk(_mtx);
    if (_redo.empty())
        return;
    _shapes.push_back(std::move(_redo.back()));
    _redo.pop_back();
    _dirty = true;
}

void AnnotationManager::clear() {
    std::lock_guard<std::mutex> lk(_mtx);
    _shapes.clear();
    _redo.clear();
    _drawing = false;
    _current.points.clear();
    _dirty = true;
}

size_t AnnotationManager::shapeCount() const { std::lock_guard<std::mutex> lk(_mtx); return _shapes.size(); }

void AnnotationManager::onMouseDown(float x, float y) {
    std::lock_guard<std::mutex> lk(_mtx);
    if (!_active)
        return;
    _current = AnnotationShape();
    _current.tool = _tool;
    _current.color = _color;
    _current.strokeWidth = _stroke;
    _current.opacity = (_tool == AnnotationTool::Highlighter) ? std::min(_opacity, 0.4f) : _opacity;
    if (_tool == AnnotationTool::Highlighter)
        _current.strokeWidth = std::max(_stroke * 3.0f, 12.0f);
    _current.points.push_back({x, y});
    _drawing = true;
}

void AnnotationManager::onMouseMove(float x, float y) {
    std::lock_guard<std::mutex> lk(_mtx);
    if (!_active || !_drawing)
        return;
    const bool freehand = _current.tool == AnnotationTool::Pen || _current.tool == AnnotationTool::Highlighter;
    if (freehand) {
        const AnnotationPoint &l = _current.points.back();
        if (std::fabs(x - l.x) + std::fabs(y - l.y) < 2.0f)
            return;
        _current.points.push_back({x, y});
    } else { /* two-point shapes: start + current end */
        if (_current.points.size() < 2)
            _current.points.push_back({x, y});
        else
            _current.points[1] = {x, y};
    }
}

void AnnotationManager::onMouseUp(float x, float y) {
    std::lock_guard<std::mutex> lk(_mtx);
    if (!_active || !_drawing)
        return;
    const bool freehand = _current.tool == AnnotationTool::Pen || _current.tool == AnnotationTool::Highlighter;
    if (!freehand) {
        if (_current.points.size() < 2)
            _current.points.push_back({x, y});
        else
            _current.points[1] = {x, y};
    }
    _shapes.push_back(std::move(_current));
    _current = AnnotationShape();
    _redo.clear();
    _drawing = false;
    _dirty = true;
}

/* Graphics context required. Caller has an active gs state. */
void AnnotationManager::drawShape(const AnnotationShape &s, bool linear) {
    std::vector<V2> tris;
    buildGeometry(s, tris);
    if (tris.size() < 3)
        return;

    gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
    if (!solid)
        return;
    gs_eparam_t *colorParam = gs_effect_get_param_by_name(solid, "color");
    float r = static_cast<float>((s.color >> 16) & 0xFF) / 255.0f;
    float g = static_cast<float>((s.color >> 8) & 0xFF) / 255.0f;
    float b = static_cast<float>(s.color & 0xFF) / 255.0f;
    if (linear) { r = srgbToLinear(r); g = srgbToLinear(g); b = srgbToLinear(b); }
    struct vec4 col;
    vec4_set(&col, r, g, b, s.opacity);
    gs_effect_set_vec4(colorParam, &col);

    while (gs_effect_loop(solid, "Solid")) {
        gs_render_start(false);
        for (const V2 &v : tris)
            gs_vertex2f(v.x, v.y);
        gs_render_stop(GS_TRIS);
    }
}

void AnnotationManager::rebuildCache(uint32_t w, uint32_t h) {
    if (!_cache || w == 0 || h == 0)
        return;
    gs_texrender_reset(_cache);
    if (gs_texrender_begin(_cache, w, h)) {
        struct vec4 zero;
        vec4_zero(&zero);
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
        gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);

        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
        const bool prevSrgb = gs_framebuffer_srgb_enabled();
        gs_enable_framebuffer_srgb(false);
        for (const auto &s : _shapes)
            drawShape(s, false);
        gs_enable_framebuffer_srgb(prevSrgb);
        gs_blend_state_pop();
        gs_texrender_end(_cache);
    }
    _cw = w;
    _ch = h;
    _dirty = false;
}

void AnnotationManager::render(uint32_t w, uint32_t h) {
    std::lock_guard<std::mutex> lk(_mtx);
    if (!_cache || w == 0 || h == 0)
        return;
    if (_dirty || _cw != w || _ch != h)
        rebuildCache(w, h);

    const bool haveCommitted = !_shapes.empty();
    const bool haveLive = _drawing && !_current.points.empty();
    if (!haveCommitted && !haveLive)
        return;

    const bool linear = gs_get_linear_srgb();
    const bool prevSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(linear);
    gs_blend_state_push();
    gs_enable_blending(true);

    if (haveCommitted) {
        gs_texture_t *tex = gs_texrender_get_texture(_cache);
        gs_effect_t *def = obs_get_base_effect(OBS_EFFECT_DEFAULT);
        if (tex && def) {
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA); /* cache is premultiplied */
            gs_eparam_t *image = gs_effect_get_param_by_name(def, "image");
            if (linear)
                gs_effect_set_texture_srgb(image, tex);
            else
                gs_effect_set_texture(image, tex);
            while (gs_effect_loop(def, "Draw"))
                gs_draw_sprite(tex, 0, w, h);
        }
    }
    if (haveLive) {
        gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);
        drawShape(_current, linear);
    }

    gs_blend_state_pop();
    gs_enable_framebuffer_srgb(prevSrgb);
}

bool AnnotationManager::saveSourceToPng(obs_source_t *source, const std::string &utf8Path,
                                        uint32_t width, uint32_t height) {
    if (!source || width == 0 || height == 0 || width > 16384 || height > 16384)
        return false;

    std::vector<uint8_t> bgra(static_cast<size_t>(width) * height * 4u);
    bool ok = false;

    obs_enter_graphics();
    gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
    gs_stagesurf_t *stage = gs_stagesurface_create(width, height, GS_RGBA);
    if (tr && stage) {
        gs_texrender_reset(tr);
        if (gs_texrender_begin(tr, width, height)) {
            struct vec4 zero;
            vec4_zero(&zero);
            gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
            gs_ortho(0.0f, static_cast<float>(width), 0.0f, static_cast<float>(height), -100.0f, 100.0f);
            gs_blend_state_push();
            gs_enable_blending(false);
            obs_source_video_render(source);
            gs_blend_state_pop();
            gs_texrender_end(tr);

            gs_stage_texture(stage, gs_texrender_get_texture(tr));
            uint8_t *data = nullptr;
            uint32_t linesize = 0;
            if (gs_stagesurface_map(stage, &data, &linesize)) {
                for (uint32_t y = 0; y < height; ++y) {
                    const uint8_t *row = data + static_cast<size_t>(y) * linesize;
                    uint8_t *dst = &bgra[static_cast<size_t>(y) * width * 4u];
                    for (uint32_t x = 0; x < width; ++x) { /* RGBA -> BGRA */
                        dst[x * 4 + 0] = row[x * 4 + 2];
                        dst[x * 4 + 1] = row[x * 4 + 1];
                        dst[x * 4 + 2] = row[x * 4 + 0];
                        dst[x * 4 + 3] = row[x * 4 + 3];
                    }
                }
                gs_stagesurface_unmap(stage);
                ok = true;
            }
        }
    }
    if (stage) gs_stagesurface_destroy(stage);
    if (tr) gs_texrender_destroy(tr);
    obs_leave_graphics();
    if (!ok)
        return false;

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok)
        return false;
    bool saved = false;
    {
        Gdiplus::Bitmap bmp(static_cast<INT>(width), static_cast<INT>(height),
                            static_cast<INT>(width * 4u), PixelFormat32bppARGB, bgra.data());
        CLSID clsid;
        if (pngEncoderClsid(&clsid)) {
            const std::wstring wpath = mhUtf8ToWide(utf8Path);
            saved = bmp.Save(wpath.c_str(), &clsid, nullptr) == Gdiplus::Ok;
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return saved;
}
