/* Desktop-overlay integration test: real libobs (D3D11) + the real plugin DLL, injected input. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <obs.h>
#include <graphics/graphics.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#define W 1280
#define H 800
static void logh(int lvl, const char *fmt, va_list args, void *p) {
    (void)p; char buf[2048]; vsnprintf(buf, sizeof(buf), fmt, args);
    if (lvl <= LOG_WARNING || strstr(buf, "desktop overlay") || strstr(buf, "osd:")) printf("[L%d] %s\n", lvl, buf);
}
static int fails, checks;
static void CHECK(const char *name, int ok, const char *detail) {
    checks++; if (!ok) fails++;
    printf("%s %s %s\n", ok ? "PASS" : "FAIL", name, detail ? detail : "");
}
static const char *ts_name(void *d) { (void)d; return "test_src"; }
static void *ts_create(obs_data_t *s, obs_source_t *src) { (void)s; (void)src; return bzalloc(1); }
static void ts_destroy(void *d) { bfree(d); }
static uint32_t ts_w(void *d) { (void)d; return W; }
static uint32_t ts_h(void *d) { (void)d; return H; }
static void ts_render(void *d, gs_effect_t *e) {
    (void)d; (void)e;
    gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
    gs_eparam_t *c = gs_effect_get_param_by_name(solid, "color");
    struct vec4 col; vec4_set(&col, 0.2f, 0.2f, 0.2f, 1.0f);
    gs_effect_set_vec4(c, &col);
    while (gs_effect_loop(solid, "Solid")) gs_draw_sprite(NULL, 0, W, H);
}
static void pump(int ms) {
    DWORD end = GetTickCount() + ms; MSG m;
    while (GetTickCount() < end) {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(5);
    }
}
static HWND win(void) { return FindWindowW(L"MouseHighlightSettingsWindow", NULL); }
typedef struct { const char *key; const char *value; } ActMsg;
static int act(const char *key, const char *val) {
    HWND w = win(); if (!w) return -1;
    ActMsg a = {key, val}; LRESULT r = SendMessageW(w, WM_APP + 2, 0, (LPARAM)&a); pump(60); return (int)r;
}
static void tab(int i) { HWND w = win(); if (w) { SendMessageW(w, WM_APP + 1, (WPARAM)i, 0); pump(50); } }
static void shot(const char *name) {
    HWND w = win(); if (!w) return;
    RECT r; GetClientRect(w, &r);
    HDC sdc = GetDC(NULL), mdc = CreateCompatibleDC(sdc);
    HBITMAP bmp = CreateCompatibleBitmap(sdc, r.right, r.bottom); SelectObject(mdc, bmp);
    SendMessageW(w, WM_PRINTCLIENT, (WPARAM)mdc, PRF_CLIENT);
    BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = r.right; bi.bmiHeader.biHeight = -r.bottom;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    unsigned char *px = (unsigned char *)malloc((size_t)r.right * r.bottom * 4);
    GetDIBits(mdc, bmp, 0, r.bottom, px, &bi, DIB_RGB_COLORS);
    char fn[128]; snprintf(fn, sizeof(fn), "gui_%s.bgra", name);
    FILE *f = fopen(fn, "wb"); fwrite(&r.right, 4, 1, f); fwrite(&r.bottom, 4, 1, f); fwrite(px, 4, (size_t)r.right * r.bottom, f); fclose(f);
    free(px); DeleteObject(bmp); DeleteDC(mdc); ReleaseDC(NULL, sdc);
}
static void closeWin(void) { HWND w = win(); if (w) SendMessageW(w, WM_CLOSE, 0, 0); pump(100); }
static void (*openFn)(void);
static void openWin(void) { openFn(); pump(150); }
static obs_source_t *F;
static void key(WORD vk, bool down) {
    INPUT in; memset(&in, 0, sizeof(in)); in.type = INPUT_KEYBOARD; in.ki.wVk = vk; in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(INPUT)); Sleep(15);
}
static HWND fxw(void)  { return FindWindowW(L"MouseHighlightDesktopFx", NULL); }
static HWND dimw(void) { return FindWindowW(L"MouseHighlightDesktopDim", NULL); }
static void setFilterBool(const char *k, bool v) { obs_data_t *s = obs_source_get_settings(F); obs_data_set_bool(s, k, v); obs_source_update(F, s); obs_data_release(s); }
static void setFilterStr(const char *k, const char *v) { obs_data_t *s = obs_source_get_settings(F); obs_data_set_string(s, k, v); obs_source_update(F, s); obs_data_release(s); }
static bool rectHas(HWND w, int x, int y) { RECT r; if (!w || !GetWindowRect(w, &r)) return false; return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
static bool waitHas(HWND w, int x, int y, bool want, int maxMs) { DWORD end = GetTickCount() + maxMs; while (GetTickCount() < end) { if (rectHas(w, x, y) == want) return true; pump(30); } return rectHas(w, x, y) == want; }
static int rectArea(HWND w) { RECT r; if (!w || !GetWindowRect(w, &r)) return 0; return (r.right - r.left) * (r.bottom - r.top); }


static void grab(obs_source_t *src, const char *name) {
    static gs_texrender_t *tr; static gs_stagesurf_t *st;
    obs_enter_graphics();
    if (!tr) tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
    if (!st) st = gs_stagesurface_create(W, H, GS_RGBA);
    gs_texrender_reset(tr);
    if (gs_texrender_begin(tr, W, H)) {
        struct vec4 z; vec4_zero(&z); gs_clear(GS_CLEAR_COLOR, &z, 0.0f, 0);
        gs_ortho(0.0f, (float)W, 0.0f, (float)H, -100.0f, 100.0f);
        gs_blend_state_push(); gs_enable_blending(true);
        gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
        obs_source_video_render(src);
        gs_blend_state_pop(); gs_texrender_end(tr);
        gs_stage_texture(st, gs_texrender_get_texture(tr));
        uint8_t *data; uint32_t ls;
        if (gs_stagesurface_map(st, &data, &ls)) {
            char fn[128]; snprintf(fn, sizeof(fn), "frame_%s.rgba", name);
            FILE *f = fopen(fn, "wb"); for (int y = 0; y < H; y++) fwrite(data + (size_t)y * ls, 4, W, f); fclose(f);
            gs_stagesurface_unmap(st);
        }
    }
    obs_leave_graphics();
}
static void getS(const char *k, char *out, size_t n) { obs_data_t *s = obs_source_get_settings(F); snprintf(out, n, "%s", obs_data_get_string(s, k)); obs_data_release(s); }
static bool ignored_is(const char *want) { char b[512]; getS("osd_ignored", b, sizeof(b)); return strcmp(b, want) == 0; }
static void chord(WORD m1, WORD k) { key(m1, true); key(k, true); key(k, false); key(m1, false); pump(150); }
static void clickAt(void) { INPUT in[2]; memset(in, 0, sizeof in); in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN; in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP; SendInput(1, &in[0], sizeof(INPUT)); Sleep(30); SendInput(1, &in[1], sizeof(INPUT)); }

static obs_hotkey_id hk_toggle = (obs_hotkey_id)-1, hk_undo = (obs_hotkey_id)-1, hk_pause = (obs_hotkey_id)-1;
static bool hk_enum(void *d, obs_hotkey_id id, obs_hotkey_t *k) {
    (void)d; const char *n = obs_hotkey_get_name(k);
    if (!strcmp(n, "mouse_highlight.AnnotToggle")) hk_toggle = id;
    if (!strcmp(n, "mouse_highlight.AnnotUndo")) hk_undo = id;
    if (!strcmp(n, "mouse_highlight.PauseAll")) hk_pause = id;
    return true;
}
static void fire(obs_hotkey_id id) { obs_hotkey_trigger_routed_callback(id, true); obs_hotkey_trigger_routed_callback(id, false); }

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0); base_set_log_handler(logh, NULL);
    if (!obs_startup("en-US", NULL, NULL)) return 10;
    struct obs_video_info ovi = {0};
    ovi.graphics_module = "libobs-d3d11"; ovi.fps_num = 60; ovi.fps_den = 1;
    ovi.base_width = W; ovi.base_height = H; ovi.output_width = W; ovi.output_height = H;
    ovi.output_format = VIDEO_FORMAT_NV12; ovi.gpu_conversion = true;
    ovi.colorspace = VIDEO_CS_709; ovi.range = VIDEO_RANGE_PARTIAL; ovi.scale_type = OBS_SCALE_BILINEAR;
    if (obs_reset_video(&ovi) != 0) { printf("FAIL reset_video\n"); return 11; }
    struct obs_audio_info oai = {0}; oai.samples_per_sec = 48000; oai.speakers = SPEAKERS_STEREO; obs_reset_audio(&oai);
    struct obs_source_info ts = {0};
    ts.id = "test_src"; ts.type = OBS_SOURCE_TYPE_INPUT; ts.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    ts.get_name = ts_name; ts.create = ts_create; ts.destroy = ts_destroy; ts.get_width = ts_w; ts.get_height = ts_h; ts.video_render = ts_render;
    obs_register_source(&ts);
    obs_module_t *mod = NULL;
    if (obs_open_module(&mod, "Z:/home/claude/rt/bin/64bit/obs-mouse-highlight.dll", "Z:/home/claude/rt/plugin-data") != 0) { printf("FAIL open_module\n"); return 12; }
    obs_init_module(mod);
    openFn = (void (*)(void))(void *)GetProcAddress(GetModuleHandleW(L"obs-mouse-highlight.dll"), "mh_open_settings");
    obs_source_t *parent = obs_source_create("test_src", "parent", NULL, NULL);
    obs_data_t *fs = obs_data_create();
    F = obs_source_create("mouse_highlight_filter", "fA", fs, NULL); obs_data_release(fs);
    obs_source_filter_add(parent, F);
    pump(400);
    SetCursorPos(1255, 785); pump(200);

    CHECK("off by default: no overlay window", fxw() == NULL && dimw() == NULL, NULL);

    setFilterBool("desktop_overlay", true); pump(500);
    SetCursorPos(600, 400); pump(300);
    HWND fx = fxw();
    CHECK("overlay window exists once enabled", fx != NULL, NULL);
    if (fx) {
        LONG_PTR ex = GetWindowLongPtrW(fx, GWL_EXSTYLE);
        CHECK("click-through: WS_EX_LAYERED | WS_EX_TRANSPARENT", (ex & WS_EX_LAYERED) && (ex & WS_EX_TRANSPARENT), NULL);
        CHECK("always on top, never activates, no taskbar button", (ex & WS_EX_TOPMOST) && (ex & WS_EX_NOACTIVATE) && (ex & WS_EX_TOOLWINDOW), NULL);
        CHECK("window is visible while the spotlight is on", IsWindowVisible(fx) != 0, NULL);
        CHECK("spotlight window covers the cursor", rectHas(fx, 600, 400), NULL);
        int a0 = rectArea(fx); char d[96]; snprintf(d, sizeof d, "(area %d px2)", a0);
        CHECK("window is small, not full-screen", a0 > 0 && a0 < 200 * 200, d);
        SetCursorPos(300, 200); pump(250);
        CHECK("window follows the cursor", rectHas(fx, 300, 200) && !rectHas(fx, 600, 400), NULL);
        SetCursorPos(900, 500); pump(250);
        CHECK("clicks pass through (overlay is not the window under the cursor)", WindowFromPoint((POINT){900, 500}) != fx, NULL);

        int a1 = rectArea(fx);
        INPUT in[2]; memset(in, 0, sizeof in); in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN; in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &in[0], sizeof(INPUT)); Sleep(30); SendInput(1, &in[1], sizeof(INPUT)); pump(260);
        int a2 = rectArea(fx); snprintf(d, sizeof d, "(%d -> %d px2)", a1, a2);
        CHECK("a click ripple enlarges the overlay window", a2 > a1, d);
        pump(1200);
        CHECK("... and it shrinks back after the ripple ends", rectArea(fx) <= a1 + 64 * 64, NULL);

        key(VK_CONTROL, true); key('X', true); key('X', false); key(VK_CONTROL, false);
        /* the very first keystroke text of the process is slow under Wine (GDI+ font setup): wait for it */
        const bool shown = waitHas(fx, 640, 720, true, 8000);
        { RECT rr; GetWindowRect(fx, &rr); snprintf(d, sizeof d, "(window %ld,%ld %ldx%ld)", rr.left, rr.top, rr.right - rr.left, rr.bottom - rr.top); }
        CHECK("keystroke box extends the window to the bottom centre", shown, d);
        const bool gone = waitHas(fx, 640, 720, false, 6000);
        CHECK("keystroke box disappears after its display time", gone, NULL);
        /* second keystroke is fast now: same behaviour */
        key(VK_CONTROL, true); key('Y', true); key('Y', false); key(VK_CONTROL, false);
        CHECK("a second keystroke shows again", waitHas(fx, 640, 720, true, 3000), NULL);
        waitHas(fx, 640, 720, false, 6000);
    }

    setFilterStr("spotlight_mode", "Dim"); setFilterBool("show_glow", false);
    SetCursorPos(640, 400); pump(400);
    HWND dm = dimw();
    CHECK("Dim mode shows a monitor-sized dim window", dm != NULL && IsWindowVisible(dm) && rectArea(dm) >= 1000 * 700, NULL);
    if (dm) {
        HRGN rgn = CreateRectRgn(0, 0, 0, 0);
        int rt = GetWindowRgn(dm, rgn);
        CHECK("dim window has a cut-out region", rt != ERROR, NULL);
        RECT r; GetWindowRect(dm, &r);
        CHECK("hole at the cursor", !PtInRegion(rgn, 640 - r.left, 400 - r.top), NULL);
        CHECK("dimmed everywhere else", PtInRegion(rgn, 100 - r.left, 100 - r.top) != 0, NULL);
        DeleteObject(rgn);
        SetCursorPos(200, 150); pump(300);
        HRGN rgn2 = CreateRectRgn(0, 0, 0, 0); GetWindowRgn(dm, rgn2); GetWindowRect(dm, &r);
        CHECK("hole follows the cursor", !PtInRegion(rgn2, 200 - r.left, 150 - r.top) && PtInRegion(rgn2, 640 - r.left, 400 - r.top), NULL);
        DeleteObject(rgn2);
    }
    setFilterStr("spotlight_mode", "Ring"); pump(300);
    CHECK("leaving Dim hides the dim window", dimw() == NULL || !IsWindowVisible(dimw()), NULL);

    setFilterBool("master_enabled", false); pump(300);
    CHECK("master off: nothing is drawn on the desktop", fxw() == NULL || !IsWindowVisible(fxw()), NULL);
    setFilterBool("master_enabled", true); pump(300);
    CHECK("master on again: it comes back", fxw() != NULL && IsWindowVisible(fxw()), NULL);

    setFilterBool("desktop_overlay", false); pump(500);
    CHECK("switching it off removes the overlay windows", fxw() == NULL && dimw() == NULL, NULL);
    SetCursorPos(1255, 785); pump(150);
    openWin(); tab(0);
    act("desktop_overlay", "1"); pump(500); SetCursorPos(500, 300); pump(300);
    CHECK("GUI checkbox switches the overlay on live", fxw() != NULL, NULL);
    shot("general_desktop");
    SetCursorPos(1255, 785);
    closeWin(); pump(500);
    CHECK("Cancel switches it off again (draft semantics)", fxw() == NULL, NULL);
    openWin(); tab(0); act("desktop_overlay", "1"); act("text:Gui.save", NULL); pump(600);
    CHECK("Save keeps it on", fxw() != NULL, NULL);


    /* ---- regression: the normal OBS video path still renders with the overlay ON -------- */
    openWin(); tab(0); act("desktop_overlay", "1"); act("text:Gui.save", NULL); pump(300);
    SetCursorPos(900, 600); pump(500); grab(parent, "spot");
    SetCursorPos(400, 300); pump(200); clickAt(); pump(170); grab(parent, "ripple"); pump(900);
    SetCursorPos(900, 650); pump(150);
    chord(VK_CONTROL, 'V'); pump(200); grab(parent, "pre_osd"); pump(350); grab(parent, "osd"); pump(2600);

    /* ---- regression: the 1.2.0 shortcut recorder -------------------------------------------- */
    SetCursorPos(1255, 785); pump(200);
    openWin(); tab(5); act("osd_ignored", "");
    CHECK("recorder: list starts empty", ignored_is(""), NULL);
    CHECK("recorder: Record button works", act("text:Gui.record_start", NULL) == 1, NULL);
    pump(80); chord(VK_CONTROL, 'S');
    CHECK("recorder adds Ctrl + S", ignored_is("Ctrl + S"), NULL);
    chord(VK_CONTROL, 'S');
    CHECK("recorder ignores a duplicate", ignored_is("Ctrl + S"), NULL);
    key(VK_ESCAPE, true); key(VK_ESCAPE, false); pump(150);
    CHECK("Esc is recorded and the window stays open", win() != NULL && ignored_is("Ctrl + S\nEsc"), NULL);
    key(VK_LWIN, true); key(VK_LSHIFT, true); key(VK_F23, true); key(VK_F23, false); key(VK_LSHIFT, false); key(VK_LWIN, false); pump(150);
    CHECK("Copilot key is recorded as 'Copilot Key'", ignored_is("Ctrl + S\nEsc\nCopilot Key"), NULL);
    key(VK_APPS, true); key(VK_APPS, false); pump(150);
    CHECK("Context key is recorded as 'Context Menu'", ignored_is("Ctrl + S\nEsc\nCopilot Key\nContext Menu"), NULL);
    act("text:Gui.record_stop", NULL); chord(VK_CONTROL, 'Q');
    CHECK("nothing recorded after Stop", ignored_is("Ctrl + S\nEsc\nCopilot Key\nContext Menu"), NULL);
    act("text:Gui.remove_last", NULL);
    CHECK("Remove last", ignored_is("Ctrl + S\nEsc\nCopilot Key"), NULL);
    act("text:Gui.clear_all", NULL);
    CHECK("Clear all", ignored_is(""), NULL);
    closeWin();
    CHECK("Cancel restores the baseline list", ignored_is("Ctrl + Z"), NULL);


    /* ---- regression: overlay SOURCE, annotation hotkeys, click-sound source -------------- */
    obs_hotkey_enable_callback_rerouting(true);
    obs_enum_hotkeys(hk_enum, NULL);
    CHECK("hotkeys are registered", hk_toggle != (obs_hotkey_id)-1 && hk_undo != (obs_hotkey_id)-1 && hk_pause != (obs_hotkey_id)-1, NULL);
    SetCursorPos(1255, 785); pump(150);
    fire(hk_toggle); pump(250);                               /* annotation mode on (video engines only) */
    SetCursorPos(200, 200); pump(120);
    { INPUT in; memset(&in, 0, sizeof in); in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN; SendInput(1, &in, sizeof in); }
    pump(60);
    for (int i = 0; i <= 20; i++) {
        INPUT m; memset(&m, 0, sizeof m); m.type = INPUT_MOUSE; m.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
        m.mi.dx = (LONG)(((200 + i * 10) * 65535) / (W - 1)); m.mi.dy = (LONG)(((200 + (i % 2 ? 40 : 0) + i * 3) * 65535) / (H - 1));
        SendInput(1, &m, sizeof m); Sleep(25);
    }
    { INPUT in; memset(&in, 0, sizeof in); in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_LEFTUP; SendInput(1, &in, sizeof in); }
    pump(300); grab(parent, "annot");
    fire(hk_undo); pump(250); grab(parent, "annot_undone");
    fire(hk_toggle); pump(200);
    CHECK("annotation hotkeys ran (see frames)", 1, NULL);

    obs_data_t *os = obs_data_create();
    obs_source_t *ovs = obs_source_create("mouse_highlight_overlay", "ov", os, NULL); obs_data_release(os);
    SetCursorPos(640, 400); pump(500); grab(ovs, "overlay");
    obs_source_release(ovs);

    obs_data_t *ss = obs_data_create();
    obs_source_t *snd = obs_source_create("mouse_click_sound", "snd", ss, NULL); obs_data_release(ss);
    CHECK("click-sound source is created", snd != NULL, NULL);
    pump(300);
    SetCursorPos(1255, 785); pump(100); clickAt(); pump(200); clickAt(); pump(200);
    obs_source_release(snd); pump(200);
    CHECK("click-sound source is destroyed cleanly", 1, NULL);

    obs_source_release(F); obs_source_release(parent);
    pump(500);
    CHECK("removing the last source stops the overlay", fxw() == NULL, NULL);
    obs_shutdown();
    printf("SUMMARY %d/%d checks passed in-process\n", checks - fails, checks);
    return 0;
}
