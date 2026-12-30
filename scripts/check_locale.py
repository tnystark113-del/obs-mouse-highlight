#!/usr/bin/env python3
"""
scripts/check_locale.py
Verifies that data/locale/en-US.ini contains EVERY text key the C++ code uses,
and no stale ones.  Run with --write to regenerate en-US.ini from the table
below (this table is the single source of truth for the English strings).

    python scripts/check_locale.py          # check only (used by CI)
    python scripts/check_locale.py --write  # regenerate en-US.ini
"""
import glob, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

TEXT = {
"Description": "Cursor spotlight, click ripples, keystroke display and on-screen annotation for screen recordings and streams.",
"FilterName": "Mouse Highlight",
"OverlayName": "Mouse Highlight Overlay",
"ClickSoundName": "Mouse Click Sound",
"DockTitle": "Mouse Highlight",
"Dock.Modules": "Modules", "Dock.MasterEnabled": "Enable everything", "Dock.Spotlight": "Cursor spotlight",
"Dock.Ripple": "Click ripples", "Dock.Osd": "Keystroke display", "Dock.Presets": "Presets", "Dock.Apply": "Apply",
"Dock.Annotation": "Annotation", "Dock.AnnotToggle": "Annotation mode (draw on screen)", "Dock.Undo": "Undo",
"Dock.Redo": "Redo", "Dock.Clear": "Clear", "Dock.Save": "Save PNG",
"Hk.PauseAll": "Mouse Highlight: pause / resume everything", "Hk.ToggleSpotlight": "Mouse Highlight: toggle spotlight",
"Hk.ToggleRipple": "Mouse Highlight: toggle click ripples", "Hk.ToggleOsd": "Mouse Highlight: toggle keystroke display",
"Hk.AnnotToggle": "Mouse Highlight: annotation mode on / off", "Hk.AnnotUndo": "Mouse Highlight: annotation undo",
"Hk.AnnotRedo": "Mouse Highlight: annotation redo", "Hk.AnnotClear": "Mouse Highlight: annotation clear",
"Hk.AnnotSave": "Mouse Highlight: save annotated frame as PNG",
"Preset.Presentation": "Presentation", "Preset.Tutorial": "Tutorial / recording", "Preset.Minimal": "Minimal",
"Preset.HighContrast": "High contrast",
"Value.linear": "Linear", "Value.ease_out": "Ease out (fast start)",
"Value.monitor_auto": "Auto (follow the capture)", "Value.monitor_primary": "Primary monitor",
"Value.mode_ring": "Ring", "Value.mode_filled": "Filled disc", "Value.mode_crosshair": "Crosshair",
"Value.mode_dim": "Dim screen with spotlight hole",
"Value.osd_shortcuts": "Shortcuts only", "Value.osd_all": "All keys",
"Value.tool_pen": "Pen", "Value.tool_highlighter": "Highlighter", "Value.tool_line": "Line", "Value.tool_arrow": "Arrow",
"Value.tool_rect": "Rectangle", "Value.tool_ellipse": "Ellipse",
"Prop.master_enabled": "Enable effects", "Prop.spotlight_enabled": "Cursor spotlight", "Prop.ripple_enabled": "Click ripples",
"Prop.osd_enabled": "Keystroke display", "Prop.monitor_index": "Monitor",
"Prop.group_presets": "Presets", "Prop.preset_choice": "Preset", "Prop.preset_apply": "Apply preset",
"Prop.group_spotlight": "Spotlight", "Prop.spotlight_mode": "Style", "Prop.spotlight_color": "Color",
"Prop.spotlight_opacity": "Opacity", "Prop.spotlight_diameter": "Diameter (px)", "Prop.ring_width": "Ring width (px)",
"Prop.spotlight_feather": "Edge softness (px)", "Prop.dim_opacity": "Dim strength (Dim style)",
"Prop.show_glow": "Glow around the ring", "Prop.glow_color": "Glow color", "Prop.glow_width": "Glow width (px)",
"Prop.group_left_ripple": "Left-click ripple", "Prop.group_right_ripple": "Right-click ripple",
"Prop.group_middle_ripple": "Middle-click ripple",
"Prop.ripple_color": "Color", "Prop.ripple_alpha_start": "Opacity at start", "Prop.ripple_alpha_end": "Opacity at end",
"Prop.ripple_diam_start": "Start diameter (px)", "Prop.ripple_diam_end": "End diameter (px)",
"Prop.ripple_line_width": "Line width (px)", "Prop.ripple_duration": "Duration (seconds)",
"Prop.ripple_easing": "Animation curve", "Prop.ripple_filled": "Filled center", "Prop.ripple_double_ring": "Double ring",
"Prop.group_osd": "Keystroke display", "Prop.osd_mode": "Show", "Prop.osd_font_family": "Font family",
"Prop.osd_font_size": "Font size (px)", "Prop.osd_font_bold": "Bold", "Prop.osd_font_color": "Text color",
"Prop.osd_bg_color": "Background color", "Prop.osd_bg_opacity": "Background opacity (0-255)",
"Prop.osd_corner_radius": "Corner radius", "Prop.osd_shadow": "Text shadow", "Prop.osd_fade_in": "Fade in",
"Prop.osd_duration_ms": "Display time (ms)", "Prop.osd_show_mouse_clicks": "Show mouse clicks with modifiers",
"Prop.osd_repeat_counter": "Repeat counter (x3)", "Prop.osd_history": "Show recent keys (history)",
"Prop.osd_history_count": "History length",
"Prop.osd_exclude_list": "Never show while these apps are focused (comma separated, e.g. keepass, 1password)",
"Prop.osd_anchor_x": "Horizontal position (0 = left, 1 = right)", "Prop.osd_anchor_y": "Vertical position (0 = top, 1 = bottom)",
"Prop.osd_width": "Minimum width (0 = fit to text)", "Prop.osd_height": "Minimum height (0 = fit to text)",
"Prop.group_annotation": "Annotation (drawn into the video)", "Prop.annot_tool": "Tool", "Prop.annot_color": "Color",
"Prop.annot_width": "Stroke width (px)", "Prop.annot_opacity": "Opacity",
"Prop.annot_toggle": "Toggle annotation mode (left clicks are captured while on, Esc exits)",
"Prop.annot_undo": "Undo", "Prop.annot_redo": "Redo", "Prop.annot_clear": "Clear all",
"Prop.annot_save": "Save annotated frame as PNG",
"Prop.sound_wav_path": "Sound file (WAV, empty = built-in click)",
"Prop.sound_left": "Play on left click", "Prop.sound_right": "Play on right click", "Prop.sound_middle": "Play on middle click",
}


