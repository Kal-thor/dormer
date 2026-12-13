// SPDX-License-Identifier: GPL-3.0-or-later
// Merging page files changed on two devices (file sync: Syncthing, Nextcloud, Dropbox…). Pure JSON in, JSON out.
//
// - threeWay: the open page changed on disk while it also had local edits. `base` is what was last loaded or
//   saved, so each side's changes are known: changes on one side win, the same change on both is taken once, and
//   when both sides changed the same object differently the local one stays and the other side's copy is placed
//   next to it (nothing is lost).
// - unionMerge: a sync tool's conflict copy (no common base known): everything from the other copy that isn't
//   in the current page is added; objects that differ are added as copies.
// - Ink strokes never change after they're drawn (erasing removes them or splits them into new ones), so ink
//   merges as sets of stroke ids.
#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace SyncMerge {
struct Result {
    QJsonObject page;
    QJsonArray ink;
    int conflicts = 0; // objects changed on both sides (the other side's copy was added)
    int added = 0;     // objects / strokes taken from the other side
};

Result threeWay(const QJsonObject &basePage, const QJsonArray &baseInk,
                const QJsonObject &localPage, const QJsonArray &localInk,
                const QJsonObject &remotePage, const QJsonArray &remoteInk);

Result unionMerge(const QJsonObject &currentPage, const QJsonArray &currentInk,
                  const QJsonObject &otherPage, const QJsonArray &otherInk);

// Sync-tool conflict copies. Recognises
//   Syncthing:          "name.sync-conflict-20261212-101500-ABCDEFG.ext"
//   Nextcloud/ownCloud: "name (conflicted copy 2026-12-12 101500).ext"
//   Dropbox:            "name (Sam's conflicted copy 2026-12-12).ext"
// Returns false for anything else. `original` is the file name the copy belongs to.
bool parseConflictName(const QString &fileName, QString *original = nullptr, QString *label = nullptr);

// notebook.json / section.json / group.json / library.json: keeps `current`, and appends ids that only the
// other copy lists to every order array ("sections", "pages", "notebooks"); tags are united by emoji.
QJsonObject mergeMeta(const QJsonObject &current, const QJsonObject &other);

// Ink file helpers: one compact JSON object per line.
QJsonArray parseInk(const QByteArray &jsonl);
QByteArray inkBytes(const QJsonArray &ink);
}
