# SPDX-License-Identifier: GPL-3.0-or-later
"""Check installed resource inputs against Dormer action and model names."""
import re
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

root = Path(__file__).resolve().parents[1]
qml = '\n'.join(p.read_text() for p in (root / 'src/qml').glob('*.qml'))
needed = set(re.findall(r'(?:icon.name: |Icons.get\(|icon: |iconName: |noneIcon: |collapseIcon: )"([a-z-]+)"', qml))
needed.update('folder-notes notebook-classic notebook-spiral view-pim-notes note folder folder-open arrow-down arrow-up arrow-right edit-none system-run folder-pictures text-x-generic document-open-remote'.split())
assert len(needed) > 75
for family in ('chisel', 'ink', 'block'):
    for mode in ('light', 'dark'):
        files = {f.stem: f for f in (Path(sys.argv[1]) / family / mode).glob('*.svg')}
        assert not needed - files.keys(), (family, mode, sorted(needed - files.keys()))
        for f in files.values():
            assert len(ET.parse(f).getroot()), f
print(len(files), 'icons per family and palette')