# ---- Tools-menu settings window (Gui.*) and v1.1 options --------------------
TEXT.update({
"ToolsMenu": "Mouse Highlight Settings...",
"Prop.hold_to_show": "Show spotlight only while a key is held",
"Prop.hold_key": "Hold-to-show key",
"Prop.hide_idle": "Hide the spotlight when the mouse is idle",
"Prop.idle_seconds": "Idle time before hiding (seconds)",
"Prop.use_held_color": "Change color while a mouse button is held",
"Prop.held_color": "Color while a button is held",
"Prop.osd_ignored": "Ignored shortcuts (one per line, e.g. Ctrl + Z)",
"Prop.osd_offset_x": "Horizontal offset (px)",
"Prop.osd_offset_y": "Vertical offset (px)",
"Prop.sound_master": "Play click sounds",
"Prop.sound_left_volume": "Left click volume (%)",
"Prop.sound_right_volume": "Right click volume (%)",
"Prop.sound_middle_volume": "Middle click volume (%)",

"Gui.title": "Mouse Highlight Settings",
"Gui.tab_general": "General", "Gui.tab_spotlight": "Spotlight", "Gui.tab_ripple": "Ripple", "Gui.tab_sound": "Sound",
"Gui.tab_keys": "Keystrokes", "Gui.tab_ignored": "Ignored", "Gui.tab_annot": "Annotation", "Gui.tab_presets": "Presets",
"Gui.tab_about": "About",
"Gui.apply": "Apply", "Gui.save": "Save", "Gui.cancel": "Cancel",
"Gui.reset_defaults": "Reset Defaults", "Gui.export": "Export...", "Gui.import": "Import...",
"Gui.unsaved": "Unsaved changes (shown live in OBS)",
"Gui.toast_applied": "Settings applied and saved",
"Gui.toast_reset": "Defaults restored (press Apply to keep)",
"Gui.toast_preset": "Preset loaded (press Apply to keep)",
"Gui.toast_exported": "Settings exported", "Gui.toast_export_failed": "Export failed",
"Gui.toast_imported": "Settings imported (press Apply to keep)", "Gui.toast_import_failed": "Import failed: not a settings file",
"Gui.toast_no_capture": "No Display Capture source found",
"Gui.toast_filter_added": "Mouse Highlight filter added", "Gui.toast_filter_exists": "That source already has the filter",
"Gui.toast_filter_removed": "Filter removed", "Gui.toast_no_filter": "That source has no Mouse Highlight filter",
"Gui.toast_sound_added": "Mouse Click Sound added to the current scene",
"Gui.toast_sound_exists": "A source named Mouse Click Sound already exists",

"Prop.desktop_overlay": "Also show the effects on my screen (desktop overlay)",
"Gui.desktop_overlay": "Also show on my screen (desktop overlay)",
"Gui.note_desktop": "Desktop overlay: see the spotlight, click ripples and keystroke box on your real screen while you work. It is hidden from OBS's screen capture, so your viewers still get the effects once, drawn into the video by the filter. It follows the cursor on every monitor.",
"Gui.hdr_modules": "Modules", "Gui.master_enabled": "Enable all effects", "Gui.spotlight_enabled": "Cursor spotlight",
"Gui.ripple_enabled": "Click ripples", "Gui.osd_enabled": "Keystroke display", "Gui.monitor": "Monitor",
"Gui.note_general": "Changes are shown live in the OBS preview. Press Apply to keep them, Cancel to undo everything since you opened this window.",
"Gui.hdr_sources": "Sources",
"Gui.status_fmt": "Active on %d video source(s) and %d click-sound source(s)",
"Gui.capture_source": "Display Capture", "Gui.add_filter": "Add Mouse Highlight filter to this source",
"Gui.remove_filter": "Remove filter from this source", "Gui.add_sound": "Add Mouse Click Sound to the current scene",
"Gui.refresh": "Refresh lists",

"Gui.hdr_spotlight": "Spotlight", "Gui.spot_mode": "Style", "Gui.color": "Color", "Gui.opacity": "Opacity",
"Gui.diameter": "Diameter", "Gui.ring_width": "Ring width", "Gui.feather": "Edge softness", "Gui.dim_opacity": "Dim strength",
"Gui.glow": "Glow around the ring", "Gui.glow_color": "Glow color", "Gui.glow_width": "Glow width",
"Gui.hdr_behaviour": "Behaviour", "Gui.hold_to_show": "Show only while a key is held", "Gui.hold_key": "Key",
"Gui.hide_idle": "Hide when the mouse is idle", "Gui.idle_seconds": "Idle time",
"Gui.use_held_color": "Change color while a button is held", "Gui.held_color": "Held color",
"Gui.note_spot": "Style 'Dim' darkens the whole screen except a soft hole around the cursor.",

"Gui.hdr_ripple": "Click ripple", "Gui.ripple_button": "Mouse button", "Gui.btn_left": "Left", "Gui.btn_right": "Right",
"Gui.btn_middle": "Middle", "Gui.alpha_start": "Opacity at start", "Gui.alpha_end": "Opacity at end",
"Gui.diam_start": "Start diameter", "Gui.diam_end": "End diameter", "Gui.line_width": "Line width",
"Gui.duration": "Duration", "Gui.easing": "Animation curve", "Gui.filled": "Filled centre", "Gui.double_ring": "Double ring",
"Gui.hdr_test": "Test", "Gui.test_ripple": "Test ripple at the cursor",
"Gui.note_ripple": "Moving a slider also plays a sample ripple at your cursor so you can judge the result in the OBS preview.",

"Gui.hdr_sound": "Click sound", "Gui.master_sound": "Play click sounds", "Gui.wav_path": "Sound file", "Gui.browse": "Browse for a WAV file...",
"Gui.snd_left": "Left click", "Gui.snd_right": "Right click", "Gui.snd_middle": "Middle click", "Gui.volume": "Volume",
"Gui.test_left": "Test left click sound", "Gui.test_right": "Test right click sound", "Gui.test_middle": "Test middle click sound",
"Gui.note_sound": "Needs a Mouse Click Sound source in OBS (button on the General tab). Leave the file empty to use the built-in click. A new click always restarts the sound.",

"Gui.hdr_keys": "Keystroke display", "Gui.osd_mode": "Show", "Gui.osd_mouse": "Show mouse clicks with modifiers",
"Gui.osd_repeat": "Repeat counter", "Gui.osd_history": "Show recent keys", "Gui.osd_history_count": "History length",
"Gui.osd_font": "Font", "Gui.osd_font_size": "Font size", "Gui.osd_bold": "Bold", "Gui.osd_text_color": "Text color",
"Gui.osd_bg_color": "Background", "Gui.osd_bg_opacity": "Background opacity", "Gui.osd_corner": "Corner radius",
"Gui.osd_shadow": "Text shadow", "Gui.osd_fade": "Fade in", "Gui.osd_duration": "Display time",
"Gui.hdr_position": "Position", "Gui.osd_anchor": "Preset", "Gui.anchor_custom": "Custom",
"Gui.anchor_TopLeft": "Top left", "Gui.anchor_TopCenter": "Top center", "Gui.anchor_TopRight": "Top right",
"Gui.anchor_MiddleLeft": "Middle left", "Gui.anchor_Center": "Center", "Gui.anchor_MiddleRight": "Middle right",
"Gui.anchor_BottomLeft": "Bottom left", "Gui.anchor_BottomCenter": "Bottom center", "Gui.anchor_BottomRight": "Bottom right",
"Gui.osd_ax": "Horizontal", "Gui.osd_ay": "Vertical", "Gui.osd_ox": "Offset X", "Gui.osd_oy": "Offset Y",
"Gui.osd_minw": "Minimum width", "Gui.osd_minh": "Minimum height", "Gui.osd_exclude": "Hide in apps",
"Gui.test_osd": "Test keystroke display",
"Gui.note_keys": "'Hide in apps' takes program names separated by commas (for example keepass, 1password). Keys are never shown while those programs are in the foreground.",

"Gui.hdr_ignored": "Ignored shortcuts",
"Gui.note_ignored": "Shortcuts listed here are never shown by the keystroke display. Press Record and then press the shortcuts - no typing needed - or type one per line.",
"Gui.ignored_list": "Ignored shortcuts",
"Gui.hdr_examples": "Examples",
"Gui.record_start": "\u25CF Record shortcuts (then press them)", "Gui.record_stop": "\u25A0 Stop recording",
"Gui.remove_last": "Remove last", "Gui.clear_all": "Clear all",
"Gui.recording_hint": "Recording... press the shortcut you want to ignore. You can record several in a row. Mouse clicks count only with Ctrl, Alt, Shift or Win held. Press the button again to stop.",
"Gui.recorded_prefix": "Added: ", "Gui.already_listed": "Already in the list: ",
"Gui.hooks_unavailable": "Keyboard hook is not active (is a second copy of the plugin installed?)",
"Gui.nothing_to_remove": "The list is already empty", "Gui.toast_cleared": "Ignored list cleared",
"Gui.note_ignored_examples": "Ctrl + Z\nCtrl + C\nCtrl + V\nAlt + Tab\nWin + D\nCopilot Key\nContext Menu\nCtrl + Left Click\n\nMatching ignores spaces and capital letters, so 'ctrl+z' also works. The Copilot key is shown as 'Copilot Key'; if you remap it to Right Ctrl it shows as Ctrl + the next key, and as 'Context Menu' if you remap it to the Context key.",

"Gui.hdr_annot": "Annotation", "Gui.annot_tool": "Tool", "Gui.hdr_annot_actions": "Actions",
"Gui.annot_toggle": "Annotation mode on / off", "Gui.annot_undo": "Undo", "Gui.annot_redo": "Redo",
"Gui.annot_clear": "Clear", "Gui.annot_save": "Save PNG",
"Gui.note_annot": "While annotation mode is on, drag with the left mouse button to draw and press Esc to leave. Drawings appear in the video, not on your desktop. Ctrl+Z / Ctrl+Y undo and redo. PNGs are saved to Pictures\\OBS Mouse Highlight.",

"Gui.hdr_presets": "Presets", "Gui.reset_defaults_all": "Reset everything to defaults",
"Gui.hdr_about_presets": "How presets work",
"Gui.note_presets": "A preset replaces spotlight, ripple and keystroke settings in the draft. Nothing is kept until you press Apply or Save, and Cancel undoes it.",

"Gui.hdr_about": "About",
"Gui.about_text": "Mouse Highlight for OBS Studio\n\nCursor spotlight, click ripples, keystroke display, click sounds and on-screen annotation, drawn into your video.\n\nHow to use it:\n1. General tab: pick your Display Capture and press 'Add Mouse Highlight filter'.\n2. Optional: add the Mouse Click Sound source.\n3. Adjust the tabs. Everything updates live.\n4. Apply or Save to keep your settings.",
"Gui.hdr_hotkeys": "Hotkeys",
"Gui.note_hotkeys": "Hotkeys are set in OBS: Settings > Hotkeys, look for entries starting with 'Mouse Highlight'. You can bind pause-all, each effect, annotation on/off, undo, redo, clear and save.",
})

