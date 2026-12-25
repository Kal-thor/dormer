# Dormer architecture

## Goals
- A OneNote-style workflow: notebooks → section groups → sections → pages (with subpages), and a free-form canvas
  where you click anywhere to type and can mix text, pictures, tables, file printouts and ink.
- Targets: **Linux/Plasma** (main), **Windows** and **Android**.
- Local-first. The open file format ([FORMAT.md](FORMAT.md)) is the master copy; every cache (search index) can be
  rebuilt from it. Saving is automatic.
- Native on Plasma: system colour scheme, Breeze icons, qqc2-desktop-style, app id `io.github.kal_thor.dormer` for
  window rules.
- Clean-room. OneNote import uses Microsoft's published [MS-ONESTORE]/[MS-ONE] specifications through
  [onenote.rs](https://github.com/msiemens/onenote.rs) (MPL-2.0). OneNote itself is never decompiled and none of its
  assets are copied.

## Stack
| Layer | Tech | Notes |
|---|---|---|
| UI | Qt 6 Quick + **Kirigami** (QML), kirigami-addons | org.kde.desktop style on desktop, org.kde.breeze on Android. |
| Core | **C++20, Qt Core/Gui/Sql** | No KIO, D-Bus or Plasma APIs, so it stays portable. |
| Ink | C++ `QQuickItem`: tile cache (`InkTiles`, QPainter → scene-graph textures) plus a small painted overlay for the live stroke and selection | Pen input through QML pointer handlers (pressure, eraser end). |
| Search | SQLite FTS5 via Qt SQL | Cache in the user cache dir, rebuilt from the files. |
| Spelling | KF6 Sonnet (optional) | Hunspell/Aspell dictionaries. |
| File printouts | Qt PDF (optional) | PDF pages become pictures plus searchable text. |
| Media | Qt Multimedia, Qt TextToSpeech (optional); `voxtype` at run time | Audio/video recordings, transcription, dictation, read aloud. |
| Import | Rust `dormer-import` CLI on `onenote_parser` | Optional at build time; run as a separate process. |
| Build | CMake + ECM; KDE Craft for Android | |

## Source layout
```
src/
  main.cpp               app setup (KAboutData, style, i18n), loads Dormer/Main.qml
  core/                  portable, unit-tested
    ulid.*               ids
    storage.*            file names, sanitising, atomic JSON writes, assets, moving page files
    library.*            Library: model of notebooks / groups / sections / pages; create, rename, move, trash
    nodelistmodel.*      flat list of one library level for the tabs and panes layouts
    pagedocument.*       one page's objects (text, picture, table, ink) as a list model; autosave, page undo
    pagehistory.*        page versions (snapshot, thinning, restore)
    searchindex.*        FTS5 index, tags table, link/backlink table, worker thread
    links.*              dormer:// links to pages, sections, notebooks and paragraphs
    tags.*               OneNote-style paragraph tags (leading emoji)
    styledtext.*         colours, highlight, underline, font, size, alignment on top of Markdown
    printout.*           PDF pages as pictures
    inkstyle.*           how ink looks (pens, pencils, effects, laser), QPainter only
    inktiles.*           ink tile cache: strokes rasterised once per tile, repainted only where they change
    onenoteimport.*      runs dormer-import and moves the result into the library
  ui/                    QML helpers that need C++
    textbridge.*         Markdown <-> QTextDocument for TextEdit
    textformatter.*      headings, lists, checklists, character formats, tags, links
    findhighlighter.*    display-only find highlights and spelling underlines
    spelling.*           Sonnet speller singleton
    inkcanvas.*          ink layer (tiles in the scene graph, overlay for what changes every frame)
    pagepattern.*        ruled / grid / dot page backgrounds
    linkhelper.*         links for QML and the clipboard
    media.*              Recorder, Transcriber, Dictation, ReadAloud singletons and MediaPreview (all optional)
  qml/                   Main.qml (window, actions, layouts), PageCanvas, TextBox, ImageBox, TableBox,
                         FormatBar (ribbon), side panels (history, tags, links), dialogs and pickers
importer/                Rust OneNote converter (dormer-import)
tests/                   tst_storage (core) and tst_markdown (text round trips), run by ctest
tools/                   run.sh (build, test, install, relaunch), smoke-open-all.sh, sample-library.py,
                         android-build.sh
android/                 manifest, launcher icons, Craft blueprint
```

## Data flow
1. On startup `Library` scans the library folder and reads every notebook, group, section and page header to build
   the tree. Order comes from `library.json`, `notebook.json`, `group.json` and `section.json`.
2. Choosing a page sets `PageDocument.path`. The previous page is saved first if it has unsaved changes, then the
   file and its `.ink.jsonl` are loaded into a list of objects.
3. The canvas creates a `TextBox`, `ImageBox` or `TableBox` per object; `InkCanvas` draws the strokes on top.
   - Edits mark the page as changed and restart a short timer; when it fires, `save()` writes the page atomically,
     renames the file if the title changed, stores a history version when due and re-indexes the page.
   - Saving also happens on page switches and when the window closes.
4. Structural changes (move, trash, restore) save the open page, run the `Library` operation, then reopen the page by
   id, because the operation may rewrite or move its file.

## Platform notes
- **Android**: the library lives in app storage for now; a folder picked through SAF (for sync) is planned.
- **Windows**: to be built through KDE Craft; Breeze icons get bundled as a resource.

## Customisation pattern
Each setting gets a sensible default, a few presets and a fully custom option. Presets live in one table per setting
(sidebar layouts, page looks, pen sets, history viewers), so adding one is a single entry.
