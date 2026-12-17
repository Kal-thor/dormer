# Dormer roadmap

Dormer is built milestone by milestone; each one is tested on a real Plasma desktop before it is marked done.

Dormer’s in-app icons default to Chisel. Ink and Block are available under Settings → Layout → Icon style. Chisel and Block follow the system accent by default, with preset and custom overrides in Layout. The launcher artwork is separate. Notebook icons default to a tabbed cover with Color cover only on. Turn it off per notebook to tint the spine and tabs too. Right-click → Notebook Icon and Color… lets you preview and save an icon and color together for each notebook, including the previous Classic design.

| # | Milestone | Contents | Status |
|---|---|---|---|
| M1 | **Shell** | Window, notebook/section/page tree, click-to-type movable text boxes, resizable width, autosave, format v1, new page/subpage/section/notebook, session restore, core tests | ✅ done 2026-12-10 |
| M2 | **Page editing** | Formatting bar (bold/italic/headings/lists/checklists/links), delete/duplicate boxes, multi-select, undo/redo, rename/delete/reorder pages and sections (drag in the tree), trash. Sidebar layout options rendered side by side (tree vs OneNote-style section tabs plus page list), page background presets | ✅ done 2026-12-10 (layouts, format bar, checklists, links, box menu, page undo, page looks, drag reorder, subpages, move to section, trash + restore) |
| M3 | **Cross-platform bring-up** | Android APK (Craft or androiddeployqt), Windows build in CI, mobile layout (Kirigami drawers), library location picker (SAF on Android), sync guidance | 🟡 settings page and library folder picker (desktop) done; Android APK builds (arm64); shared-storage library for Syncthing (All files access) and sync guidance (docs/SYNC.md) done 2026-12-12; runs on a real phone, phone layout (one pane at a time, Back key, touch) and phone ribbon done 2026-12-13; left: phone polish (drawing by finger, wide pages, dialog sizing, release build), Syncthing test on the phone, SAF folder picker; Windows build in a local VM (Craft, MSVC 2026) builds and runs 2026-12-15, installer + OneNote converter left |
| M4 | **Ink** | Pen with pressure, highlighter, stroke and area eraser, lasso, pen presets plus custom; scene-graph renderer; `.ink.jsonl`; touch/pen panning and zoom | 🟡 core done 2026-12-10 (pen with pressure, highlighter, stroke eraser, presets, .ink.jsonl, undo); lasso select/move/resize/copy done 2026-12-13; pen gallery (pens, pencils, highlighters, custom pens, effects: rainbow/galaxy/lava/ocean/metals; fountain/brush pens, laser pointer) done 2026-12-13; area eraser with adjustable size done 2026-12-13; zoom (Ctrl+wheel/pinch) done in M5 work; two-finger pan/zoom while drawing + smoothed strokes done 2026-12-14; scene-graph renderer (tile cache) done 2026-12-14; left: tablet/touchscreen test on real hardware |
| M5 | **Images and tables** | Paste or drop images (`_assets/`, content-addressed), resize; Markdown tables inside text boxes and a table object | ✅ 2026-12-11: images (paste, drop, insert, move, resize, undo) and table objects (picker, Tab navigation, rows and columns, column resize). 2026-12-17: table tools (Enter adds rows, cell ranges, copy/paste with spreadsheets, sort, move rows/columns, header row, hidden borders, column alignment, fit/distribute widths, contextual Table ribbon tab). Markdown tables inside text boxes not planned for now |
| M6 | **Search** | SQLite FTS5 index across notebooks, search UI (Ctrl+F on the page, Ctrl+E for everything), jump to hit | ✅ 2026-12-11 (titles, text, tables; scopes; find bar with highlight and F3; index in the cache dir, rebuilt from files). OCR of pictures still a stretch goal |
| M7 | **History and conflicts** | Snapshots, page history viewer and restore, sync-conflict detection and merge | ✅ history done 2026-12-11 (versions, viewer in 2 styles, restore + undo, thinning, settings); sync 2026-12-12 (folder watching, live reload and 3-way merge of the open page, conflict copies from Syncthing/Nextcloud/Dropbox merged or offered as Merge Both / Compare / Keep Mine) |
| M8 | **OneNote import** | `dormer-onenote` (Rust, onenote.rs) → Dormer format: text, images, tables, ink, page hierarchy; import wizard for .one/.onetoc2/.onepkg | ✅ 2026-12-11 (importer/: Rust CLI on onenote_parser; .onetoc2/.one/.onepkg/folder; text, lists, to-dos, tables, pictures + OCR text, ink, attachments, subpages; staging + atomic move) |
| M9 | **OCR and release** | Text in images (Tesseract, on the device), packaging (AUR, Flathub, Windows installer, F-Droid/APK), translations, README, publishing to GitHub (`Kal-thor/dormer`) | 🟡 published on GitHub; packaging, OCR and translations to do |

