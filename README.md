# Dormer

A free-form notebook app in the spirit of OneNote, built for KDE Plasma (Windows and Android are on the way).
Notebooks hold sections and pages; on a page you click anywhere to type, and mix text, pictures, tables and pen ink.
Your notes are plain JSON files in ordinary folders that you own, documented in [docs/FORMAT.md](docs/FORMAT.md),
so they can be diffed, backed up and synced (Syncthing, Nextcloud, git) like any other files.

**Status: early.** Works on Plasma; the format may still change. Windows: untested development builds of `main` are on the [dev pre-release](https://github.com/Kal-thor/dormer/releases/tag/dev). Android isn't ready yet.
See [docs/ROADMAP.md](docs/ROADMAP.md).

## Features
- **Organise:** notebooks, nested section groups, sections and subpages. Three sidebar layouts (two panes, section
  tabs, tree), drag and drop, collapsible panes, a trash with restore.
- **Write anywhere:** click on the page to start a text box; move and resize boxes freely. Headings, lists,
  checklists, links, fonts, colours, highlight, alignment, spell check, page undo/redo. Autosave, no Save button.
- **Ribbon** with Home, Insert, Draw, History, Review and View tabs; zoom, full-page mode, ruled/grid/dot page looks.
- **Insert:** pictures (paste, drop or pick), tables, file attachments, PDF printouts, date and time.
- **Ink:** pen with pressure, highlighter, eraser (including a stylus's eraser end), colour and width presets.
- **Links:** type `[[` to link a page; links to sections, notebooks and single paragraphs; a "Linked From" panel with
  unlinked mentions; Back/Forward.
- **Tags:** OneNote-style paragraph tags (to do, important, question…) and a tag summary across notebooks.
- **Search:** Ctrl+E across all notebooks (SQLite FTS5), Ctrl+F on the page.
- **Page history:** automatic versions, a viewer and one-click restore.
- **OneNote import:** `.onetoc2`, `.one`, `.onepkg` or a notebook folder, through the optional `dormer-import` converter.

## Build (Linux)
Requirements: CMake ≥ 3.25, a C++20 compiler, Qt ≥ 6.8 (Core, Gui, Qml, Quick, QuickControls2, Widgets, Sql, Test),
KDE Frameworks ≥ 6.10 (Kirigami, KI18n, KCoreAddons) and extra-cmake-modules; at runtime also kirigami-addons and
qqc2-desktop-style. Optional: KF6 Sonnet (spell check), Qt PDF (file printouts), Rust/cargo (OneNote import).

On Arch-based systems:
```sh
sudo pacman -S --needed cmake ninja extra-cmake-modules qt6-base qt6-declarative kirigami kirigami-addons \
    ki18n kcoreaddons qqc2-desktop-style sonnet qt6-webengine rust
```

Build, test and install to `~/.local`:
```sh
cmake -B build -G Ninja -DCMAKE_INSTALL_PREFIX=$HOME/.local
ninja -C build && ctest --test-dir build
cmake --install build      # dormer, dormer-import, the .desktop file and the icon
```
Notes are kept in `~/Documents/Dormer` unless you pick another folder in Settings.

For development, `tools/run.sh` builds, runs the tests, checks that opening pages never rewrites them, installs and
relaunches; `tools/run.sh --scratch` uses a throwaway library, `tools/sample-library.py DIR` writes a demo library, and
`DORMER_LIBRARY=/path` points the app at any library. Android: see [android/README.md](android/README.md).

## Documentation
- [docs/FORMAT.md](docs/FORMAT.md): the on-disk format.
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): how the code is organised.
- [docs/ROADMAP.md](docs/ROADMAP.md): milestones and planned features.

## Licence
GPL-3.0-or-later (see [LICENSE](LICENSE)). The OneNote converter depends on
[onenote_parser](https://github.com/msiemens/onenote.rs) (MPL-2.0), fetched from crates.io at build time.

Dormer is not affiliated with or endorsed by Microsoft. "OneNote" is a trademark of Microsoft Corporation; Dormer reads
its files using Microsoft's published format specifications.
