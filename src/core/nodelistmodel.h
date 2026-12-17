// SPDX-License-Identifier: GPL-3.0-or-later
// A flat list view of one level of the Library (notebooks, a notebook's sections, or a section's pages).
// Used by the tab and pane layouts; the tree layout uses Library directly.
#pragma once
#include "library.h"
#include <QAbstractListModel>
#include <QPointer>

class NodeListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Library *library READ library WRITE setLibrary NOTIFY libraryChanged)
    // Empty: the notebooks. Otherwise the children of the node at this path.
    Q_PROPERTY(QString parentPath READ parentPath WRITE setParentPath NOTIFY parentPathChanged)
    // Include all descendants (subpages), each with a depth.
    Q_PROPERTY(bool flatten READ flatten WRITE setFlatten NOTIFY flattenChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // All sections of all notebooks, named "Notebook › Section" (ignores parentPath/flatten).
    Q_PROPERTY(bool allSections READ allSections WRITE setAllSections NOTIFY allSectionsChanged)
    // Sections under parentPath, including those inside section groups, named "Group › Section" (section tabs).
    Q_PROPERTY(bool sectionsOnly READ sectionsOnly WRITE setSectionsOnly NOTIFY sectionsOnlyChanged)
    // Notebook tree: notebooks, groups and sections (no pages) with depth; children only of expanded paths.
    Q_PROPERTY(bool structure READ structure WRITE setStructure NOTIFY structureChanged)
    Q_PROPERTY(QStringList expandedPaths READ expandedPaths WRITE setExpandedPaths NOTIFY expandedPathsChanged)
    // Flattened pages: ids of pages whose subpages are folded away.
    Q_PROPERTY(QStringList collapsedIds READ collapsedIds WRITE setCollapsedIds NOTIFY collapsedIdsChanged)
    // Flattened pages: some page has subpages (the list then keeps room for the fold arrows).
    Q_PROPERTY(bool nested READ nested NOTIFY nestedChanged)
public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, KindRole, ColorRole, IconNameRole, DepthRole, ParentPathRole, ExpandableRole, NodeIdRole, CollapsedRole, CoverOnlyRole };

    explicit NodeListModel(QObject *parent = nullptr);

    Library *library() const { return m_library; }
    void setLibrary(Library *library);
    QString parentPath() const { return m_parentPath; }
    void setParentPath(const QString &path);
    bool flatten() const { return m_flatten; }
    void setFlatten(bool flatten);
    int count() const { return int(m_items.size()); }
    bool allSections() const { return m_allSections; }
    void setAllSections(bool on);
    bool sectionsOnly() const { return m_sectionsOnly; }
    void setSectionsOnly(bool on);
    bool structure() const { return m_structure; }
    void setStructure(bool on);
    QStringList expandedPaths() const { return m_expanded; }
    void setExpandedPaths(const QStringList &paths);
    QStringList collapsedIds() const { return m_collapsed; }
    void setCollapsedIds(const QStringList &ids);
    bool nested() const { return m_nested; }
    Q_INVOKABLE int kindAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE int indexOfPath(const QString &path) const;
    Q_INVOKABLE QString pathAt(int row) const;

Q_SIGNALS:
    void libraryChanged();
    void parentPathChanged();
    void flattenChanged();
    void countChanged();
    void allSectionsChanged();
    void sectionsOnlyChanged();
    void structureChanged();
    void expandedPathsChanged();
    void collapsedIdsChanged();
    void nestedChanged();

private:
    struct Item {
        QString name, path, color, iconName, parentPath, id;
        int kind = 0;
        int depth = 0;
        bool expandable = false;
        bool collapsed = false;
        bool coverOnly = false;
    };
    void rebuild();
    void walk(const QModelIndex &parent, int depth);
    void walkStructure(const QModelIndex &parent, int depth);
    void walkSections(const QModelIndex &parent, const QString &prefix);
    Item itemFor(const QModelIndex &idx, int depth) const;

    QPointer<Library> m_library;
    QString m_parentPath;
    bool m_flatten = false;
    bool m_allSections = false;
    bool m_sectionsOnly = false;
    bool m_structure = false;
    QStringList m_expanded;
    QStringList m_collapsed;
    bool m_nested = false;
    QVector<Item> m_items;
};
