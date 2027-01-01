# Dormer storage format (v1)

Goals: open, documented, diffable, sync-friendly (Syncthing, Nextcloud, git), and readable without Dormer.
The files are the single source of truth. Any index (search, thumbnails) is a cache in `~/.cache/dormer`
that can be rebuilt at any time.

## Layout
```
<library>/                          default: ~/Documents/Dormer (env DORMER_LIBRARY overrides)
  _templates/                       page templates saved by the user (see "Templates"); _assets/ inside for their pictures
  library.json                      notebook order: {"format": "dormer-library/1", "notebooks": [ids], "tags": [{emoji, label}],
                                    "pens": [{id, type, color, effect, width, nib?}]}  (the Draw ribbon's pens; absent = defaults)
                                    unlisted notebooks follow, by name; "tags" absent = the built-in tag set
                                    Notebooks closed on a device (right-click ▸ Close This Notebook) stay in the folder and
                                    keep their place in "notebooks"; which ones are closed is a per-device app setting.
  Work/                             a notebook is a folder with notebook.json
    notebook.json
    _assets/                        pictures and other attachments, content-addressed: <first 20 hex of sha256>.<ext>
    .history/                       (M7) page snapshots
    Clients/                        a section group: a folder with group.json (may nest)
      group.json
      Acme/ …                       sections inside the group
    Meetings/                       a section is a folder with section.json
      section.json
      Standup~9xk2m1qa.page.json    a page: "<title>~<last 8 of id>.page.json"
      Standup~9xk2m1qa.ink.jsonl    (M4) ink strokes for that page, one per line
```
- Folders and files whose names start with `.` or `_` are never notebooks or sections.
- Display names are stored inside the JSON. Folder and file names are sanitised copies (safe on Windows and
  Android), so a notebook called `Work / Stuff` lives in the folder `Work Stuff`.
- Page files are renamed when the title changes. The `~<id>` suffix stays the same, so the id, and not the
  file name, is the stable identity.
- JSON is written atomically (write to a temporary file, then rename), indented, with sorted keys, so diffs stay
  small.
- Unknown keys are kept when Dormer saves a file, so newer versions can add fields safely.

