# Mouse Highlight for OBS Studio

**Cursor spotlight, click ripples, keystroke display, click sounds and on-screen annotation for screen recordings and live streams. Drawn inside OBS (so viewers see it), and optionally on your own screen too (so you see it while you work).**

| | |
|---|---|
| **Version** | 1.0.0 |
| **Platform** | Windows 10 (2004+) / Windows 11, x64 |
| **OBS Studio** | Built against 32.2.2. Runs on 32.x and has been reported working on 33.0.1 |
| **License** | GPL-2.0-or-later (see [License](#license--credits) for one open item) |
| **Language** | C++17, GDI+, Win32, OBS libobs API. Optional Qt 6 dock |

![Settings window, General tab](docs/images/settings-general.png)

---

## Contents

1. [What it does](#what-it-does)
2. [Quick start](#quick-start)
3. [Installation](#installation)
4. [Using the plugin](#using-the-plugin)
   - [The pieces](#the-pieces) · [Settings window](#the-settings-window-tools-menu) · [Desktop overlay](#desktop-overlay-see-the-effects-on-your-own-screen) · [Spotlight](#spotlight) · [Click ripples](#click-ripples) · [Click sound](#click-sound) · [Keystroke display](#keystroke-display) · [Annotation](#annotation) · [Presets](#presets) · [Hotkeys](#hotkeys) · [Export / import](#export--import)
5. [Privacy and safety](#privacy-and-safety)
6. [Troubleshooting](#troubleshooting)
7. [Compatibility and limits](#compatibility-and-limits)
8. [How it works](#how-it-works)
9. [Building from source](#building-from-source)
10. [Testing and verification status](#testing-and-verification-status)
11. [Project layout](#project-layout)
12. [Changelog](#changelog)
13. [License and credits](#license--credits)

---

## What it does

When you record a tutorial or stream your screen, viewers can lose track of the cursor, miss clicks and have no idea which shortcut you just pressed. Mouse Highlight fixes that:

- **Spotlight** around the cursor: ring, filled disc, crosshair, or *Dim* (darkens everything except a hole around the cursor).
- **Click ripples**: separate look for left, right and middle button, up to 8 at once.
- **Keystroke display**: shows `Ctrl + Shift + P`, `F5`, `Copilot Key`, or every key you type, with fade, history and repeat counter.
- **Click sounds**: your own WAV or a built-in click, with per-button volume. A new click always restarts the sound.
- **Annotation**: draw on the screen with pen, highlighter, line, arrow, rectangle or ellipse. Undo, redo, clear, save PNG.
- **Desktop overlay**: the same effects drawn on your **real screen** while you work, hidden from OBS's capture so viewers still see them exactly once.
- A dark **settings window** in the **Tools** menu with live preview, Apply / Save / Cancel, presets, and export/import.

Everything is drawn by OBS itself, so it works with every capture type and appears in both recordings and live streams.

> **Background.** This is a native OBS port of an AutoHotkey tool (*mouse-cursor-highlight-windows*). The AutoHotkey version draws on the desktop only; this plugin draws into the OBS video, and can also draw on the desktop.

---

## Quick start

1. [Install](#installation) the plugin and restart OBS.
2. Add a **Display Capture** source (if you don't have one).
3. Open **Tools → Mouse Highlight Settings…**
4. On the **General** tab, pick your Display Capture and click **Add Mouse Highlight filter to this source**.
5. (Optional) Click **Add Mouse Click Sound to the current scene** for click sounds.
6. (Optional) Tick **Also show on my screen (desktop overlay)** to see the effects yourself while you work.
7. Adjust the tabs. Everything updates live. Press **Apply** to keep your changes.

Move the mouse and click: you should see the spotlight and ripples in the OBS preview.

---

## Installation

OBS 33 changed where third-party plugins live. **Use the new layout** if you can; the legacy one is only for older setups and **stops loading in OBS 34**.

### Recommended: new layout (OBS 33 and newer)

Extract `obs-mouse-highlight-1.0.0.zip` into `C:\ProgramData\obs-studio\plugins\` (a hidden folder; create `plugins` if it doesn't exist). You should end up with:

```
C:\ProgramData\obs-studio\plugins\obs-mouse-highlight\obs-mouse-highlight.dll
C:\ProgramData\obs-studio\plugins\obs-mouse-highlight\data\effects\mouse_highlight.effect
C:\ProgramData\obs-studio\plugins\obs-mouse-highlight\data\locale\en-US.ini
C:\ProgramData\obs-studio\plugins\obs-mouse-highlight\data\MouseClickSound.wav
```

If you see a doubled `obs-mouse-highlight\obs-mouse-highlight\` folder, move the inner one up one level.

**Portable OBS:** use a `plugins` folder at the OBS root instead (for example `G:\portable\obs-studio\plugins\obs-mouse-highlight\`). ProgramData is ignored in portable mode.

### Legacy layout (OBS 32.x, and OBS 33 until 34)

Use the same `obs-mouse-highlight-1.0.0.zip`. Extract it to a temporary folder, then copy the DLL into `obs-plugins\64bit\` and the contents of its `data` folder into `data\obs-plugins\obs-mouse-highlight\`, so that you end up with:

```
C:\Program Files\obs-studio\obs-plugins\64bit\obs-mouse-highlight.dll
C:\Program Files\obs-studio\data\obs-plugins\obs-mouse-highlight\locale\en-US.ini
C:\Program Files\obs-studio\data\obs-plugins\obs-mouse-highlight\effects\mouse_highlight.effect
C:\Program Files\obs-studio\data\obs-plugins\obs-mouse-highlight\MouseClickSound.wav
```

### Rules that avoid problems

- **All four files are required.** The DLL, the **locale** file (menu and window text; without it you see raw key names), the shader in `effects\`, and the default click sound.
- **Install only one copy.** A second copy refuses to install a second set of input hooks (it logs a warning) and click/key effects won't work in it. When moving from legacy to new, **delete the old files first**.
- **Update the locale file whenever you update the DLL.**
- **Your settings carry over.** They are stored in your OBS scene collection, not in the plugin folder.

### Verify the install

After restarting OBS, open **Help → Log Files → View Current Log** and look for:

```
[mouse-highlight] loaded (version 1.0.0)
[mouse-highlight] input hooks installed
```

You should also see **Tools → Mouse Highlight Settings…**.

### Uninstall

Close OBS and delete the files listed above (and the `obs-mouse-highlight` folder). Any filters you added will simply show as missing.

---

## Using the plugin

### The pieces

| Piece | Where it appears in OBS | What it is |
|---|---|---|
| **Settings window** | *Tools → Mouse Highlight Settings…* | Separate dark window with tabs, live preview, Apply / Save / Cancel |
| **Mouse Highlight** (video filter) | *Filters → +* on a Display Capture | Draws the effects on top of the capture |
| **Mouse Highlight Overlay** (video source) | *Sources → +* | A transparent source covering one monitor. Use it when you can't add a filter |
| **Mouse Click Sound** (audio source) | *Sources → +* | Plays a click for each mouse-button press |
| **Dock** (Qt build only) | *Docks* | Module toggles, presets, annotation controls |
| **Hotkeys** | *Settings → Hotkeys* | Entries starting with "Mouse Highlight" |

The same options are also available per source in OBS's normal **Properties** and **Filters** dialogs.

### The settings window (Tools menu)

Tabs: **General · Spotlight · Ripple · Sound · Keystrokes · Ignored · Annotation · Presets · About**.

- **Changes are live.** The OBS preview updates while you edit. Sliders also play a sample ripple, keystroke box or click sound so you can judge the result.
- **Apply** keeps the changes and saves. **Save** is Apply + close.
- **Cancel**, `Esc`, or closing the window restores everything exactly as it was when you opened it (or at your last Apply).
- **Reset Defaults** and presets only change the *draft*. Nothing is kept until you Apply or Save.
- Settings apply to **every** Mouse Highlight filter, overlay and sound source at once.
- The **General** tab can add or remove the filter on your Display Capture and add the click-sound source to the current scene.

### Desktop overlay: see the effects on your own screen

By default the effects live **inside the OBS video**: you see them in the OBS preview, the recording and the stream, but your real desktop shows nothing. Tick **Also show on my screen (desktop overlay)** (General tab, or the filter's Properties) to draw the spotlight, click ripples and keystroke box on your real screen too, on every monitor.

- The overlay is **click-through, always on top, and never takes focus**.
- It is **hidden from OBS screen capture** (Windows 10 2004 / Windows 11), so viewers still get the effects once, drawn into the video by the filter. **Keep the filter on your Display Capture**; without it viewers won't see the effects at all.
- If Windows cannot hide the overlay, the log says so (`cannot hide the overlay from screen capture`) and the effects may appear twice in the video.
- It mirrors the settings of the source that enabled it.
- Limits: no annotation drawing on the desktop (annotation is drawn into the video only); the *Dim* style has a hard-edged hole on the desktop; drawing uses a few percent of one CPU core while the mouse moves.

### Spotlight

| Option | Notes |
|---|---|
| **Style** | Ring, Filled disc, Crosshair, or Dim (darkens everything except a soft hole) |
| Color, opacity, diameter, ring width, edge softness, dim strength | Live sliders |
| **Glow** | Optional soft glow around the ring |
| **Hold-to-show key** | Spotlight appears only while a key is held: Ctrl, Alt, Shift, Win, CapsLock, Right Ctrl, Right Alt, Space, F9–F12 |
| **Hide when idle** | Hides after N seconds without mouse movement |
| **Color while a button is held** | Changes color while any mouse button is down |

### Click ripples

Separate settings for **left, right and middle** buttons: color, start/end opacity, start/end diameter, line width, duration, animation curve (linear or ease-out), filled center, double ring. Up to 8 ripples can be on screen at once.

### Click sound

- Master switch, plus per-button on/off and volume (0–100 %).
- Use your own **WAV** (8/16/24/32-bit PCM or 32-bit float, mono or stereo) or leave it empty for the built-in click.
- **A new click restarts the sound** instead of layering it.
- Needs a **Mouse Click Sound** source in OBS (one click on the General tab adds it).

### Keystroke display

- **Show**: *Shortcuts only* (Ctrl/Alt/Win combos, F-keys, Esc, Print Screen, Insert, Delete, Context key) or *All keys*.
- Mouse clicks with modifiers (`Ctrl + Left Click`), repeat counter (`Ctrl + C ×3`), history of recent keys.
- Look: font, size, bold, text/background color, background opacity, corner radius, shadow, fade-in, display time.
- Position: 9 presets (top-left … bottom-right), horizontal/vertical anchor, X/Y offset, minimum size.
- **Hide in apps**: program names (comma-separated, e.g. `keepass, 1password`) for which keys are never shown.
- **Ignored shortcuts** (own tab): shortcuts that are never shown. Press **● Record shortcuts**, press the keys, press **■ Stop recording**. **Remove last** and **Clear all** edit the list; you can also type one per line. It records anything the display can show, including `F5`, `Alt + Tab` and `Ctrl + Left Click` (mouse clicks count only with Ctrl/Alt/Shift/Win held). Matching ignores spaces and capital letters.
- **Special keys**:
  - The **Copilot key** (sent by Windows as `Shift + Win + F23`) is shown as **Copilot Key**.
  - If you remap it to **Right Ctrl** it behaves as Ctrl and shows `Ctrl + <next key>`.
  - If you remap it to the **Context key** it shows **Context Menu**.

### Annotation

Tools: **Pen, Highlighter, Line, Arrow, Rectangle, Ellipse**, with color, width and opacity.

- Turn annotation mode on with a hotkey, the dock, or the **Annotation** tab.
- While it is on, drag with the **left mouse button** to draw. **The click is captured** (it does not reach the app underneath). `Esc` leaves the mode; `Ctrl+Z` / `Ctrl+Y` undo / redo.
- Drawings appear **in the video**, not on your desktop.
- **Save PNG** writes the annotated frame to `Pictures\OBS Mouse Highlight\`.
- **Fail-safe:** if OBS stops rendering, click capture is released again automatically after about 1.5 seconds.

### Presets

**Presentation**, **Tutorial / recording**, **Minimal**, **High contrast**. A preset replaces spotlight, ripple and keystroke settings *in the draft*; Cancel undoes it.

### Hotkeys

Set in OBS: **Settings → Hotkeys**, entries starting with "Mouse Highlight":

pause/resume everything · toggle spotlight · toggle click ripples · toggle keystroke display · annotation on/off · annotation undo · redo · clear · save PNG.

Bindings are stored with the scene collection.

### Export / import

**Export…** writes all settings to a JSON file; **Import…** loads one into the draft (press Apply to keep). Useful for backups and moving between machines.

---

## Privacy and safety

- **The plugin reads global keyboard and mouse input** (Windows low-level hooks) so it can show keystrokes and clicks while any app is focused. Input is processed **in memory only**: nothing is stored, logged, or sent over the network. There is no telemetry and no network code.
- **Anything the keystroke display shows is visible to your viewers.** Use *Shortcuts only* (the default), the **Hide in apps** list (password managers, banking apps) and the **Ignored** list. **Password fields cannot be detected reliably**; list the programs instead.
- Keys sent by software (on-screen keyboards, remote-control tools) are ignored by default. Start OBS with the environment variable `OBS_MOUSE_HIGHLIGHT_ACCEPT_INJECTED=1` to show them.
- Input from windows running **as Administrator** is only seen if OBS also runs as Administrator.
- During annotation mode the left mouse button is captured. The fail-safe above and `Esc` always release it.

---

## Troubleshooting

| Symptom | Likely cause and fix |
|---|---|
| No **Tools → Mouse Highlight Settings…** entry | Plugin not loaded. Check the log for `[mouse-highlight] loaded`. Make sure the DLL is in the right folder for your layout and OBS is restarted |
| Menu/window show raw names like `ToolsMenu` or `Gui.tab_general` | `en-US.ini` is missing or outdated. Copy the one that matches your DLL into the plugin's `locale` folder |
| Effects work but no sound | Add the **Mouse Click Sound** source (General tab) and check **Play click sounds** on the Sound tab and the source's volume in the OBS Audio Mixer |
| Click/key effects don't work, log says *another copy of the plugin owns the input hooks* | Two copies are installed (for example legacy and new). Remove one |
| Nothing is drawn in the video | The filter must be on the **Display Capture** (or add the **Overlay** source). Check *Enable all effects* and the **Monitor** setting |
| Effects in the wrong place on a multi-monitor setup | Choose the monitor explicitly (General → Monitor). With *Auto*, the filter follows the Display Capture's own monitor |
| Effects only visible in the OBS preview, not on my screen | Tick **Also show on my screen (desktop overlay)** |
| Effects appear **twice** in the video | Windows could not hide the overlay from capture (log warning). Turn the desktop overlay off, or use Windows 10 2004+/11 |
| Keystrokes missing for an Administrator app | Run OBS as Administrator |
| Keystrokes from an on-screen keyboard are missing | Set `OBS_MOUSE_HIGHLIGHT_ACCEPT_INJECTED=1` |
| Recorded shortcut doesn't match | Names come from the same code as the display (`Ctrl + Shift + P`). Use **Record** instead of typing |
| The real cursor itself isn't in the recording | That is a Display Capture setting (*Capture Cursor*, capture method), not this plugin. The spotlight still shows where the cursor is |

When asking for help, include the OBS log (**Help → Log Files → Upload Current Log File**).

---

## Compatibility and limits

- **Windows only** (x64). Windows 10 version 2004 or newer is needed to hide the desktop overlay from capture.
- OBS **32.x** and **33.x**. Built against the 32.2.2 SDK. Needs the plugin to be in the OBS 33 layout from OBS 34 onwards.
- Cursor mapping follows a **Display Capture** (its `monitor_id`). For other sources it picks the monitor whose resolution matches, then the monitor under the cursor, or you choose one manually. **Window and Game capture are therefore approximate**, and cropped or zoomed sources are not corrected for.
- The settings window is drawn by the plugin (plain Windows, not Qt): no Tab-key navigation, and it does not rescale if you drag it to a monitor with a different DPI after opening.
- Annotation is drawn into the video only. The desktop overlay has no annotation.

---

## How it works

```
                 Windows low-level hooks (one thread)
                    mouse + keyboard events
                              │  copied into one lock-free ring per subscriber
        ┌─────────────────────┼─────────────────────────────┐
        ▼                     ▼                             ▼
 HighlightEngine         HighlightEngine               HighlightEngine
 (filter, per source)    (overlay source)              (Kind::Desktop, own thread)
   ripples, OSD text,      same logic                    same logic, CPU drawing
   idle/hold/held-colour        │                        into click-through,
        │                       │                        capture-excluded windows
        ▼                       ▼
 shader mouse_highlight.effect (Direct3D via libobs)  ──►  OBS video: preview, recording, stream
```

- **One input service.** A single hook thread copies each event into a lock-free ring buffer per subscriber, so several consumers never steal events from each other and the hook callback stays tiny (it never blocks or allocates).
- **One engine, three front ends.** All behavior (monitor mapping, ripples, keystroke text, ignore lists, idle/hold/held-colour) lives in `HighlightEngine`. The filter and overlay source render it with a GPU shader; the desktop overlay renders the same state with GDI+ into layered windows.
- **Shader layout.** Ripple data is packed into `float4` arrays only: OBS packs uniform arrays tightly while HLSL pads scalar elements to 16 bytes, so only `float4` arrays match on both sides.
- **Cursor mapping.** The filter reads the Display Capture's `monitor_id` and converts the screen position to source pixels.
- **Settings window.** Custom-drawn Win32/GDI+ on OBS's UI thread. A draft is pushed live to all sources; Apply commits, Cancel restores snapshots.
- **Key naming** lives in one place (`key_labels`) and is shared by the display and the shortcut recorder.
- **Exports.** The DLL exports exactly the 13 symbols OBS needs (`src/module.def`).

---

## Building from source

### Full build (with the Qt dock): Windows runner / local MSVC

CI (`.github/workflows/build.yml`) does this on a Windows runner:

1. `scripts/make-sdk.ps1` builds an **OBS SDK** folder from the official OBS release (headers from the source tag; import libraries generated from the release's `obs.dll` / `obs-frontend-api.dll`). Run it from an *x64 Native Tools* prompt.
2. CMake builds the plugin with Qt **6.8** (a plugin built with an older Qt 6 minor runs on newer OBS).

```powershell
.\scripts\make-sdk.ps1 -ObsVersion 32.2.2 -OutDir .\obs-sdk
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOBS_SDK_DIR=obs-sdk -DCMAKE_PREFIX_PATH=<Qt 6.8 msvc2022_64>
cmake --build build --config Release
cmake --install build --config Release --component obs33  --prefix dist   # new layout
cmake --install build --config Release --component legacy --prefix dist   # legacy layout
```

### Without Qt

`-DENABLE_QT=OFF` skips the dock. **Everything else, including the Tools-menu settings window, works without Qt.**

### MinGW-w64 cross build (Linux)

Used for the prebuilt DLL in this repo's releases:

```bash
cmake -G Ninja -S . -B build -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++-posix \
  -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DOBS_SDK_DIR=<sdk with libobs.a + headers>
ninja -C build
```

The result is self-contained (static C++ runtime) and imports only system DLLs plus `obs.dll` / `obs-frontend-api.dll`.

### Localisation check

`python scripts/check_locale.py` verifies that every text key used by the code exists in `data/locale/en-US.ini`, and `--write` regenerates the file from the table in the script. Run it after changing any user-visible text. CI runs it too.

---

## Testing and verification status

Tested by loading the **real plugin DLL into real libobs** (Direct3D 11 under Wine with software GL), driving it with injected mouse and keyboard input, and inspecting rendered frames and window state. Harnesses are in `tests/`.

**Verified**

- Desktop-overlay renderer: pixel-exact unit tests (19/19).
- Integration (42/42): overlay windows (styles, following the cursor, growing for ripples, keystroke box, Dim hole, on/off), settings-window draft semantics (live preview, Apply, Save, Cancel, Reset, presets), shortcut recorder (Ctrl + S, F5, Esc, Copilot Key, Context Menu, Ctrl + click, Stop, Remove last, Clear all), click-sound source.
- Rendered frames (12/12): spotlight exact colour, ripples, keystroke box, annotation draw + undo, transparent overlay source.
- Key labels (16/16): Copilot Key vs look-alike combos, Right-Ctrl remap, Context Menu.
- Verified on earlier development builds: two filters at once, hotkeys, PNG export colours, click-sound restart on rapid clicks, 50× create/destroy churn, clean hook shutdown, export/import round trip.

**Not verified: please test on a real machine**

- That OBS Display Capture really does **not** record the desktop overlay (Wine lacks the Windows capture-exclusion feature; only the warning path was exercised).
- Real desktop compositing, display scaling above 100 %, mixed-DPI multi-monitor layouts, CPU use.
- The Qt dock (syntax-checked only), the MSVC build, CI workflow and `make-sdk.ps1` (never run).
- Audio you can actually hear (timing and restart logic are verified).
- The Tools-menu entry, real Display Capture monitor matching, and OBS 33 specifics beyond what you report.
- Some older test suites (sound routing, presets, export/import) were not re-run on the final 1.0.0 code.

---

## Project layout

```
CMakeLists.txt             build (MSVC, MinGW), install layouts for OBS 33 and legacy
src/module.def             the exact exported symbols
src/plugin-main.cpp        module entry point
src/input/                 global hook thread, per-subscriber lock-free rings
src/engine/                HighlightEngine: all logic, shader uniforms, properties
src/filter/  src/overlay/  thin OBS glue for the filter and the overlay source
src/audio/                 Mouse Click Sound source (WAV parser, restart-on-click)
src/render/                ripple pool, spotlight state, OSD text (GDI+), annotation (GPU)
src/desktop/               desktop overlay thread, windows, CPU renderer
src/ui/                    settings window + model (Win32), optional Qt dock
src/actions/               hotkeys, cross-instance actions, frontend glue
src/config/                presets
src/util/                  monitors, key labels, text helpers
data/effects/              mouse_highlight.effect (shader)
data/locale/en-US.ini      all user-visible text (generated, checked by CI)
data/MouseClickSound.wav   default click
scripts/                   make-sdk.ps1, check_locale.py
tests/                     Wine/libobs test harnesses
.github/workflows/         Windows CI
```

---

## Changelog

**1.0.0**: First release.

- Cursor spotlight, click ripples, keystroke display and click sounds.
- On-screen annotation with undo, redo and PNG export.
- Desktop overlay that shows the effects on your real screen, hidden from OBS capture.
- Tools-menu settings window with live preview, presets and export/import.
- Ignored-shortcut recorder, hotkeys and an optional Qt dock.

---

## License & credits

Released under **GPL-2.0-or-later**, like OBS Studio (see `LICENSE`).

> **Open item: license of the reference project.** The original AutoHotkey tool (*mouse-cursor-highlight-windows*) ships no license file. No AutoHotkey source code is used here; only its behavior was used as a specification. Confirm the original author's terms before publishing this plugin.

- Built on the [OBS Studio](https://obsproject.com/) plugin API (libobs and obs-frontend-api).
- Behavior modeled on the AutoHotkey *mouse-cursor-highlight-windows* tool.
