# Dormer roadmap

Dormer is built milestone by milestone; each one is tested on a real Plasma desktop before it is marked done.

Dormer’s in-app icons default to Chisel. Ink, Block and OneNote are available under Settings → Layout → Icon style. OneNote uses fine outlines, action-specific colors, a yellow default notebook and flat-ended section tabs. Choose the matching pens separately under Draw tab pen pictures. Chisel and Block follow the system accent by default, with preset and custom overrides in Layout. The launcher artwork is separate. Settings → Layout → Pen Icons offers Dormer’s filled tools or the OneNote-style outlined gallery with open barrels, colored bands and tips. Notebook icons default to a tabbed cover with Color cover only on. Turn it off per notebook to tint the tabs too. Right-click → Notebook Icon and Color… lets you preview and save an icon and color together for each notebook, including the previous Classic design.

| # | Milestone | Contents | Status |
|---|---|---|---|
| M1 | **Shell** | Window, notebook/section/page tree, click-to-type movable text boxes, resizable width, autosave, format v1, new page/subpage/section/notebook, session restore, core tests | ✅ done 2026-12-10 |
| M2 | **Page editing** | Formatting bar (bold/italic/headings/lists/checklists/links), delete/duplicate boxes, multi-select, undo/redo, rename/delete/reorder pages and sections (drag in the tree), trash. Sidebar layout options rendered side by side (tree vs OneNote-style section tabs plus page list), page background presets | ✅ done 2026-12-10 (layouts, format bar, checklists, links, box menu, page undo, page looks, drag reorder, subpages, move to section, trash + restore) |
| M3 | **Cross-platform bring-up** | Android APK (Craft or androiddeployqt), Windows build in CI, mobile layout (Kirigami drawers), library location picker (SAF on Android), sync guidance | 🟡 settings page and library folder picker (desktop) done; Android APK builds (arm64); shared-storage library for Syncthing (All files access) and sync guidance (docs/SYNC.md) done 2026-12-12; runs on a real phone, phone layout (one pane at a time, Back key, touch) and phone ribbon done 2026-12-13; left: phone polish (drawing by finger, wide pages, dialog sizing, release build), Syncthing test on the phone, SAF folder picker; Windows build (Craft, MSVC 2026) runs on GitHub Actions since 2026-12-30 (installer artifact + "dev" pre-release); testing on real Windows left |
| M4 | **Ink** | Pen with pressure, highlighter, stroke and area eraser, lasso, pen presets plus custom; scene-graph renderer; `.ink.jsonl`; touch/pen panning and zoom | 🟡 core done 2026-12-10 (pen with pressure, highlighter, stroke eraser, presets, .ink.jsonl, undo); lasso select/move/resize/copy done 2026-12-13; pen gallery (pens, pencils with a distinct wood tip in the OneNote style, highlighters, custom pens, effects: rainbow/galaxy/lava/ocean/metals; fountain/brush pens, laser pointer) done 2026-12-13; area eraser with adjustable size done 2026-12-13; zoom (Ctrl+wheel/pinch) done in M5 work; two-finger pan/zoom while drawing + smoothed strokes done 2026-12-14; scene-graph renderer (tile cache) done 2026-12-14; left: tablet/touchscreen test on real hardware |
| M5 | **Images and tables** | Paste or drop images (`_assets/`, content-addressed), resize; Markdown tables inside text boxes and a table object | ✅ 2026-12-11: images (paste, drop, insert, move, resize, undo) and table objects (picker, Tab navigation, rows and columns, column resize). 2026-12-17: table tools (Enter adds rows, cell ranges, copy/paste with spreadsheets, sort, move rows/columns, header row, hidden borders, column alignment, fit/distribute widths, contextual Table ribbon tab). Markdown tables inside text boxes not planned for now |
| M6 | **Search** | SQLite FTS5 index across notebooks, search UI (Ctrl+F on the page, Ctrl+E for everything), jump to hit | ✅ 2026-12-11 (titles, text, tables; scopes; find bar with highlight and F3; index in the cache dir, rebuilt from files). OCR of pictures still a stretch goal |
| M7 | **History and conflicts** | Snapshots, page history viewer and restore, sync-conflict detection and merge | ✅ history done 2026-12-11 (versions, viewer in 2 styles, restore + undo, thinning, settings); sync 2026-12-12 (folder watching, live reload and 3-way merge of the open page, conflict copies from Syncthing/Nextcloud/Dropbox merged or offered as Merge Both / Compare / Keep Mine) |
| M8 | **OneNote import** | `dormer-onenote` (Rust, onenote.rs) → Dormer format: text, images, tables, ink, page hierarchy; import wizard for .one/.onetoc2/.onepkg | ✅ 2026-12-11 (importer/: Rust CLI on onenote_parser; .onetoc2/.one/.onepkg/folder; text, lists, to-dos, tables, pictures + OCR text, ink, attachments, subpages; staging + atomic move) |
| M9 | **OCR and release** | Text in images (Tesseract, on the device), packaging (AUR, Flathub, Windows installer, F-Droid/APK), translations, README, publishing to GitHub (`Kal-thor/dormer`) | 🟡 published on GitHub; packaging, OCR and translations to do |
| M10 | **Built-in cloud sync** | Sign in from Settings and Dormer syncs itself: Google Drive first, then OneDrive, then WebDAV for self-hosting (Nextcloud etc.). Whole library or chosen notebooks per device; files visible in the cloud drive by default. See [Built-in cloud sync](#built-in-cloud-sync-m10) | 🟡 steps 1–2 done 2026-12-25/26: sync engine + plain-folder backend; Google Drive backend, browser sign-in (keychain), Settings ▸ Sync, header sync button, tested live against Google Drive with two devices (edits, conflicts, simultaneous uploads, simultaneous first syncs); next: status icons, Android sign-in, OneDrive, WebDAV |

## Built-in cloud sync (M10)
Folder sync through outside tools (Syncthing, the OneDrive / Google Drive desktop apps) keeps working. M10 adds sync that
Dormer does itself, mainly for convenience on Android and Linux, where those providers have no good official client.

**Decisions (2026-12-25)**
- Providers, in order: **Google Drive** (the main one) → **OneDrive** → **WebDAV** (self-hosted option: Nextcloud, ownCloud,
  Synology, Apache). Several accounts at once are allowed (e.g. one notebook on Drive, another on Nextcloud).
- Files are **visible in the drive** by default (a `Dormer` folder in Google Drive, `Apps/Dormer` in OneDrive) so they can be
  browsed and backed up. Settings option to **hide them** instead (Google Drive `appDataFolder`; OneDrive / WebDAV have no
  real hidden area, so there it means a dot-folder, or the option is greyed out with a note).
- **What syncs:** the whole library, or **chosen notebooks** per device. Each notebook remembers its account and remote folder.

**Design**
- One provider-neutral `SyncEngine` + a local manifest per synced root (`{path, remote id, remote version/ETag, sha1}`, in the
  cache dir, never synced). Each run: pull remote changes → apply (clashes go through the existing `SyncMerge` three-way
  merge and conflict versions) → push local changes → record. Deletes are tombstoned. `_assets` are content-addressed, so
  they never conflict.
- Backends implement only list / changes since token / download / upload (conditional where possible) / delete / move:
  - **Google Drive** (API v3): scope `drive.file` (Dormer sees only files it created; non-sensitive, no security audit) or
    `drive.appdata` for the hidden mode. Delta via `changes.list`. Track files by **id** (names aren't unique in a folder).
    No real compare-and-swap on upload: check `headRevisionId` just before, catch races on the next pull.
  - **OneDrive** (Microsoft Graph): scope `Files.ReadWrite.AppFolder`, personal and work accounts. Delta via `delta` on the
    app folder; safe overwrites with `If-Match` on the eTag; upload sessions for files over 4 MB.
  - **WebDAV**: PROPFIND (per folder, Depth 1 fallback), ETags, `If-Match` uploads, 412 → merge and re-upload.
- Sign-in: Qt's `QtNetworkAuth` (OAuth 2 + PKCE; browser + loopback redirect on desktop, custom URI scheme on Android).
  Tokens and WebDAV passwords in the OS keychain (QtKeychain: KWallet / Secret Service, Windows Credential Manager,
  Android Keystore), never in config files.
- Synced: pages, ink, `_assets`, `.history`, `section.json` / `notebook.json` / `group.json` / `library.json`, templates.
  Not synced: search index, manifests, per-device settings.
- When: on start, on a timer while open, shortly after saves (debounced), on leaving the app (Android pause). True
  background sync on Android (WorkManager) later.

**UI**
- Settings ▸ Sync: accounts (Sign in with Google / Microsoft, Add WebDAV server), per account the remote folder, "hide
  files in the drive", interval, Wi-Fi only (Android).
- Notebook right-click ▸ Sync… (account + on/off); "Sync whole library" switch.
- Status: small indicator in the header (synced / syncing / offline / error) with last sync time; Sync Now in the command
  palette. Opening a notebook that exists remotely but not here: "Download notebooks from <account>…".

**Steps**
1. ✅ Engine + manifest + a fake in-memory backend; tests with two "devices" (reuse the `tst_sync` style). Done 2026-12-25:
   `src/core/cloudsync.*` (`CloudSync::Engine`, `RemoteBackend`, `FolderBackend` for a plain or mounted folder),
   `tests/tst_cloudsync.cpp` (folder remote and a Drive-like in-memory change feed). Conflicts become Syncthing-style
   conflict copies, so Library's existing merge handles them; local deletions are stashed in the cache; a run that would
   delete over half the synced files is refused; an edit saved during a download is kept.
2. ✅ Google Drive backend + sign-in + keychain; Settings ▸ Sync; whole library and per-notebook; visible / hidden option.
   Done 2026-12-26: `src/core/googledrive.*`, `src/ui/synccontroller.*`, `src/qml/SyncSettings.qml`, live test
   `tests/tst_googledrive.cpp` (needs `DORMER_GOOGLE_*` credentials). Drive lessons: versions are content hashes
   (racing uploads can both get the same headRevisionId); a write that raced another device's is caught afterwards
   from the revision history; twin files/folders from simultaneous creates are folded (the oldest stays, nothing is
   trashed unread); `drive.file` can't read My Drive's own metadata, so the root is addressed by alias.
3. Status indicator, Android sign-in and sync-on-open/pause, tested on the phone.
4. OneDrive backend.
5. WebDAV backend (self-hosted), tested against a local Nextcloud.

**Catches**
- App registrations (Google Cloud project, Azure app) are under the maintainer's accounts. Until Google's consent screen is verified,
  sign-in shows an "unverified app" warning and is capped at 100 users. Do the registrations at release time, like GitHub.
- First sync of a big library is many small requests (batch where the API allows, show progress).
- Don't let a desktop client (OneDrive / Drive for desktop) mirror the same folder Dormer syncs natively on one device.
  Conflict handling copes, but docs/SYNC.md should say: one syncer per device.
- Pens and saved colours are per-device settings today; syncing them via the library could come with M10.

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
| ✅ **OneNote-style right-click menus** (2026-12-31) | Pages: Cut / Copy / Paste, New Page below, Move or Copy…, Move Up/Down. Notebooks: Sync This Notebook Now (Shift+F9), Notebook Sync Status…, Open Notebook Folder, Move Up/Down, Notebook Recycle Bin, Properties…, Close This Notebook (per device; ⋮ ▸ Open Closed Notebook…). Not done: Mark as Read (needs unread tracking). | S |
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
| **Sharing / sync** | ✅ Folder sync (Syncthing etc.) with live reload and conflict merging. Next: built-in sync with Google Drive, OneDrive and WebDAV (milestone M10), real-time collaboration much later. | L |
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

