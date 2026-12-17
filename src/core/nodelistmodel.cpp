// SPDX-License-Identifier: GPL-3.0-or-later
#include "nodelistmodel.h"
#include <algorithm>

NodeListModel::NodeListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void NodeListModel::setLibrary(Library *library)
{
    if (m_library == library)
        return;
    if (m_library)
        disconnect(m_library, nullptr, this, nullptr);
    m_library = library;
    if (m_library) {
        auto r = [this] { rebuild(); };
        connect(m_library, &QAbstractItemModel::modelReset, this, r);
        connect(m_library, &QAbstractItemModel::rowsInserted, this, r);
        connect(m_library, &QAbstractItemModel::rowsRemoved, this, r);
        connect(m_library, &QAbstractItemModel::rowsMoved, this, r);
        connect(m_library, &QAbstractItemModel::dataChanged, this, r);
    }
    rebuild();
    Q_EMIT libraryChanged();
}

void NodeListModel::setParentPath(const QString &path)
{
    if (m_parentPath == path)
        return;
    m_parentPath = path;
    rebuild();
    Q_EMIT parentPathChanged();
}

void NodeListModel::setFlatten(bool flatten)
{
    if (m_flatten == flatten)
        return;
    m_flatten = flatten;
    rebuild();
    Q_EMIT flattenChanged();
}

void NodeListModel::setAllSections(bool on)
{
    if (m_allSections == on)
        return;
    m_allSections = on;
    rebuild();
    Q_EMIT allSectionsChanged();
}

void NodeListModel::setSectionsOnly(bool on)
{
    if (m_sectionsOnly == on)
        return;
    m_sectionsOnly = on;
    rebuild();
    Q_EMIT sectionsOnlyChanged();
}

void NodeListModel::setStructure(bool on)
{
    if (m_structure == on)
        return;
    m_structure = on;
    rebuild();
    Q_EMIT structureChanged();
}

void NodeListModel::setExpandedPaths(const QStringList &paths)
{
    if (m_expanded == paths)
        return;
    m_expanded = paths;
    if (m_structure)
        rebuild();
    Q_EMIT expandedPathsChanged();
}

void NodeListModel::setCollapsedIds(const QStringList &ids)
{
    if (m_collapsed == ids)
        return;
    m_collapsed = ids;
    rebuild();
    Q_EMIT collapsedIdsChanged();
}

int NodeListModel::kindAt(int row) const
{
    return row >= 0 && row < m_items.size() ? m_items.at(row).kind : -1;
}

NodeListModel::Item NodeListModel::itemFor(const QModelIndex &idx, int depth) const
{
    Item it;
    it.name = idx.data(Library::NameRole).toString();
    it.path = idx.data(Library::PathRole).toString();
    it.color = idx.data(Library::ColorRole).toString();
    it.iconName = idx.data(Library::IconNameRole).toString();
    it.coverOnly = idx.data(Library::CoverOnlyRole).toBool();
    it.kind = idx.data(Library::KindRole).toInt();
    it.parentPath = idx.parent().data(Library::PathRole).toString();
    it.id = idx.data(Library::IdRole).toString();
    it.depth = depth;
    return it;
}

void NodeListModel::walkStructure(const QModelIndex &parent, int depth)
{
    for (int r = 0; r < m_library->rowCount(parent); ++r) {
        const QModelIndex idx = m_library->index(r, 0, parent);
        Item it = itemFor(idx, depth);
        if (it.kind == Library::Page)
            continue;
        it.expandable = it.kind == Library::Notebook || it.kind == Library::Group;
        m_items.append(it);
        if (it.expandable && m_expanded.contains(it.path))
            walkStructure(idx, depth + 1);
    }
}

void NodeListModel::walkSections(const QModelIndex &parent, const QString &prefix)
{
    for (int r = 0; r < m_library->rowCount(parent); ++r) {
        const QModelIndex idx = m_library->index(r, 0, parent);
        const int kind = idx.data(Library::KindRole).toInt();
        if (kind == Library::Section) {
            Item it = itemFor(idx, 0);
            it.name = prefix + it.name;
            m_items.append(it);
        } else if (kind == Library::Group) {
            walkSections(idx, prefix + idx.data(Library::NameRole).toString() + QStringLiteral(" › "));
        }
    }
}

QString NodeListModel::pathAt(int row) const
{
    return row >= 0 && row < m_items.size() ? m_items.at(row).path : QString();
}

