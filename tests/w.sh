#!/bin/bash
# usage: w.sh <exe> [timeout]   (run inside bin/64bit under Xvfb with Wine 10)
export WINEPREFIX=/home/claude/wp WINEDEBUG=${WD:--all} WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=d;mshtml=d;d3dcompiler_47=n" LIBGL_ALWAYS_SOFTWARE=1 OBS_MOUSE_HIGHLIGHT_ACCEPT_INJECTED=1
cd /home/claude/rt/bin/64bit
xvfb-run -a -s "-screen 0 1280x800x24 +extension GLX" timeout ${2:-300} /home/claude/wine10/bin/wine64 "$1" 2>&1 | tr -d '\r' | grep -v -E "ALSA|xkb|keysym|X connection|ld-linux"
