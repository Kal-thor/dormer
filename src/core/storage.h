// SPDX-License-Identifier: GPL-3.0-or-later
// Low-level helpers for the Dormer on-disk format (see docs/FORMAT.md).
#pragma once
#include <QDir>
#include <QJsonObject>
#include <QSet>
#include <QString>

namespace Storage {
inline constexpr auto NotebookFile = "notebook.json";
inline constexpr auto SectionFile = "section.json";
inline constexpr auto GroupFile = "group.json";
inline constexpr auto LibraryFile = "library.json"; // notebook order
inline constexpr auto PageSuffix = ".page.json";
inline constexpr auto InkSuffix = ".ink.jsonl";
inline constexpr auto NotebookFormat = "dormer-notebook/1";
inline constexpr auto SectionFormat = "dormer-section/1";
inline constexpr auto GroupFormat = "dormer-group/1";
inline constexpr auto PageFormat = "dormer-page/1";

// Make a display name safe as a file/folder name on Linux, Windows and Android.
QString sanitize(const QString &name, const QString &fallback = QStringLiteral("Untitled"));
// A free child name in dir: base, "base 2", "base 3", ...
QString uniqueName(const QDir &dir, const QString &base, const QString &suffix = {});
QString pageFileName(const QString &title, const QString &id);
QJsonObject readJson(const QString &path, bool *ok = nullptr);
// Atomic write (QSaveFile), pretty-printed, keys sorted: stable diffs.
bool writeJson(const QString &path, const QJsonObject &obj, QString *error = nullptr);
QString nowIso();
// "<stem>.page.json" -> "<stem>.ink.jsonl" (the page's ink strokes live next to it)
QString inkPathFor(const QString &pagePath);
// Moves a page file and its ink companion (if any). Returns false if the page file could not be moved.
bool movePageFiles(const QString &from, const QString &to);
void removePageFiles(const QString &pagePath);

// ---- assets (images etc.) ----
inline constexpr auto AssetsDir = "_assets";
// The notebook folder that holds a page (the nearest ancestor with notebook.json), or the page's folder.
QString notebookRootFor(const QString &pagePath);
// Stores bytes content-addressed in <notebook>/_assets/<sha256 prefix>.<ext>; same content -> same file.
// Returns the path relative to the notebook ("_assets/…"), or empty on failure.
QString storeAsset(const QString &notebookRoot, const QByteArray &data, const QString &ext, QString *error = nullptr);
// Copies the assets a page file references from one notebook to another (when a page changes notebook).
bool copyPageAssets(const QString &pagePath, const QString &fromRoot, const QString &toRoot);
// File names in _assets that `text` refers to ("_assets/<name>" anywhere: picture src, printout PDFs, Markdown links,
// table cells, unknown keys). Reading the raw text keeps it format-agnostic and errs on the side of "used".
QSet<QString> assetRefsIn(const QString &text);
}