void NodeListModel::walk(const QModelIndex &parent, int depth)
{
    for (int r = 0; r < m_library->rowCount(parent); ++r) {
        const QModelIndex idx = m_library->index(r, 0, parent);
        Item it;
        it.name = idx.data(Library::NameRole).toString();
        it.path = idx.data(Library::PathRole).toString();
        it.color = idx.data(Library::ColorRole).toString();
        it.iconName = idx.data(Library::IconNameRole).toString();
        it.coverOnly = idx.data(Library::CoverOnlyRole).toBool();
        it.kind = idx.data(Library::KindRole).toInt();
        it.id = idx.data(Library::IdRole).toString();
        it.depth = depth;
        if (m_flatten && it.kind == Library::Page && m_library->rowCount(idx) > 0) {
            it.expandable = true;
            it.collapsed = m_collapsed.contains(it.id);
        }
        m_items.append(it);
        if (m_flatten && !it.collapsed)
            walk(idx, depth + 1);
    }
}

void NodeListModel::rebuild()
{
    const int before = int(m_items.size());
    // Build the new list, then apply only the difference (common head and tail kept), so unfolding a group
    // doesn't recreate every row; a row being dragged must survive.
    QVector<Item> old;
    old.swap(m_items);
    if (m_library && m_allSections) {
        for (int n = 0; n < m_library->rowCount(); ++n) {
            const QModelIndex nb = m_library->index(n, 0);
            walkSections(nb, nb.data(Library::NameRole).toString() + QStringLiteral("  ›  "));
        }
    } else if (m_library && m_structure) {
        walkStructure({}, 0);
    } else if (m_library && m_sectionsOnly) {
        const QModelIndex p = m_library->indexForPath(m_parentPath);
        if (p.isValid())
            walkSections(p, QString());
    } else if (m_library) {
        if (m_parentPath.isEmpty()) {
            walk({}, 0);
        } else {
            const QModelIndex p = m_library->indexForPath(m_parentPath);
            if (p.isValid())
                walk(p, 0);
        }
    }
    QVector<Item> fresh;
    fresh.swap(m_items);
    m_items.swap(old);
    auto same = [](const Item &a, const Item &b) { return a.path == b.path; };
    int head = 0;
    while (head < m_items.size() && head < fresh.size() && same(m_items[head], fresh[head]))
        ++head;
    int tail = 0;
    while (tail < m_items.size() - head && tail < fresh.size() - head
           && same(m_items[m_items.size() - 1 - tail], fresh[fresh.size() - 1 - tail]))
        ++tail;
    const int removeCount = int(m_items.size()) - head - tail;
    const int insertCount = int(fresh.size()) - head - tail;
    if (removeCount > 0) {
        beginRemoveRows({}, head, head + removeCount - 1);
        m_items.remove(head, removeCount);
        endRemoveRows();
    }
    if (insertCount > 0) {
        beginInsertRows({}, head, head + insertCount - 1);
        for (int k = 0; k < insertCount; ++k)
            m_items.insert(head + k, fresh[head + k]);
        endInsertRows();
    }
    // names, colours, depths of kept rows may have changed
    m_items = fresh;
    if (!m_items.isEmpty())
        Q_EMIT dataChanged(index(0), index(int(m_items.size()) - 1));
    if (before != m_items.size())
        Q_EMIT countChanged();
    const bool nested = m_flatten && std::any_of(m_items.cbegin(), m_items.cend(), [](const Item &i) { return i.expandable && i.kind == Library::Page; });
    if (nested != m_nested) {
        m_nested = nested;
        Q_EMIT nestedChanged();
    }
}

int NodeListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant NodeListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    const Item &it = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return it.name;
    case PathRole: return it.path;
    case KindRole: return it.kind;
    case ColorRole: return it.color;
    case IconNameRole: return it.iconName;
    case CoverOnlyRole: return it.coverOnly;
    case DepthRole: return it.depth;
    case ParentPathRole: return it.parentPath;
    case ExpandableRole: return it.expandable;
    case NodeIdRole: return it.id;
    case CollapsedRole: return it.collapsed;
    }
    return {};
}

QHash<int, QByteArray> NodeListModel::roleNames() const
{
    return {{NameRole, "name"}, {PathRole, "path"}, {KindRole, "kind"}, {ColorRole, "color"}, {IconNameRole, "iconName"}, {CoverOnlyRole, "coverOnly"}, {DepthRole, "depth"},
            {ParentPathRole, "parentPath"}, {ExpandableRole, "expandable"}, {NodeIdRole, "nodeId"}, {CollapsedRole, "collapsed"}};
}

int NodeListModel::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items.at(i).path == path)
            return i;
    return -1;
}
