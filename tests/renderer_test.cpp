#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::min; using std::max;
#include <gdiplus.h>
#include <cstdio>
#include <cmath>
#include <vector>
#include "/home/claude/work/src/desktop/desktop_renderer.h"
static int fails = 0, n = 0;
static void CHECK(const char *name, bool ok, const char *d = "") { ++n; if (!ok) ++fails; printf("%s %s %s\n", ok ? "PASS" : "FAIL", name, d); }
struct Px { int b, g, r, a; };
static Px at(const std::vector<uint8_t> &buf, int w, int x, int y) { const uint8_t *p = &buf[((size_t)y * w + x) * 4]; return {p[0], p[1], p[2], p[3]}; }
static bool near_(int a, int b, int t) { return std::abs(a - b) <= t; }
int main() {
    Gdiplus::GdiplusStartupInput in; ULONG_PTR tok; Gdiplus::GdiplusStartup(&tok, &in, nullptr);
    const int W = 400, H = 300; std::vector<uint8_t> buf((size_t)W * H * 4); char d[160];
    { DesktopVisual v; v.vw = 1920; v.vh = 1080; CHECK("empty state has empty bounds", DesktopRenderer::bounds(v).empty()); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080;
      v.spot.visible = true; v.spot.mode = 0; v.spot.x = 200; v.spot.y = 150; v.spot.diameter = 52; v.spot.ringWidth = 10;
      v.spot.opacity = 0.6f; v.spot.r = 1; v.spot.g = 1; v.spot.b = 0;
      auto bb = DesktopRenderer::bounds(v);
      CHECK("ring bounds contain the spotlight and are small", !bb.empty() && bb.l <= 174 && bb.r >= 226 && (bb.r - bb.l) < 100);
      CHECK("draw succeeds", DesktopRenderer::draw(buf.data(), W, H, 0, 0, v));
      Px ringPx = at(buf, W, 200, 171), hole = at(buf, W, 200, 150), outside = at(buf, W, 200, 190);
      snprintf(d, sizeof d, "(B%d G%d R%d A%d)", ringPx.b, ringPx.g, ringPx.r, ringPx.a);
      CHECK("ring pixel: yellow at 60 % opacity, premultiplied", near_(ringPx.r, 153, 6) && near_(ringPx.g, 153, 6) && ringPx.b <= 3 && near_(ringPx.a, 153, 6), d);
      CHECK("centre of the ring is transparent", hole.a == 0);
      CHECK("outside the ring is transparent", outside.a == 0); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080;
      v.spot.visible = true; v.spot.mode = 1; v.spot.x = 1000; v.spot.y = 700; v.spot.diameter = 60; v.spot.opacity = 1.0f; v.spot.r = 1; v.spot.g = 0; v.spot.b = 0;
      auto bb = DesktopRenderer::bounds(v);
      DesktopRenderer::draw(buf.data(), W, H, bb.l, bb.t, v);
      Px c = at(buf, W, 1000 - bb.l, 700 - bb.t);
      CHECK("window-origin offset: filled disc lands on the cursor", c.r >= 250 && c.g <= 3 && c.a >= 250); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080;
      DVRipple r; r.x = 200; r.y = 150; r.age = 0.25f; r.duration = 0.5f; r.diamStart = 20; r.diamEnd = 120; r.lineWidth = 4;
      r.alphaStart = 1; r.alphaEnd = 0.2f; r.r = 1; r.g = 0; r.b = 0; r.easeOut = false; v.ripples.push_back(r);
      DesktopRenderer::draw(buf.data(), W, H, 0, 0, v);
      Px onRing = at(buf, W, 235, 150), inner = at(buf, W, 210, 150), outer = at(buf, W, 260, 150);
      snprintf(d, sizeof d, "(R%d A%d)", onRing.r, onRing.a);
      CHECK("ripple ring sits at the interpolated radius with interpolated alpha", onRing.r >= 130 && onRing.a >= 130 && onRing.g <= 3, d);
      CHECK("ripple is hollow inside and empty outside", inner.a == 0 && outer.a == 0); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080;
      DVRipple r; r.x = 200; r.y = 150; r.age = 0.0f; r.duration = 1; r.diamStart = 100; r.diamEnd = 100; r.lineWidth = 6;
      r.alphaStart = 1; r.alphaEnd = 1; r.filled = true; r.doubleRing = true; r.easeOut = false; r.r = 0; r.g = 1; r.b = 0; v.ripples.push_back(r);
      DesktopRenderer::draw(buf.data(), W, H, 0, 0, v);
      CHECK("filled ripple tints the interior", at(buf, W, 200, 170).a > 40);
      CHECK("double ring draws the second ring at 60 % radius", at(buf, W, 230, 150).a > 40); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080; std::vector<uint8_t> bmp(100 * 40 * 4);
      for (size_t i = 0; i < bmp.size(); i += 4) { bmp[i] = 46; bmp[i + 1] = 26; bmp[i + 2] = 26; bmp[i + 3] = 255; }
      v.osd.visible = true; v.osd.bgra = bmp.data(); v.osd.w = 100; v.osd.h = 40; v.osd.alpha = 0.5f; v.osd.x = 50; v.osd.y = 200;
      auto bb = DesktopRenderer::bounds(v);
      CHECK("OSD bounds equal the box", bb.l == 50 && bb.t == 200 && bb.r == 150 && bb.b == 240);
      DesktopRenderer::draw(buf.data(), W, H, 0, 0, v);
      Px p = at(buf, W, 100, 220); snprintf(d, sizeof d, "(B%d R%d A%d)", p.b, p.r, p.a);
      CHECK("OSD blit honours the fade alpha (50 %)", near_(p.a, 128, 4), d);
      CHECK("OSD outside the box stays transparent", at(buf, W, 40, 220).a == 0 && at(buf, W, 160, 220).a == 0); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080; std::vector<uint8_t> bmp(16 * 16 * 4, 255);
      v.osd.visible = true; v.osd.bgra = bmp.data(); v.osd.w = 16; v.osd.h = 16; v.osd.alpha = 0.0f;
      CHECK("fully faded OSD contributes no bounds", DesktopRenderer::bounds(v).empty()); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080;
      v.spot.visible = true; v.spot.mode = 2; v.spot.x = 200; v.spot.y = 150; v.spot.diameter = 80; v.spot.opacity = 1; v.spot.r = 1; v.spot.g = 1; v.spot.b = 1;
      DesktopRenderer::draw(buf.data(), W, H, 0, 0, v);
      CHECK("crosshair draws its arms", at(buf, W, 220, 150).a > 100 && at(buf, W, 200, 170).a > 100);
      CHECK("crosshair leaves the corners empty", at(buf, W, 220, 170).a == 0); }
    { DesktopVisual v; v.vw = 1920; v.vh = 1080; v.spot.visible = true; v.spot.mode = 3; v.spot.x = 200; v.spot.y = 150;
      CHECK("Dim mode is not drawn by this renderer (separate window)", DesktopRenderer::bounds(v).empty()); }
    { DesktopVisual v; v.vw = 300; v.vh = 200; v.spot.visible = true; v.spot.mode = 1; v.spot.x = 5; v.spot.y = 5; v.spot.diameter = 100;
      auto bb = DesktopRenderer::bounds(v);
      CHECK("bounds are clamped to the virtual screen", bb.l == 0 && bb.t == 0 && bb.r <= 300 && bb.b <= 200); }
    Gdiplus::GdiplusShutdown(tok);
    printf("\nSUMMARY %d/%d\n", n - fails, n);
    return fails ? 1 : 0;
}