## IDs
Each id is a [ULID](https://github.com/ulid/spec): 26 Crockford base32 characters, sortable by time.

## notebook.json
```json
{ "format": "dormer-notebook/1", "id": "01J…", "name": "Work", "color": "", "created": "2026-12-10T…Z",
  "sections": ["<section id>", "…"] }
```
`color` is the notebook icon colour (`#RRGGBB`); empty or absent uses the current icon style.
`coverOnly` (optional, default `true`; explicit `false` tints the whole icon) applies a custom colour only to the tabbed notebook’s cover, leaving the tabs neutral. Other shapes ignore it.
`icon` is optional. Missing or unknown names show the tabbed notebook (`folder-notes`). Choosing that default removes the key. Alternatives: `notebook-classic`, `notebook-spiral`, `group-book`, `group-briefcase`, `group-home`, `group-school`, `group-idea`. Changing the icon does not reset the colour.
`sections` gives the tab order. Sections that aren't listed (for example ones added by sync) come after the listed
ones, sorted by name.

## group.json (section groups)
```json
{ "format": "dormer-group/1", "id": "01J…", "name": "Clients", "color": "", "created": "…", "sections": ["<section or group id>", "…"] }
```
A section group is a folder with `group.json` inside a notebook or another group. It holds section folders and
further groups. Its `sections` list gives their order, just like `notebook.json`'s `sections`, which may list group ids
too. A trashed page records `trash.from` as the section's path relative to the notebook (`Group/Section`).
`color` (`#RRGGBB`, or `""` = none, the default) is set with right-click → Section Group Color…; it shows as a
marker like a section's and tints the group's icon.
Optional `icon` is a bundled icon name the user picked for the group (right-click → Section Group Icon…, e.g.
`"group-briefcase"`); without it the group shows no icon. Unknown names are kept and show nothing.

## section.json
```json
{ "format": "dormer-section/1", "id": "01J…", "name": "Meetings", "color": "#2E86DE", "created": "…",
  "pages": ["<page id>", "…"] }
```
`color` (`#RRGGBB`) is the section's tab colour. New sections get the next colour of a fixed palette; the user can
change it (right-click → Section Color…), and "Automatic" writes the palette colour for the section's position back.
`pages` is the flat page order across all levels. Pages that aren't listed come after, sorted by `created`.
Optional `template`: the id of the template new pages in this section start from (`builtin:…` or a user template id).
Optional `sort`: the section keeps its pages sorted: `title`, `title-desc`, `created`, `created-desc` or `modified-desc`
(subpages are sorted under their parent; titles in natural order, so "Page 2" comes before "Page 10"). Dormer still writes
the sorted order into `pages`, so readers that ignore `sort` see the same order. No `sort` = manual order.

## *.page.json
```json
{
  "format": "dormer-page/1",
  "id": "01J…", "title": "Standup", "created": "…", "modified": "…",
  "parent": null,
  "objects": [
    { "id": "01J…", "type": "text", "x": 48, "y": 140, "w": 440, "z": 1, "md": "**Hello** world" }
  ]
}
```
- `background` (optional) is the page's own look: `{"pattern": "plain|ruled|grid|dots", "spacing": 28,
  "paper": "theme|paper|white|night|custom", "paperColor": "#rrggbb"}`. If it's missing, the app default applies.
- `titleStyle` (optional) is the title's own font: `{"family": "Noto Serif", "size": 24}` (either key optional; size in
  points). Without it the title uses the app's title font (a reader setting, not stored).
- `daily` (optional) marks a daily note: its date, `"yyyy-MM-dd"`. The title is free; the date is what finds the note.
- `trash` (only on pages inside `_trash/`) is `{"from": "<section folder>", "at": "<iso time>"}` and is used by restore.
  `notebook.json` and `section.json` get `trash: {at}` when they are trashed.
- `parent` is the id of the parent page for a subpage, otherwise `null`. A subpage nests under its parent only if
  the parent comes earlier in the order, which rules out cycles.
- Coordinates are page pixels at 96 dpi. The origin is the top-left corner, and the page grows right and down
  without limit.
  - `w` = 0 means the box sizes itself automatically.
  - `z` is the stacking order.
  - Values are rounded to 0.1.
- `type: "text"`: the content is in `md`, as GitHub-flavoured Markdown (tables and task lists included).
  Empty text boxes are never written.
- `image` objects: `{ "id", "type": "image", "x", "y", "w", "h", "z", "src": "_assets/5e13…62.png", "natural": [600, 217] }`.
  `src` is relative to the **notebook** folder. The asset keeps the original file's bytes (a pasted bitmap is stored as
  PNG). Identical pictures share one file. Removing a picture from a page never deletes the asset, so undo and other
  pages keep working; Tidy Notebook moves assets no page file refers to into the notebook's trash
  (`_trash/Unused files <date>/` with a `tidy.json`); files still used by trashed pages or `.history` versions stay. Moving a page to another
  notebook copies the assets it uses.
- `table` objects: `{ "id", "type": "table", "x", "y", "w", "z", "cols": [120, 180, 180], "rows": [["Item", "Qty", "Note"], ["Milk", "2", "oat"]] }`.
  Each cell is plain text (it may contain newlines). `cols` holds the column widths, and `w` is their sum (written for
  readers). On load, rows are padded to the column count. The first row is shown as a header when there is more than one row.
  Optional table keys, written only when they differ from the default (older tables stay byte-identical):
  `"header": false` (no header row), `"borders": false` (grid lines hidden), and `"align": ["", "right", "center"]`, one entry
  per column (`""` = left).
- Optional keys written by the OneNote importer (kept by Dormer, safe to ignore): `ocr` on images (OneNote's own text
  recognition of the picture; indexed by search), `alt`, `background: true`; `imported: {from: "onenote", author}` on pages and
  `imported: {from, source, at}` in notebook.json.
- Links to `_assets/…` in Markdown (attachments) resolve inside the notebook folder.
- A lasso selection copied in Dormer goes on the clipboard as `application/x-dormer-ink`:
  `{"strokes": [stroke, …], "objects": [object, …], "root": "<notebook folder>"}` (same keys as `.ink.jsonl` lines and page
  objects; pasted items get new ids; `_assets` files are copied when `root` is another notebook), plus a PNG of the ink and
  the text boxes' Markdown as plain text for other apps. Moving, resizing or recolouring strokes keeps their ids.
- Text boxes and tables may carry `"scale": 2.5` (optional, default 1): drawn that much larger from their top-left corner
  (lasso resize). `w` stays the unscaled width, so text wraps the same; pictures change `w`/`h` instead.
- Any box may carry `"rot": 29.7` (optional, default 0): turned that many degrees clockwise about its centre (after
  `scale`). `x`/`y`/`w`/`h` describe the box before turning.
- Planned object type: `ink-group` (a reference into the `.ink.jsonl` file).

## Ink (M4): `<page>.ink.jsonl`
One stroke per line, so adding a stroke is a one-line diff:
```json
{"id":"01J…","tool":"pen","color":"#202020","width":2.0,"pts":[x,y,pressure,t, x,y,pressure,t, …]}
```
- `tool` is `pen`, `pencil` (grainy graphite; a little less thinning with pressure), `fountain` (a flat nib held at 45°:
  broad across it, thin along it), `brush` (swells with pressure, thins when fast, tapers at both ends) or `highlighter`.
  Readers that don't know `pencil`, `fountain` or `brush` can draw them as `pen`. (The laser pointer is never saved.) Erasing removes lines, or splits a stroke into new ones.
- `effect` (optional): a special ink drawn instead of the flat colour: `rainbow`, `galaxy`, `lava`, `ocean`, `gold`,
  `silver`, `rosegold` or `bronze`. `color` then holds a plain stand-in colour, so readers without effects still show
  something close. Strokes without an effect have no `effect` key.
- `nib` (optional, fountain pens): the flat nib's angle in degrees, counter-clockwise from the x axis; absent = 45.
- `shape` (optional): the stroke was drawn as a shape or straightened line: `line`, `arrow`, `double-arrow`,
  `rectangle`, `ellipse`, `triangle` or `diamond`. Its `pts` are the outline (corners, arrowhead barbs, or points
  around an ellipse) and are drawn as straight segments, not smoothed. Readers that don't know the key can draw the
  points as any other stroke. Freehand strokes have no `shape` key.
- `t` is milliseconds from the first point of the stroke.

## History (M7): `<notebook>/.history/<page id>/<UTC time>.json`
```json
{ "format": "dormer-version/1", "page": { …the page file as it was… }, "ink": [ {…stroke…}, … ] }
```
- These are plain JSON, so old versions stay readable without Dormer. The folder is keyed by page **id**, so a version list
  survives renames and moves within the notebook. The file name is the UTC time that content was saved
  (`20261211T135850Z.json`); `_1`, `_2` … are added on collisions, so name order equals time order.
- A version is written **before** a save overwrites the page, if no version was taken in the last N minutes (setting,
  default 10) and the content differs from the newest version. So history holds "the page before this editing session".
  Restoring always first stores the current state as a version, so a restore can be undone from history as well as with Ctrl+Z.
- Thinning after each new version: everything from the last 24 h stays, then one per hour for 7 days, one per day for 90
  days, then one per week. If "keep versions for" is set, anything older is deleted.
- `.history` is a dot folder, so the library tree and search ignore it. Deleting a page leaves its history behind (a later
  "tidy notebook" action will remove orphans).

## File printouts

A PDF inserted as a printout is kept whole in `_assets/<hash>.pdf`. Its pages become ordinary `image` objects
(PNG in `_assets`), stacked top to bottom behind everything else, plus a text box above them linking the PDF:

    { "type": "image", "src": "_assets/….png", "printout": { "file": "_assets/….pdf", "group": "<ulid>", "page": 1 },
      "ocr": "<the page's text layer>", … }
    { "type": "text", "md": "📄 [report.pdf](_assets/….pdf)  ·  12 pages", "printout": { "file": …, "group": …, "page": 0 }, … }

`group` ties one printout's objects together (Delete Printout removes them all). `ocr` is what search indexes
(the same key OCR of pictures will use). Without Dormer, the pages are plain PNGs and the PDF is next to them.

## Styling (beyond Markdown)

Font colour, highlight, underline, font, size and paragraph alignment are stored inside `md` as a few inline HTML
tags that most Markdown tools (Obsidian, Typora, many previewers) show as intended, and that read as plain text
anywhere else:

- `<span style="color:#d93b3b; background-color:#ffe14d; text-decoration:underline; font-family:'Noto Serif'; font-size:14pt; vertical-align:sub">…</span>`
  (only the properties that are set, always in this order; `vertical-align` is `sub` or `super` for subscript and
  superscript)
- `<u>…</u>` when underline is the only style, `<mark style="background-color:#ffe14d">…</mark>` when a highlight is
  (a plain `<mark>` reads as yellow)
- a paragraph ending in `<!--align:center-->` (or `right`, `justify`) is aligned that way; a comment, so it's
  invisible elsewhere. The same way, `<!--spacing:1.5-->` sets its line spacing (1 = single, up to 3) and
  `<!--indent:2-->` indents a plain paragraph that many steps (list items indent as nested Markdown lists instead).
  Several can follow each other, always in the order align, spacing, indent.

Only these exact forms are read back; any other HTML stays literal text. Colours are `#rrggbb`, sizes in points.
Example: `Buy <mark style="background-color:#7ce38b">oat milk</mark> **today**<!--align:center-->`

