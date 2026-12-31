#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Renders the app icon to the PNG sizes ecm_add_app_icon() turns into dormer.exe's Windows icon (data/icons/windows/).
# Rerun after changing data/icons/io.github.kal_thor.dormer.svg. Needs rsvg-convert (librsvg).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p data/icons/windows
for s in 16 24 32 48 64 128 256; do  # the sizes ecm_add_app_icon uses
    rsvg-convert -w "$s" -h "$s" data/icons/io.github.kal_thor.dormer.svg -o "data/icons/windows/$s-dormer.png"
done
ls data/icons/windows