## Planned features
Not scheduled yet; picked one or two at a time. Clean-room: ideas only, no code or assets from either app.
Effort: S = days, M = a week or two, L = bigger. ✅ = done.

### From OneNote (still missing)
| Feature | What it would be in Dormer | Effort |
|---|---|---|
| ✅ **Tags + tag summary** (2026-12-11) | OneNote's to-do / important / question / idea tags on any paragraph (not just checkboxes), with a "find tags" summary page across notebooks. Shares storage with the `#tag` idea below. | M |
| **Text styling beyond Markdown** | Font colour, highlight colour, underline, font family and size, paragraph alignment. Needs a small extension to the stored text (spans), with a plain-Markdown fallback. | ✅ done 2026-12-12 (inline `<span>`/`<u>`/`<mark>` + `<!--align-->`; ribbon font, size, U, highlight, font colour, align) |
| **Spell check** | As-you-type underline + suggestions (Sonnet on KDE, Hunspell elsewhere). | ✅ done 2026-12-12 (Sonnet; red wavy underline, right-click suggestions / add / ignore, Review ribbon + Settings toggle and language) |
| **Lasso select + move ink** | ✅ done 2026-12-13: ink, text boxes, pictures and tables; move, resize, delete, cut/copy/paste (across notebooks), duplicate, nudge, recolour/re-width ink, rotate, scaling text/tables, auto-scroll at the edge, turning pictures/text/tables themselves. | M |
| **Insert / remove space** | Drag a line across the page to push everything below it down (or pull it up), like OneNote's Insert Space. | S |
| **Shapes** | Lines, arrows, rectangles, ellipses; "ink to shape" turns a rough drawn shape into a clean one. | M |
| **Ink to text** | Handwriting recognition: convert strokes to a text box, and search inside handwriting. | L |
| **Ink to math** | Handwritten equation → typed math (needs the math renderer below). | L |
| **Screen clipping** | Take a screenshot of part of the screen straight onto the current page (Spectacle on KDE, the portal elsewhere). | S |
| **File printout** | Insert a PDF (or any printable file) as page images on the canvas, with its text searchable; annotate over it with ink. | ✅ PDFs done 2026-12-12 (Insert ▸ File Printout or drop a PDF; pages behind notes/ink, text searchable). Other file types (via LibreOffice) to do |
| **Audio / video notes** | Record audio while typing; each paragraph remembers when it was written so clicking it plays from that moment. | L |
| **Dictation** | Speak into a text box (local speech-to-text, e.g. a Whisper/Parakeet dictation tool on Linux). | S |
| **Read aloud / immersive reader** | Text-to-speech of the page with word highlighting, larger focus view. | M |
| **Quick Notes** | A global shortcut opens a small floating note window that saves into an "Unfiled" section. | S |
| **Dock to desktop** | Pin Dormer as a narrow window docked to a screen edge while you work in other apps (a KWin window rule on Plasma). | S |
| **Linked notes** | Notes taken next to a web page or document remember it and link back. | M |
| **Copy link to paragraph** | Links that jump to a specific text box, not just the page. | ✅ done 2026-12-12 (with Copy Link to Page/Section/Notebook, page picker in the Link dialog, Back/Forward) |
| **Collapsible headings** | Fold everything under a heading in a text box. | S |
| **Sort pages** | Sort a section by title, created or modified date (one-off, keeps manual order otherwise). | ✅ done 2026-12-12 (per section: title, created, recently changed; kept sorted) |
| **Recent pages** | A list of recently edited pages across all notebooks. | S |
| **Password-protected sections** | Encrypt a section's files with a password (age/libsodium); locked until unlocked per session. | M |
| **Print / export PDF** | Print a page, or export a page / section as PDF, keeping the canvas layout. | M |
| **Sharing / sync** | ✅ Folder sync (Syncthing etc.) with live reload and conflict merging. Next: optional built-in WebDAV sync (Dormer talks to the server itself; mainly for Android without Syncthing), real-time collaboration much later. | L |
| **Per-page zoom** | Remember zoom per page, plus "fit page width". | S |
| **Format painter** | Copy formatting from one selection to another. | S |

