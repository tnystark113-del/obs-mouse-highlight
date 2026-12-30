Test harnesses used to verify the plugin (they are NOT part of the plugin build).
They need Linux + MinGW-w64 + Wine 10 + the OBS 32.2.2 Windows runtime and software GL (see REVIEW-AND-FIXES.md):
  renderer_test.cpp  - pixel-exact unit test of the desktop overlay renderer
  desktoptest.c      - loads the real plugin DLL into real libobs (Direct3D 11 under Wine), injects mouse/keyboard input
  analyze.py         - checks the frames desktoptest.c writes
  w.sh               - runs an .exe under Xvfb + Wine
