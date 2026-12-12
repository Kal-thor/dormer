#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Opens every page of a fresh demo library in the real app (twice: plain, then with the find bar active)
# and fails if any page file changed. Catches "opening a page rewrites it" bugs before they reach real notes.
set -euo pipefail
cd "$(dirname "$0")/.."
LIB="${TMPDIR:-/tmp}/dormer-smoke"
python3 tools/sample-library.py "$LIB" >/dev/null
# also open pages written by the OneNote converter (if built and the onenote.rs samples are checked out)
SAMPLES=third_party/onenote.rs/crates/parser/tests/samples
if [ -x build/bin/dormer-import ] && [ -d "$SAMPLES" ]; then
    for s in "$SAMPLES/Open Notebook.onetoc2" "$SAMPLES/joplin/checkboxes_and_unicode.one" "$SAMPLES/joplin/onenote_desktop.one" "$SAMPLES/handwriting_recognition.one"; do
        build/bin/dormer-import "$s" --out "$LIB" >/dev/null
    done
fi
before=$(cd "$LIB" && find . -name '*.page.json' -print0 | sort -z | xargs -0 sha1sum)
pkill -x dormer 2>/dev/null || true
DORMER_PROFILE=smoke DORMER_LIBRARY="$LIB" DORMER_SMOKE_OPEN_ALL=1 QT_FORCE_STDERR_LOGGING=1 \
    timeout 120 ./build/bin/dormer > "${TMPDIR:-/tmp}/dormer-smoke.log" 2>&1 || true
grep -q "SMOKE done" "${TMPDIR:-/tmp}/dormer-smoke.log" || { echo "smoke: app did not finish"; tail -5 "${TMPDIR:-/tmp}/dormer-smoke.log"; exit 1; }
after=$(cd "$LIB" && find . -name '*.page.json' -print0 | sort -z | xargs -0 sha1sum)
if [ "$before" != "$after" ]; then
    echo "smoke: FAILED, opening pages changed files:"
    diff <(echo "$before") <(echo "$after") || true
    exit 1
fi
echo "smoke: OK ($(grep -o 'SMOKE done [0-9]*' "${TMPDIR:-/tmp}/dormer-smoke.log" | cut -d' ' -f3) pages opened twice, no file changed)"