### From Obsidian
| Idea | What it would be in Dormer | Effort |
|---|---|---|
| **Page links + backlinks** | `[[Page title]]` in text autocompletes to a link by page id (survives renames and moves). A "Linked from" panel lists the pages that point here, plus "unlinked mentions" (pages that use the title without a link). | ✅ done 2026-12-12 (`[[` popup with Create page, `]]` exact match, Linked From panel with Link / Link All) |
| **Quick switcher** | Ctrl+O: type a few letters of any page, section or notebook and jump to it (fuzzy match, recent first). | ✅ done 2026-12-12 (Ctrl+O; fuzzy, recent first, Create page row) |
| **Command palette** | Ctrl+P: every action by name (all ribbon buttons, settings, layouts), with its shortcut shown. | ✅ done 2026-12-12 (Ctrl+P, or > in Ctrl+O; read from the ribbon buttons and menu) |
| **Tags** | `#tag` in text; a tag pane listing them with counts; click a tag to search; tags in search (`tag:recipe`). | M |
| **Daily notes** | One button / shortcut opens today's page in a chosen section (created from a template if missing), with previous/next day. | ✅ done 2026-12-12 (Ctrl+Shift+D, Insert ▸ Daily Note, ‹ › and a calendar on daily notes; section, title format and template in Settings) |
| **Templates** | Save a page as a template; "New page from template" with `{{date}}`, `{{time}}`, `{{title}}` placeholders. Section-level default template (e.g. meeting notes). | ✅ done 2026-12-12 (5 built-ins + your own, miniature picker, Ctrl+Alt+N, section default, `{{date:FORMAT}}`/offsets) |
| **Outline** | A side panel listing the headings on the page; click to jump. | S |
| **Starred / bookmarks** | Star pages and sections; a Starred list at the top of the sidebar. | S |
| **Embeds** | Show another page (or one of its text boxes) live inside this page, read-only, with a link to open it. | M |
| **Callouts** | `> [!note]`, `> [!warning]`, `> [!tip]` blocks rendered as coloured boxes (still plain Markdown underneath). | S |
| **Math** | `$…$` and `$$…$$` rendered with a TeX renderer (would also show OneNote-imported equations properly). | M |
| **Diagrams** | Mermaid code blocks rendered as diagrams. | M |
| **Graph view** | Notebooks/pages as a node graph built from page links; filter by notebook or tag. | M |
| **Page properties** | Optional fields per page (status, due date, tags, people) shown under the title, searchable and sortable in a section table view. | M |
| **Markdown export / import** | Export a page, section or notebook as plain `.md` files plus an `assets/` folder (text boxes in reading order, tables as Markdown tables, ink as SVG). Import an Obsidian vault or any Markdown folder as a notebook. | M |
| **Tabs and split view** | Several pages open as tabs, or two pages side by side. | M |
| **Workspaces** | Save and restore a window setup (layout, open pages, collapsed panes). | S |
| **Plugins** | A small, sandboxed extension API (QML + JS) once the core is stable. | L |

