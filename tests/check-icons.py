# SPDX-License-Identifier: GPL-3.0-or-later
"""Check installed resource inputs against Dormer action and model names."""
import re
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

root = Path(__file__).resolve().parents[1]
qml = '\n'.join(p.read_text() for p in (root / 'src/qml').glob('*.qml'))
needed = set(re.findall(r'(?:icon.name: |Icons.get\(|icon: |iconName: |noneIcon: |collapseIcon: )"([a-z-]+)"', qml))
needed.update('page-search page-expand page-contract folder-notes notebook-classic notebook-spiral view-pim-notes note folder folder-open arrow-down arrow-up arrow-right edit-none system-run folder-pictures text-x-generic document-open-remote dialog-ok dialog-close document-sync'.split())
assert len(needed) > 75
for family in ('chisel', 'ink', 'block', 'onenote'):
    for mode in ('light', 'dark'):
        files = {f.stem: f for f in (Path(sys.argv[1]) / family / mode).glob('*.svg')}
        assert not needed - files.keys(), (family, mode, sorted(needed - files.keys()))
        for f in files.values():
            svg = ET.parse(f).getroot()
            assert len(svg) and all(path.get('d', '').strip() for path in svg), f
print(len(files), 'icons per family and palette')
