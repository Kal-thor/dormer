// SPDX-License-Identifier: GPL-3.0-or-later
#include "syncmerge.h"
#include "ulid.h"

#include <QHash>
#include <algorithm>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <optional>

using namespace Qt::StringLiterals;

namespace {
using Obj = std::optional<QJsonObject>;

QHash<QString, QJsonObject> byId(const QJsonArray &a)
{
    QHash<QString, QJsonObject> h;
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        const QString id = o.value(u"id"_s).toString();
        if (!id.isEmpty())
            h.insert(id, o);
    }
    return h;
}

Obj find(const QHash<QString, QJsonObject> &h, const QString &id)
{
    const auto it = h.constFind(id);
    return it == h.cend() ? Obj() : Obj(*it);
}

int maxZ(const QJsonArray &objects)
{
    int z = 0;
    for (const QJsonValue &v : objects)
        z = std::max(z, v.toObject().value(u"z"_s).toInt());
    return z;
}

// The other side's version of a conflicting object, placed just below and to the right of the kept one.
QJsonObject sideCopy(QJsonObject o, int z)
{
    o.insert(u"id"_s, Ulid::generate());
    o.insert(u"x"_s, o.value(u"x"_s).toDouble() + 32);
    o.insert(u"y"_s, o.value(u"y"_s).toDouble() + 32);
    o.insert(u"z"_s, z);
    return o;
}

// Ids in first-seen order: `a` first, then what only `b` has.
QStringList orderedIds(const QJsonArray &a, const QJsonArray &b)
{
    QStringList ids;
    QSet<QString> seen;
    for (const QJsonArray *arr : {&a, &b})
        for (const QJsonValue &v : *arr) {
            const QString id = v.toObject().value(u"id"_s).toString();
            if (!id.isEmpty() && !seen.contains(id)) {
                seen.insert(id);
                ids << id;
            }
        }
    return ids;
}

const QSet<QString> &volatileKeys()
{
    // bookkeeping the writer sets on every save; never a reason to call two pages different
    static const QSet<QString> k{u"objects"_s, u"modified"_s, u"format"_s};
    return k;
}
} // namespace

