# Review & fixes - obs-mouse-highlight

Reviewed against the real **OBS Studio 32.2.2** headers and exports, then run inside the real
`libobs` (Direct3D 11 graphics, real shader compiler) with injected mouse/keyboard input.

## Errors found in the uploaded project (all fixed)

| # | Severity | Problem | Evidence | Fix |
|---|---|---|---|---|
| 1 | **Crash** | Adding the filter to a source with a size overflowed the stack: the filter's `get_width` called `obs_source_get_width(target)`, which recurses back into the filter chain. | Original `getWidth()` is `return obs_source_get_width(target);` (lines 588-597). The identical pattern overflowed the stack when run in real libobs; confirmed in libobs `get_recurse_width`. (The original DLL itself was not run.) | Use `obs_source_get_base_width/height` (what OBS's own filters do) |
| 2 | **Crash / corruption** | Overlay source cast its `OverlayData*` to `FilterData*` and called the filter's update/tick on it (memory corruption); its render function was an unfinished `TODO`. | Code review | Overlay and filter now share one `HighlightEngine` |
| 3 | **Doesn't build** | Missing includes (`obs-module.h`, `util/base.h`, `<cstdint>`, `<string>`, `objidl.h` for GDI+), nonexistent API (`gs_color4f`, `GS_TRIANGLESTRIP`, `GS_TRIANGLES`), wrong enum (`MhEventType::LButtonUp` did not exist), `create` returning the wrong type. | Compiler errors against the real headers | Fixed; tree compiles with `-Wall -Wextra`, zero warnings |
| 4 | **Wrong rendering** | Ripple/OSD uniforms were scalar/`float2` arrays. OBS lays arrays out tightly, HLSL pads each element to 16 bytes, so every array (and everything after it) read garbage. | Read libobs D3D11 `BuildConstantBuffer` | Shader repacked into `float4`-only arrays |
| 5 | **Wrong colours** | Defaults were written as `0xRRGGBB`, but OBS colour properties are `0xAABBGGRR`: the default "red" ripple would be **blue**. | Code review + render test | Explicit conversion everywhere; sRGB->linear when OBS renders in linear |
| 6 | **Never worked** | Dock, hotkeys and presets used `obs_enum_sources()`, which never returns *filters*, so every toggle/preset/hotkey matched nothing. Annotation hotkeys/buttons were empty stubs. | libobs docs/source | Enumerate with `obs_source_enum_filters()`; all actions implemented |
| 7 | **Never worked** | Click sound: the filter owned a `ClickSoundSource` with no OBS source attached (can't output audio) and the registered source was never triggered by anything. | Code review | Source subscribes to input itself; restarts on every click |
| 8 | **Never worked** | Annotation drew with no effect bound (draws nothing in OBS), wrong blend maths, PNG export swapped red/blue and wrote the unannotated layer. | Render test | Solid-effect drawing, premultiplied cache, exports the filtered frame in the right channel order |
| 9 | Race / lost input | One SPSC ring shared by several consumers (two filters stole each other's clicks); `WM_QUIT` could be posted before the hook thread had a message queue (hook leaked on unload); double-load guard (`GlobalAddAtom`) could never trigger; `Alt+key` (`WM_SYSKEYDOWN`) was ignored. | Code review | Per-subscriber rings, ready-event handshake, named-mutex guard, `WM_SYSKEYDOWN` handled |
| 10 | Race | Monitor list handed out pointers into a vector that could be rebuilt on another thread (use-after-free); click-sound WAV buffer mutated while the audio thread read it; lost-wakeup in the sound thread. | Code review | Copies + mutexes; event-driven audio thread |
| 11 | Garbled text | OSD widened UTF-8 byte-by-byte (arrows and symbols turned to junk); ClearType on a transparent bitmap; no font fallback; fade alpha computed but never used. | Code review | `MultiByteToWideChar`, grayscale AA, fallback font, `OsdAlpha` uniform |
| 12 | Missing feature | The ripple settings existed only as defaults - no UI. "Double ring" did nothing. OSD exclude list/history were never applied. | Code review | Full property set; all implemented |
| 13 | CI could not work | Workflow downloaded an OBS **runtime** zip (no SDK) and an unrelated deps URL. | Code review | `scripts/make-sdk.ps1` + corrected workflow |
| 14 | Cross-CRT hazard | A `FILE*` from `obs.dll`'s runtime was used with this module's own `fread` (deadlock when the toolchains differ). | Reproduced with MinGW | WAVs are read with Win32 `ReadFile` |

## Verified (real OBS graphics, real input hooks)

13 / 13 checks pass: exact spotlight colour and ring shape, ripple on **two filters at once**,
OSD box + text, annotation stroke + undo, overlay alpha, pause-all hotkey, PNG export colours,
click-sound restart on rapid clicks (5 restarts for a 6-click burst), 50x create/destroy of the
filter and overlay, clean hook-thread shutdown. DLL exports all required `obs_module_*`
functions and imports only system DLLs and OBS.

## NOT verified here (please test on a real machine)

* The **Qt dock** was compiled-checked against Qt 6 headers but not linked or run
  (needs the MSVC build from CI).
* The **MSVC build / CI workflow / `make-sdk.ps1`** were not executed here.
* Audio *playback* (only the chunking, timing and restart logic are verified, not what you hear).
* Real **Display Capture** monitor matching (`monitor_id`) and multi-monitor / mixed-DPI setups.
* Hotkey binding **persistence** inside the real OBS frontend.
* Behaviour under OBS 33.

---

# Update 1.1.0 - Tools-menu settings window and AutoHotkey v1.1 features

## Added

* **Tools -> Mouse Highlight Settings...**: separate dark window (plain Win32, not Qt) with 9 tabs,
  live preview, Apply / Save / Cancel, Reset Defaults, presets, Export / Import, and buttons to add the
  filter / click-sound source. Same draft semantics as the AutoHotkey v1.1 window.
* Ported from the v1.1 AutoHotkey scripts: spotlight **hold-to-show key**, **hide when idle**,
  **colour while a button is held**; **per-button click-sound volume** and a **master sound** switch;
  OSD **ignored shortcuts** and **position offsets**; live previews (sample ripple, sample keystroke
  box, sample click sound).
* `en-US.ini` grew from 115 to 280 keys; `scripts/check_locale.py` still verifies code and file match.

## Issues found and fixed while building it

| Problem | Evidence | Fix |
|---|---|---|
| Adding an explicit `__declspec(dllexport)` made GNU ld **drop every `obs_module_*` export** - OBS would have refused to load the DLL. | Plugin failed to load in the test (`obs_open_module` != 0); `objdump` showed one export | Explicit export list (`src/module.def`): exactly the 13 symbols OBS needs |
| MinGW otherwise exported ~thousands of internal symbols. | `objdump` | Same `.def` file |
| Locale values containing newlines broke the file (OBS ends a value at a real newline). | Read OBS `text-lookup.c` | Generator writes `\n` escapes |
| A test click landed on the settings window itself (cursor under the window). | Failing sound checks | Harness moves the cursor away; not a plugin bug |
| Editing an OSD setting shows a preview box - correct, but it looked like the ignored shortcut was shown. | Frame inspection | Harness waits for the preview to expire; ignore list verified |

## Verified (real libobs + Direct3D 11 under Wine, injected input)

* 21 / 21 in-process checks on the window: live preview, Cancel / Apply / Save / Reset Defaults /
  presets, drop-downs, per-ripple-button keys, sound master / per-button / preview, export / import
  round trip, failed import.
* 9 / 9 rendered-frame checks: ignored shortcut hidden (and others shown), hold-to-show, hide-when-idle,
  held-colour pixel value, OSD offset.
* The 13 earlier render checks, 50x create/destroy churn and clean hook shutdown still pass.
* Screenshots of all 9 tabs reviewed for layout.

## Still NOT verified (needs a real machine)

* The Tools-menu entry itself (needs the real OBS frontend), real Display Capture matching,
  display scaling above 100 %, Windows 11 dark title bar, audio you can actually hear, Qt dock link/run,
  the MSVC build, CI workflow and `make-sdk.ps1`, OBS 33.

---

# Update 1.2.0 - shortcut recorder and Copilot key

## Added

* **Ignored tab**: *Record* toggle (press the shortcuts instead of typing), *Remove last*, *Clear all*.
  Uses the plugin's global key hook, so it also sees `F5`, `Alt + Tab`, `Ctrl + S` etc. Esc and Alt do not
  close or activate the window while recording; recording stops when you leave the tab; plain mouse
  clicks are not recorded (they would capture the click on the Stop button), Ctrl/Alt/Shift/Win + click is.
* **Copilot key** (`Shift + Win + F23`) is shown as **Copilot Key**. Remapped to Right Ctrl it shows
  `Ctrl + <key>`; the Context key is shown as **Context Menu** (and now counts as a shortcut key, so it
  shows in "Shortcuts only" mode).
* Key naming lives in one place (`src/util/key_labels.*`) and is shared by the keystroke display and the
  recorder, so a recorded shortcut always matches what appears on screen.

## Fixed

* Status messages in the settings window ("Added: ...", "Settings applied...") were cut off - the area
  between the button groups was ~110 px wide. They now use a full-width line above the button bar.
* Editing the ignore list no longer pops the "[ Preview ] ..." keystroke box on every change.

## Verified

* Key-label unit test: 16 / 16 (Copilot key vs look-alikes such as Win+F23 and Ctrl+Shift+Win+F23,
  Right-Ctrl remap, Context key, mouse combos, normalisation).
* Integration test on real libobs + Direct3D 11 with injected input: 21 / 21 - recorder adds Ctrl + S,
  F5, Esc (window stays open), Copilot Key, Context Menu, Ctrl + Left Click; ignores duplicates, lone
  modifiers and plain clicks; stops on Stop / tab change; Remove last / Clear all; Cancel restores the
  baseline list; draft live-preview + Cancel still work.
* Rendered frames reviewed: Ctrl + X, **Copilot Key**, Ctrl + X (Right-Ctrl remap), **Context Menu**,
  and nothing shown once "Copilot Key" is in the ignore list.

## Not re-run / not verified

* My test environment was reset during this update. The earlier 13-check render suite and 21-check window
  suite from 1.1.0 were **not** re-run on 1.2.0. Files changed since the verified 1.1.0:
  `key_labels.*` (new), `highlight_engine.cpp` (helpers moved, `isShortcut` + Context key, one call site),
  `settings_window.cpp`, locale, version. Ripples, annotation, overlay, sound and hotkeys were not touched.
* Real keyboards: the Copilot key was simulated as Shift + Win + F23 key events, not pressed on hardware.
* Everything listed as unverified under 1.1.0 still applies (Tools menu in your OBS worked per your screenshot).

---

# Update 1.3.0 - desktop overlay ("see it while I work")

## Added

* **Desktop overlay**: spotlight (Ring / Filled / Crosshair / Dim), click ripples and the keystroke box drawn on the
  real screen, on all monitors, in click-through always-on-top windows that are excluded from screen capture
  (`WDA_EXCLUDEFROMCAPTURE`), so the OBS filter still draws the effects into the video exactly once.
  Option `desktop_overlay` (Tools window -> General, and the filter's Properties). Off by default.
* All the logic (idle, hold-to-show, held colour, ripples, keystroke text, ignored shortcuts) is shared with the
  OBS filter: the overlay is the same engine with a CPU renderer (`src/desktop/*`).

## Fixed while building it

* The overlay window kept its largest size after a ripple ended (it grew but never shrank back); it now sizes to
  what is on screen.

## Verified (real libobs + Direct3D 11 under Wine 10, injected input)

* Renderer unit test, 19 / 19, pixel-exact (premultiplied ring colour `(R153 G153 B0 A153)`, ripple radius and
  alpha at the interpolated time, fade alpha, offsets, bounds, clamping).
* Integration, 42 / 42: overlay absent by default; appears when enabled; layered + transparent + topmost +
  no-activate + tool-window styles; follows the cursor; small (not full-screen); not the window under the cursor;
  grows for a ripple and shrinks back; keystroke box appears at the bottom centre and disappears (twice);
  Dim shows a monitor-sized window with a hole at the cursor that follows it; master switch hides it; settings
  window checkbox turns it on live, Cancel turns it off, Save keeps it; removing the last source stops it.
* Rendered frames, 12 / 12: the normal OBS video path (spotlight exact colour, ripple, keystroke box) is unchanged
  with the overlay on; annotation via hotkeys draws and undoes; the transparent overlay source; shortcut recorder.
* A capture of the X screen while the overlay ran contained 1,293 pixels of the exact ring colour, matching the
  ring's geometric area.

## Not verified (needs a real Windows 11 machine)

* That OBS Display Capture really does NOT record the overlay (Wine has no `WDA_EXCLUDEFROMCAPTURE`; the warning
  path was exercised instead). Expected to work on Windows 10 2004+/11, but untested.
* Real DWM compositing, per-monitor DPI and multi-monitor layouts, and CPU use on a real desktop.
* The earlier 1.1 sound/preset/export-import suites were not re-run after this change (their harnesses were lost
  when my test environment was reset); the click-sound source, annotation, overlay source, recorder and the
  video render path were re-checked as listed above.
