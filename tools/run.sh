#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Dev loop: build, run tests, install to ~/.local, (re)launch Dormer in the current Plasma session.
# Usage: tools/run.sh [--scratch]   --scratch uses a throwaway library in $TMPDIR instead of ~/Documents/Dormer
set -euo pipefail
cd "$(dirname "$0")/.."
[ -d build ] || cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INSTALL_PREFIX="$HOME/.local"
ninja -C build
(cd build && ctest --output-on-failure -Q)
# never install a build that rewrites pages just by opening them
tools/smoke-open-all.sh
cmake --install build >/dev/null
pkill -x dormer || true
sleep 0.3
if [ "${1:-}" = "--scratch" ]; then
    export DORMER_LIBRARY="${TMPDIR:-/tmp}/dormer-lib"
    mkdir -p "$DORMER_LIBRARY"
fi
QT_FORCE_STDERR_LOGGING=1 setsid "$HOME/.local/bin/dormer" > "${TMPDIR:-/tmp}/dormer.log" 2>&1 < /dev/null &
echo "Dormer launched (log: ${TMPDIR:-/tmp}/dormer.log, library: ${DORMER_LIBRARY:-$HOME/Documents/Dormer})"