## Links

Links inside the library are ordinary Markdown links with a `dormer://` address, so they survive renames and moves
(they name ids, not paths) and stay readable as plain text:

- `dormer://page/<page id>`, `dormer://section/<id>`, `dormer://group/<id>`, `dormer://notebook/<id>`
- `dormer://page/<page id>#<text box id>.<n>.<hash>`: a paragraph. `n` is the paragraph's number in the box (0 = first),
  `hash` the first 8 hex digits of SHA-1 over its text (leading tag emoji dropped, whitespace folded, case folded).
  Opening the link looks for that hash in the box (nearest to `n` if it occurs twice), then in the page's other text
  boxes, then falls back to paragraph `n`. So it still finds the paragraph after lines were added above it.

Example: `Buy [coffee beans](dormer://page/01M9NFN6X00SQE58JFBMDJXCT9#01M9NFN6X05S9A8K8SN5S3MTV1.1.f13dd0ac)`

## Sync conflicts
Because each page is its own file, two devices only conflict when they edit the same page. Dormer watches the library
folder, so changes that arrive from another device show up without a restart.

- **Open page changed on disk.** With no unsaved edits, the new content is shown. With unsaved edits, the two are merged
  three ways against what was last loaded or saved. A change made on only one side wins, and a change made identically
  on both sides is kept once. When both sides changed the same object, ours stays and theirs is added as a copy offset
  by 32 px. Ink merges as sets of stroke ids. The disk version is stored in history first. A page whose file vanished
  (renamed or moved elsewhere) is found again by id and is never written back under its old name.