# Keys the code builds at run time ("Preset." + name, "Value.tool_" + tool, "Hk.%s").
DYNAMIC = (
    {"Preset." + n for n in ("Presentation", "Tutorial", "Minimal", "HighContrast")} |
    {"Value.tool_" + t for t in ("pen", "highlighter", "line", "arrow", "rect", "ellipse")} |
    {"Gui.anchor_" + a for a in ("TopLeft", "TopCenter", "TopRight", "MiddleLeft", "Center",
                                  "MiddleRight", "BottomLeft", "BottomCenter", "BottomRight")} |
    {"Hk." + h for h in ("PauseAll", "ToggleSpotlight", "ToggleRipple", "ToggleOsd",
                          "AnnotToggle", "AnnotUndo", "AnnotRedo", "AnnotClear", "AnnotSave")}
)
PREFIX_ONLY = {"Value.tool_", "Preset.", "Hk.", "Gui.anchor_"}   # concatenation fragments, not keys

def used_keys():
    used = set(DYNAMIC)
    for f in glob.glob(os.path.join(ROOT, "src", "**", "*.*"), recursive=True):
        if not f.endswith((".cpp", ".h")):
            continue
        s = open(f, encoding="utf-8").read()
        used |= set(re.findall(r'obs_module_text\("([^"]+)"\)', s))
        used |= {"Prop." + k for k in re.findall(r'LBL\("([^"]+)"\)', s)}
        used |= set(re.findall(r'"((?:Dock|Value|Hk|Preset|Prop|Gui)\.[A-Za-z0-9_]+)"', s))
    return used - PREFIX_ONLY