namespace SyncMerge {

Result threeWay(const QJsonObject &basePage, const QJsonArray &baseInk,
                const QJsonObject &localPage, const QJsonArray &localInk,
                const QJsonObject &remotePage, const QJsonArray &remoteInk)
{
    Result r;
    // ---- page-level keys (title, background, unknown keys): a change on one side wins; both → local ----
    QJsonObject page = localPage;
    QSet<QString> keys;
    for (const QJsonObject *p : {&basePage, &localPage, &remotePage})
        for (auto it = p->begin(); it != p->end(); ++it)
            keys.insert(it.key());
    for (const QString &k : std::as_const(keys)) {
        if (volatileKeys().contains(k))
            continue;
        const QJsonValue b = basePage.value(k), l = localPage.value(k), rm = remotePage.value(k);
        if (l == b && rm != b) {
            if (rm.isUndefined())
                page.remove(k);
            else
                page.insert(k, rm);
        }
    }
    page.insert(u"modified"_s, std::max(localPage.value(u"modified"_s).toString(), remotePage.value(u"modified"_s).toString()));

    // ---- objects ----
    const QJsonArray bo = basePage.value(u"objects"_s).toArray(), lo = localPage.value(u"objects"_s).toArray(),
                     ro = remotePage.value(u"objects"_s).toArray();
    const auto B = byId(bo), L = byId(lo), R = byId(ro);
    int z = std::max(maxZ(lo), maxZ(ro));
    QJsonArray out, copies;
    for (const QString &id : orderedIds(lo, ro)) {
        const Obj b = find(B, id), l = find(L, id), rm = find(R, id);
        Obj take;
        if (l == rm) {
            take = l;
        } else if (l == b) {
            take = rm; // only the other device changed it (or deleted it)
            if (rm && !b)
                ++r.added;
        } else if (rm == b) {
            take = l; // only changed here
        } else if (l && rm) {
            take = l; // changed on both: keep ours, put theirs beside it
            copies.append(sideCopy(*rm, ++z));
            ++r.conflicts;
        } else {
            take = l ? l : rm; // deleted on one side, edited on the other: keep the edit
        }
        if (take)
            out.append(*take);
    }
    for (const QJsonValue &c : std::as_const(copies))
        out.append(c);
    page.insert(u"objects"_s, out);

    // ---- ink: sets of stroke ids ----
    const auto bi = byId(baseInk), ri = byId(remoteInk), li = byId(localInk);
    for (const QJsonValue &v : localInk) {
        const QString id = v.toObject().value(u"id"_s).toString();
        if (bi.contains(id) && !ri.contains(id))
            continue; // erased on the other device
        // moved or resized (lasso) on the other device only: take theirs
        if (bi.contains(id) && ri.contains(id)) {
            const QJsonObject base = bi.value(id), theirs = ri.value(id);
            if (v.toObject() == base && theirs != base) {
                r.ink.append(theirs);
                continue;
            }
        }
        r.ink.append(v);
    }
    for (const QJsonValue &v : remoteInk) {
        const QString id = v.toObject().value(u"id"_s).toString();
        if (!bi.contains(id) && !li.contains(id)) {
            r.ink.append(v); // drawn on the other device
            ++r.added;
        }
    }
    r.page = page;
    return r;
}

Result unionMerge(const QJsonObject &currentPage, const QJsonArray &currentInk,
                  const QJsonObject &otherPage, const QJsonArray &otherInk)
{
    Result r;
    r.page = currentPage;
    QJsonArray objects = currentPage.value(u"objects"_s).toArray();
    const auto C = byId(objects);
    int z = std::max(maxZ(objects), maxZ(otherPage.value(u"objects"_s).toArray()));
    for (const QJsonValue &v : otherPage.value(u"objects"_s).toArray()) {
        const QJsonObject o = v.toObject();
        const Obj c = find(C, o.value(u"id"_s).toString());
        if (!c) {
            objects.append(o);
            ++r.added;
        } else if (*c != o) {
            objects.append(sideCopy(o, ++z));
            ++r.conflicts;
        }
    }
    r.page.insert(u"objects"_s, objects);
    r.ink = currentInk;
    const auto ci = byId(currentInk);
    for (const QJsonValue &v : otherInk)
        if (!ci.contains(v.toObject().value(u"id"_s).toString())) {
            r.ink.append(v);
            ++r.added;
        }
    return r;
}

bool parseConflictName(const QString &fileName, QString *original, QString *label)
{
    // Syncthing puts its marker before the last extension; the others add a parenthesised note there.
    static const QRegularExpression syncthing(uR"(^(.+)\.sync-conflict-(\d{8})-(\d{6})-[A-Z0-9]{7}(\.[^.]+)?$)"_s);
    static const QRegularExpression copy(uR"(^(.+?) \(([^()]*conflicted copy[^()]*)\)(\.[^.]+)?$)"_s,
                                         QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = syncthing.match(fileName);
    if (m.hasMatch()) {
        if (original)
            *original = m.captured(1) + m.captured(4);
        if (label)
            *label = u"Syncthing %1-%2"_s.arg(m.captured(2), m.captured(3));
        return true;
    }
    m = copy.match(fileName);
    if (m.hasMatch()) {
        if (original)
            *original = m.captured(1) + m.captured(3);
        if (label)
            *label = m.captured(2);
        return true;
    }
    return false;
}

QJsonObject mergeMeta(const QJsonObject &current, const QJsonObject &other)
{
    QJsonObject out = current;
    for (const QString &key : {u"sections"_s, u"pages"_s, u"notebooks"_s}) {
        if (!other.value(key).isArray())
            continue;
        QJsonArray order = current.value(key).toArray();
        QSet<QString> have;
        for (const QJsonValue &v : order)
            have.insert(v.toString());
        for (const QJsonValue &v : other.value(key).toArray())
            if (!have.contains(v.toString())) {
                order.append(v);
                have.insert(v.toString());
            }
        out.insert(key, order);
    }
    if (other.value(u"tags"_s).isArray() && current.value(u"tags"_s).isArray()) {
        QJsonArray tags = current.value(u"tags"_s).toArray();
        QSet<QString> have;
        for (const QJsonValue &v : tags)
            have.insert(v.toObject().value(u"emoji"_s).toString());
        for (const QJsonValue &v : other.value(u"tags"_s).toArray())
            if (!have.contains(v.toObject().value(u"emoji"_s).toString()))
                tags.append(v);
        out.insert(u"tags"_s, tags);
    } else if (!current.contains(u"tags"_s) && other.contains(u"tags"_s)) {
        out.insert(u"tags"_s, other.value(u"tags"_s));
    }
    return out;
}

QJsonArray parseInk(const QByteArray &jsonl)
{
    QJsonArray ink;
    for (const QByteArray &line : jsonl.split('\n')) {
        const QByteArray t = line.trimmed();
        if (t.isEmpty())
            continue;
        const QJsonObject o = QJsonDocument::fromJson(t).object();
        if (!o.isEmpty())
            ink.append(o);
    }
    return ink;
}

QByteArray inkBytes(const QJsonArray &ink)
{
    QByteArray out;
    for (const QJsonValue &v : ink) {
        out += QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact);
        out += '\n';
    }
    return out;
}

} // namespace SyncMerge