- **Conflict copies** made by sync tools are recognised by name: Syncthing `name.sync-conflict-YYYYMMDD-HHMMSS-DEVICE.ext`,
  Nextcloud/ownCloud `name (conflicted copy …).ext` and Dropbox `name (…'s conflicted copy …).ext`.
  - `*.ink.jsonl` copies are merged into the page's ink (the strokes of both), then removed.
  - `notebook.json` / `section.json` / `group.json` / `library.json` copies: the order lists gain ids only the copy
    had, and tags are united by emoji. The copy is then removed.
  - `*.page.json` copies become a history version, `<notebook>/.history/<page id>/<UTC time>_conflict-<sha1:10>.json`,
    which adds `"conflict": {"file", "label"}` to the usual version format, and the copy is removed. The name depends
    only on the copy's content, so two devices that both pick it up write the same file. While such a version exists,
    the page shows a bar with **Merge Both** (adds objects only the copy has; differing objects go beside ours),
    **Compare…** (opens it in History) and **Keep Mine**. Either decision renames it to `…_synced-<hash>.json`, an
    ordinary version. Versions waiting for a decision are never thinned.
  - A conflict copy of a page that no longer exists at all becomes the page again.

## Tags
A paragraph is tagged by one or more emoji at its start, after any heading, quote or list marker and checkbox:
`- [ ] ⭐ renew passport`, `❓ which ferry?`, `## 💡 Idea`. To Do is the Markdown checkbox itself.
An emoji anywhere else in the line is just text. The tag *set* (names, order, Ctrl+2…9) lives in `library.json` →
`tags`; a tag emoji that isn't in the set still counts and is shown by its emoji. The OneNote importer writes
⭐ ❓ ❗ and checkboxes the same way.

## Templates
A user template is an ordinary page file in `<library>/_templates/` (`<name>~<last 8 of id>.page.json`, with its
`.ink.jsonl` next to it), plus `"template": {"name": "…", "description": "…"}`. Its pictures are copied into
`_templates/_assets/` and copied again into the notebook of each page made from it. Built-in templates have ids
`builtin:meeting|daily|todo|weekly|cornell` and live in the app, not on disk.

Making a page from a template copies `objects` (fresh ids), `background` and the ink, and fills in placeholders in the
title, text boxes (`md`) and table cells:

| Placeholder | Becomes |
|---|---|
| `{{date}}` | the date in the locale's long format; for a daily note, that note's date |
| `{{date:FORMAT}}` | the date in a Qt date format, e.g. `{{date:yyyy-MM-dd}}`, `{{date:ddd d MMM}}` |
| `{{date+N}}`, `{{date-N:FORMAT}}` | N days later / earlier |
| `{{time}}`, `{{time:HH:mm}}` | the current time |
| `{{weekday}}`, `{{week}}`, `{{year}}` | weekday name, ISO week number, year |
| `{{title}}`, `{{section}}`, `{{notebook}}` | the new page's title, its section and notebook names |

Unknown placeholders are left as written. Empty list items and empty paragraphs in a template hold a single no-break
space (U+00A0), because Markdown readers drop empty items; Dormer removes it from a line once something is typed there.