def main():
    used = used_keys()
    missing = sorted(used - set(TEXT))
    stale = sorted(set(TEXT) - used)
    ini = os.path.join(ROOT, "data", "locale", "en-US.ini")

    if "--write" in sys.argv:
        with open(ini, "w", encoding="utf-8", newline="\n") as f:
            for k in sorted(TEXT):
                f.write('%s="%s"\n' % (k, TEXT[k].replace('"', '\\"').replace('\n', '\\n')))
        print("wrote", ini, "(%d keys)" % len(TEXT))

    on_disk = {}
    if os.path.exists(ini):
        for line in open(ini, encoding="utf-8"):
            m = re.match(r'^([^=]+)="(.*)"\s*$', line.rstrip("\n"))
            if m:
                on_disk[m.group(1)] = m.group(2)
    missing_disk = sorted(used - set(on_disk))

    ok = True
    if missing:    print("Keys used by code but missing from TEXT:", missing); ok = False
    if stale:      print("Keys in TEXT never used by code:", stale); ok = False
    if missing_disk: print("Keys used by code but missing from en-US.ini:", missing_disk); ok = False
    print("locale check:", "OK" if ok else "FAILED", "- %d keys used, %d in en-US.ini" % (len(used), len(on_disk)))
    return 0 if ok else 1

if __name__ == "__main__":
    sys.exit(main())
