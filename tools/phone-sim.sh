#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Dev aid: run the desktop build as a phone would see it (Breeze style, Kirigami mobile mode, a phone-sized
# window) on a throwaway demo library, so the phone layout can be checked without building an APK.
# Usage: tools/phone-sim.sh [WIDTH HEIGHT]   (logical px; the TCL 30 XL is 360×820)
set -euo pipefail
cd "$(dirname "$0")/.."
W=${1:-360}; H=${2:-780}
LIB="${TMPDIR:-/tmp}/dormer-phone-lib"
[ -d "$LIB" ] || python3 tools/sample-library.py "$LIB" >/dev/null
DORMER_LIBRARY="$LIB" DORMER_PROFILE=phone QT_QUICK_CONTROLS_MOBILE=1 QT_QUICK_CONTROLS_STYLE=org.kde.breeze \
    QT_FORCE_STDERR_LOGGING=1 setsid build/bin/dormer > "${TMPDIR:-/tmp}/dormer-phone.log" 2>&1 < /dev/null &
PID=$!
# resize through KWin (livetest.py's scripting helper)
python3 - "$PID" "$W" "$H" <<'EOF'
import sys, time
sys.path.insert(0, "tools")
import livetest
pid, w, h = sys.argv[1:4]
for _ in range(30):  # wait for the window to map
    r = livetest.kwin(f"""
for (const c of workspace.windowList())
    if (c.pid === {pid}) {{ c.frameGeometry = {{ x: 300, y: 60, width: {w}, height: {h} }}; workspace.activeWindow = c; OUT("resized"); }}
""")
    if r:
        print("window resized to", w, "x", h)
        break
    time.sleep(0.5)
EOF
echo "pid $PID  library $LIB  log ${TMPDIR:-/tmp}/dormer-phone.log"
