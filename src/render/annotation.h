/*
 * src/render/annotation.h
 * On-screen annotation (drawn INTO the OBS output, never onto the desktop).
 *
 * Tools: Pen, Highlighter, Line, Arrow, Rect, Ellipse.  Undo / redo / clear.
 * Committed shapes are cached in a gs_texrender; the shape being drawn is
 * rendered live on top.  PNG export renders the filtered source (so it already
 * contains the annotations) and writes it with correct channel order.
 *
 * Thread ownership:
 *   Graphics thread : initGpu(), destroyGpu(), render()
 *   Any thread      : everything else (guarded by _mtx)
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include <obs.h>
#include <graphics/graphics.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

enum class AnnotationTool : uint8_t {
    Pen         = 0,
    Highlighter = 1,
    Line        = 2,
    Arrow       = 3,
    Rect        = 4,
    Ellipse     = 5,
};

AnnotationTool annotationToolFromString(const char *s);
const char    *annotationToolToString(AnnotationTool t);

struct AnnotationPoint {
    float x;
    float y;
};

struct AnnotationShape {
    AnnotationTool tool{AnnotationTool::Pen};
    uint32_t       color{0xFF0000};   /* 0xRRGGBB */
    float          strokeWidth{4.0f};
    float          opacity{1.0f};
    std::vector<AnnotationPoint> points;
};

class AnnotationManager {
public:
    AnnotationManager();
    ~AnnotationManager();

    /* Graphics context required. */
    void initGpu();
    void destroyGpu();
    void render(uint32_t width, uint32_t height);

    bool isActive() const;
    void setActive(bool active);
    void toggleActive() { setActive(!isActive()); }
    void cancelCurrent();

    void setTool(AnnotationTool tool);
    AnnotationTool getTool() const;
    void setColor(uint32_t rgb);
    void setStrokeWidth(float width);
    float getStrokeWidth() const;
    void setOpacity(float opacity);

    void undo();
    void redo();
    void clear();
    size_t shapeCount() const;

    /* Source-local pixel coordinates. */
    void onMouseDown(float x, float y);
    void onMouseMove(float x, float y);
    void onMouseUp(float x, float y);

    /* Render `source` (with its filters, i.e. including annotations) into a
     * w x h image and save it as PNG.  Acquires the graphics context itself;
     * never call from inside a render callback. */
    static bool saveSourceToPng(obs_source_t *source, const std::string &utf8Path,
                                uint32_t width, uint32_t height);

private:
    void drawShape(const AnnotationShape &s, bool linear);
    void rebuildCache(uint32_t w, uint32_t h);

    mutable std::mutex           _mtx;
    bool                         _active{false};
    AnnotationTool               _tool{AnnotationTool::Pen};
    uint32_t                     _color{0xFF0000};
    float                        _stroke{4.0f};
    float                        _opacity{1.0f};

    bool                         _drawing{false};
    AnnotationShape              _current;
    std::vector<AnnotationShape> _shapes;
    std::vector<AnnotationShape> _redo;

    gs_texrender_t              *_cache{nullptr};
    bool                         _dirty{true};
    uint32_t                     _cw{0}, _ch{0};
};
