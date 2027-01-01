// SPDX-License-Identifier: GPL-3.0-or-later
// Library: the notebook → section → page tree, read from a folder on disk.
#pragma once
#include <QAbstractItemModel>
#include <QDate>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <memory>
#include <vector>

class Library : public QAbstractItemModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString rootPath READ rootPath WRITE setRootPath NOTIFY rootPathChanged)
    Q_PROPERTY(QString defaultPath READ defaultRootPath CONSTANT)
    // True when DORMER_LIBRARY is set (dev/test runs): the folder can't be changed from the UI.
    Q_PROPERTY(bool environmentOverride READ environmentOverride CONSTANT)
    // Tag set [{emoji, label}], kept in library.json so it travels with the notebooks; built-ins until changed.
    Q_PROPERTY(QVariantList tagDefinitions READ tagDefinitions WRITE setTagDefinitions NOTIFY tagDefinitionsChanged)
    // the Draw ribbon's pen gallery, kept in library.json so it follows the notebooks to other devices; empty = defaults
    Q_PROPERTY(QVariantList pens READ pens WRITE setPens NOTIFY pensChanged)
    // File sync: watch the folders and pick up changes made elsewhere (on by default).
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    // Pages changed on two devices at once, waiting for a decision: [{pageId, path, version, title, label}].
    // `version` is the other copy, kept in the page's history (see PageHistory::storeConflict).
    Q_PROPERTY(QVariantList conflicts READ conflicts NOTIFY conflictsChanged)
    // Page templates: the built-in presets, then the user's own (<library>/_templates/), by name:
    // [{id, name, description, builtin}].
    Q_PROPERTY(QVariantList templates READ templates NOTIFY templatesChanged)
    // notebooks closed on this device (ids): left out of the tree; their files stay where they are
    Q_PROPERTY(QStringList closedNotebooks READ closedNotebooks WRITE setClosedNotebooks NOTIFY closedNotebooksChanged)
    // the closed notebooks found in the library folder: [{id, name, path, color}]
    Q_PROPERTY(QVariantList closedList READ closedList NOTIFY closedNotebooksChanged)
public:
    // Group: a section group, a folder of sections (and further groups) inside a notebook.
    // Files: only in the trash, the unused pictures and files that Tidy Notebook put there.
    enum Kind { Notebook = 0, Section = 1, Page = 2, Group = 3, Files = 4 };
    Q_ENUM(Kind)
    enum Roles { NameRole = Qt::UserRole + 1, KindRole, IdRole, PathRole, ColorRole, IconNameRole, CoverOnlyRole };

    explicit Library(QObject *parent = nullptr);
    ~Library() override;

    static QString defaultRootPath();
    static bool environmentOverride() { return qEnvironmentVariableIsSet("DORMER_LIBRARY"); }
    QString rootPath() const { return m_rootPath; }
    void setRootPath(const QString &path);

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void reload();
    QVariantList tagDefinitions() const;
    QVariantList pens() const;
    void setPens(const QVariantList &pens);
    void setTagDefinitions(const QVariantList &defs);
    Q_INVOKABLE QVariantList defaultTagDefinitions() const;
    // Creates "My Notebook / Quick Notes / Welcome" when the library is empty.
    Q_INVOKABLE bool ensureStarterContent();
    // True when the folder holds only the untouched starter notebook (a fresh install): a first sync from a cloud
    // copy that already has notebooks drops it instead of adding another "My Notebook" everywhere.
    static bool isUntouchedStarter(const QString &rootPath);
    Q_INVOKABLE QModelIndex createNotebook(const QString &name);
    // inContainer: a notebook or section group (or anything inside one: the section goes next to it).
    Q_INVOKABLE QModelIndex createSection(const QModelIndex &inContainer, const QString &name);
    Q_INVOKABLE QModelIndex createGroup(const QModelIndex &inContainer, const QString &name);
    // parent: a section (top-level page) or a page (subpage).
    Q_INVOKABLE QModelIndex createPage(const QModelIndex &parent, const QString &title = QString());
    QModelIndex createPage(const QModelIndex &parent, const QString &title, const QJsonArray &objects);

    Q_INVOKABLE QModelIndex indexForPath(const QString &path) const;
    Q_INVOKABLE QString pathForId(const QString &id) const;
    // For links: {kind, name, path, where ("Notebook › Section"), id} of any item by id; {} if it isn't in the library.
    Q_INVOKABLE QVariantMap describeId(const QString &id) const;
    // Every page in library order: [{id, title, path, where, depth}] (link picker)
    Q_INVOKABLE QVariantList pageList() const;
    Q_INVOKABLE QModelIndex notebookOf(const QModelIndex &index) const;
    Q_INVOKABLE QModelIndex sectionOf(const QModelIndex &index) const;
    Q_INVOKABLE QModelIndex firstPage(const QModelIndex &index) const;
    Q_INVOKABLE QModelIndex firstIndex() const;
    Q_INVOKABLE int kindAt(const QModelIndex &index) const;
    Q_INVOKABLE QString pathAt(const QModelIndex &index) const;
    Q_INVOKABLE QString nameAt(const QModelIndex &index) const;
    Q_INVOKABLE QString idAt(const QModelIndex &index) const;
    // Renames a notebook/section (JSON name + folder) or a page (title + file). Returns the new path.
    Q_INVOKABLE bool setNotebookAppearance(const QModelIndex &index, const QString &color, const QString &icon, bool coverOnly = true);
    Q_INVOKABLE bool coverOnlyAt(const QModelIndex &index) const { return index.data(CoverOnlyRole).toBool(); }
    Q_INVOKABLE bool setNotebookColor(const QModelIndex &index, const QString &color);
    // Notebook icon, section or section group colour (#RRGGBB). Empty: a notebook follows the icon style, a section
    // gets its palette colour back (by position), a group has no colour (the default).
    Q_INVOKABLE bool setNodeColor(const QModelIndex &index, const QString &color);
    Q_INVOKABLE QStringList sectionPalette() const;
    Q_INVOKABLE QString iconNameAt(const QModelIndex &index) const { return index.data(IconNameRole).toString(); }
    Q_INVOKABLE QString colorAt(const QModelIndex &index) const;
    Q_INVOKABLE QString defaultSectionColor(const QModelIndex &index) const;
    // Section group icon (a bundled icon name, e.g. "group-briefcase"). Empty = no icon (the default).
    Q_INVOKABLE bool setGroupIcon(const QModelIndex &index, const QString &icon);
    Q_INVOKABLE QString groupIconAt(const QModelIndex &index) const;
    Q_INVOKABLE QString renameNode(const QModelIndex &index, const QString &name);
    // Moves a page (with its subpages), section or notebook into a "_trash" folder. Never deletes files.
    Q_INVOKABLE bool removeNode(const QModelIndex &index);
    // ---- structure (each rewrites the order in notebook.json / section.json, then reloads) ----
    // Reorder a section within its notebook, or a page among its siblings.
    Q_INVOKABLE bool moveNode(const QModelIndex &index, int toRow);
    // Put a page (with its subpages) directly before `before` (adopting its parent), or at the end of its
    // section when `before` is empty. Same section only.
    Q_INVOKABLE bool placePageBefore(const QString &pagePath, const QString &beforePath);
    // +1: make it a subpage of the page above it; -1: lift it one level.
    Q_INVOKABLE bool changePageLevel(const QModelIndex &index, int delta);
    // Moves the page file(s) into another section (any notebook). Returns the page's new path ("" on failure).
    Q_INVOKABLE QString movePageToSection(const QModelIndex &page, const QModelIndex &section);
    // Drag and drop: put a page (with subpages) into `sectionPath`, before `beforePath` ("" = at the end).
    // Works across sections and notebooks. Returns the page's new path ("" on failure).
    Q_INVOKABLE QString movePage(const QString &pagePath, const QString &sectionPath, const QString &beforePath);
    // Drag and drop for sections and groups (where: 0 = before ref, 1 = after ref, 2 = into ref, a notebook or group),
    // and for notebooks (before/after another notebook; the order is kept in library.json).
    // Works across groups and notebooks (pictures and page history come along). Returns the new path ("" on failure).
    enum Where { Before = 0, After = 1, Into = 2 };
    Q_ENUM(Where)
    // A copy of a page (and its subpages) in `sectionPath`, with new ids, placed before `beforePath` (empty: at the
    // end). Pictures and ink come along. Returns the copy's path, or empty on failure.
    Q_INVOKABLE QString copyPage(const QString &pagePath, const QString &sectionPath, const QString &beforePath);
    // For Properties: {name, kind, path, sections, groups, pages, bytes, created, modified}
    Q_INVOKABLE QVariantMap nodeInfo(const QString &path) const;
    QStringList closedNotebooks() const { return m_closed; }
    void setClosedNotebooks(const QStringList &ids);
    QVariantList closedList() const;
    Q_INVOKABLE QString moveContainerItem(const QString &path, const QString &refPath, int where);
    // Can `path` be dropped there? (for drop highlighting)
    Q_INVOKABLE bool canMoveContainerItem(const QString &path, const QString &refPath, int where) const;

    // ---- trash ----
    // [{name, kind, path, notebook}] for everything in the _trash folders.
    Q_INVOKABLE QVariantList trashItems() const;
    // Puts a trashed item back where it came from (or the nearest sensible place). Returns its new path.
    Q_INVOKABLE QString restoreFromTrash(const QString &trashPath);
    // Permanently deletes one trashed item.
    Q_INVOKABLE bool deleteFromTrash(const QString &trashPath);

    // ---- tidy notebook ----
    // Files in a notebook's _assets that nothing refers to any more:
    // {notebook, files: [{name, path, size, image}], size, keptCount, keptSize}.
    // Every page file counts, and so do pages in the notebook's trash and old page versions (kept*: files only those
    // still use, so restoring them keeps working). `alsoUsed` adds names in use elsewhere (the open page's undo steps).
    Q_INVOKABLE QVariantMap unusedAssets(const QString &notebookPath, const QStringList &alsoUsed = {}) const;
    // Moves those of `names` that are still unused into the notebook's trash, as one "Unused pictures and files" item
    // (restore puts them back). Returns the trash item's path ("" if nothing moved).
    Q_INVOKABLE QString tidyAssets(const QString &notebookPath, const QStringList &names, const QStringList &alsoUsed = {});
    // Background check (a worker thread), run a little after a notebook opens: how much of _assets is unused, and with
    // autoTidyDays > 0, moves files that have been unused that long into the trash (one restorable item, as above).
    // The result arrives in unusedAssetsChecked: {notebook, count, size, tidiedCount, tidiedSize, trashItem}.
    Q_INVOKABLE void checkUnusedAssets(const QString &notebookPath, const QStringList &alsoUsed = {}, int autoTidyDays = 0);
    // The work itself, safe on any thread. The "unused for N days" clock starts when THIS device first sees a file
    // unused (kept in `recordFile`, not the file's mtime, which sync tools copy from the other device) and restarts
    // whenever a page uses it again, so a picture that arrives before its page is never old enough to go.
    static QVariantMap checkUnused(const QString &notebookPath, const QStringList &alsoUsed, int autoTidyDays,
                                   const QString &recordFile, const QDateTime &now);
    // Per device, in the cache folder: {name: first seen unused (ISO time)} for one notebook.
    static QString unusedRecordFile(const QString &notebookPath);
    static QVariantMap scanUnusedAssets(const QString &notebookPath, const QStringList &alsoUsed);

    // ---- file sync ----
    // Copies the current library into `target` (moving to a synced folder). Refuses if `target` already has
    // notebooks, so nothing gets mixed or overwritten. The old folder is left as it was.
    Q_INVOKABLE bool copyLibraryTo(const QString &target);
    bool watching() const { return m_watching; }
    void setWatching(bool on);
    QVariantList conflicts() const { return m_conflicts; }
    // Rescans the folder (a watcher calls this): merges sync-tool conflict copies, and reloads if anything changed.
    Q_INVOKABLE void rescan();
    // The waiting conflict for a page ({} if none).
    Q_INVOKABLE QVariantMap conflictFor(const QString &pageId) const;
    // Done with a conflict (merged, or ours kept): the other copy stays in history as a normal version.
    Q_INVOKABLE bool resolveConflict(const QString &versionFile);

    // ---- templates (docs/FORMAT.md "Templates") ----
    QVariantList templates() const;
    // A template's page as it would come out ({title, objects, background}), placeholders expanded for `near`'s section.
    Q_INVOKABLE QVariantMap templatePreview(const QString &templateId, const QModelIndex &near) const;
    // A new page (in a section, or as a subpage of a page) made from a template ("" = blank). Empty title = the template's.
    Q_INVOKABLE QModelIndex createPageFromTemplate(const QModelIndex &parent, const QString &templateId, const QString &title = {});
    // Saves a page as a user template (ink and pictures come along). A template with the same name is replaced.
    // `title` is the title new pages get (placeholders allowed). Returns the template id ("" on failure).
    Q_INVOKABLE QString saveAsTemplate(const QString &pagePath, const QString &name, const QString &title);
    Q_INVOKABLE bool renameTemplate(const QString &templateId, const QString &name);
    // Deletes a user template (sections using it as their default go back to blank pages).
    Q_INVOKABLE bool removeTemplate(const QString &templateId);
    // The template new pages in the section containing `index` start from ("" = blank).
    Q_INVOKABLE QString sectionTemplate(const QModelIndex &index) const;
    Q_INVOKABLE bool setSectionTemplate(const QModelIndex &index, const QString &templateId);

    // ---- page sorting ----
    // How the section containing `index` keeps its pages: "" = manual (drag to arrange), "title", "title-desc",
    // "created" (oldest first), "created-desc" (newest first), "modified-desc" (recently changed first).
    // A sorted section re-sorts as pages are added, renamed or saved; subpages are sorted under their parent.
    Q_INVOKABLE QString sectionSort(const QModelIndex &index) const;
    // Sorts now and keeps it sorted (the order is written to section.json too). "" goes back to manual, keeping the order.
    Q_INVOKABLE bool setSectionSort(const QModelIndex &index, const QString &mode);
    static QStringList sortModes();
    Q_INVOKABLE QString templatesDir() const;
    // Quick switcher: notebooks, groups, sections and pages matching `query` (fuzzy, see core/fuzzy.h), best first:
    // [{id, kind, name, nameHtml (matches in bold), where, path, recent}]. Pages in `recentIds` rank higher; an empty
    // query lists those recent pages (most recent first).
    Q_INVOKABLE QVariantList quickFind(const QString &query, const QStringList &recentIds = {}, int limit = 50) const;
    // Recent Edits: pages (not in the trash, not templates) whose page or ink file changed in the last `days` days
    // (days <= 0: all pages), newest first: [{path, id, title, notebook, section, where, modified (ms since the epoch)}]
    Q_INVOKABLE QVariantList recentPages(int days = 7) const;
    // Every section in library order: [{id, name, where ("Notebook › Group › Section"), path}]
    Q_INVOKABLE QVariantList sectionList() const;

    // ---- daily notes ----
    // The id of a section called `name` in the notebook of `near` (created if there is none).
    Q_INVOKABLE QString ensureSection(const QModelIndex &near, const QString &name);
    // The dates (yyyy-MM-dd, sorted) that have a daily note in the section.
    Q_INVOKABLE QStringList dailyDates(const QString &sectionId) const;
    // The daily note for `isoDate` in the section; made (titled with `titleFormat`, from `templateId`) when `create`.
    Q_INVOKABLE QModelIndex dailyPage(const QString &sectionId, const QString &isoDate, bool create,
                                      const QString &titleFormat = {}, const QString &templateId = {});

    // Called when a PageDocument renamed its file after a title change.
    Q_INVOKABLE void pageRenamed(const QString &oldPath, const QString &newPath, const QString &title);

Q_SIGNALS:
    void rootPathChanged();
    void closedNotebooksChanged();
    void tagDefinitionsChanged();
    void pensChanged();
    void errorOccurred(const QString &message);
    void unusedAssetsChecked(const QString &notebookPath, const QVariantMap &result);
    void watchingChanged();
    void conflictsChanged();
    void templatesChanged();
    void sectionSortChanged(const QString &sectionPath);
    // The tree changed on disk (another device): the model was reset. Find the open page again by id.
    void externallyChanged();
    // Files changed on disk (structure or not): search etc. should catch up.
    void filesChanged();
    // New conflict copies of these pages arrived (titles).
    void conflictsFound(const QStringList &titles);

private:
    QSet<QString> m_checkingAssets; // notebooks with a background unused-files check running
    struct Node {
        Kind kind = Notebook;
        QString id, name, path, color, parentPageId, created;
        QString templateId; // sections: default template for new pages
        QString daily;      // pages: the date of a daily note (yyyy-MM-dd)
        QString sortMode;   // sections: "" = manual order
        bool coverOnly = false;
        QString icon;       // empty: tabbed notebook or no group icon
        QString modified;   // pages (for sorting; not part of the sync digest)
        Node *parent = nullptr;
        std::vector<std::unique_ptr<Node>> children;
        int row() const;
    };
    bool writeAppearance(const QModelIndex &index, const QString &color, const QString *icon, bool coverOnly = false);
    Node *nodeAt(const QModelIndex &index) const;
    QModelIndex indexOf(const Node *node) const;
    std::unique_ptr<Node> loadNotebook(const QString &dir) const;
    std::unique_ptr<Node> loadSection(const QString &dir) const;
    std::unique_ptr<Node> loadGroup(const QString &dir) const;
    // sections and groups found in `container`'s folder, in its "sections" order
    void loadContainerChildren(Node *container, const QJsonObject &json) const;
    static QString metaFile(const Node *n);
    static Node *containerOf(Node *n);
    static QString whereOf(const Node *n);
    bool resolveDrop(Node *n, Node *ref, int where, Node **container, int *row) const;
    Node *findByPath(Node *from, const QString &path) const;
    static Node *ancestor(Node *n, Kind kind);
    bool appendToOrder(const QString &jsonPath, const QString &key, const QString &id);
    // createPage with extra page keys (background, daily …) merged into the new file
    QModelIndex createPageWith(const QModelIndex &parent, const QString &title, const QJsonArray &objects, const QJsonObject &extra);
    // A template's page JSON (built-in or user); `file` gets the user template's path.
    QJsonObject templateJson(const QString &templateId, QString *file = nullptr) const;
    QModelIndex createFromTemplate(const QModelIndex &parent, const QString &templateId, const QString &title, const QDate &date,
                                   const QJsonObject &extra);
    Node *findById(Node *from, const QString &id) const;
    // Re-sorts a sorted section in place (row moves, no reset) and writes the order if it changed.
    void resort(Node *section);
    static std::function<bool(const Node &, const Node &)> sortLess(const QString &mode);
    static void sortTree(Node *parent, const std::function<bool(const Node &, const Node &)> &less);
    bool writeOrder(Node *notebookOrSection);
    bool setPageParent(Node *page, const QString &parentId);
    std::unique_ptr<Node> detach(Node *n);

    void fillTree(Node *top) const;
    QByteArray digestOf(const Node *top) const;
    void watchFolders();
    int resolveSyncConflicts();
    void scanConflicts();

    std::unique_ptr<Node> m_root;
    QString m_rootPath;
    QStringList m_closed; // closed notebook ids (per device, set from the app's settings)
    QFileSystemWatcher m_watcher;
    QTimer m_rescanTimer;
    bool m_watching = true;
    QVariantList m_conflicts;
    mutable QByteArray m_pensSeen; // library.json's pens when last read or written: a sync that changes them is noticed
};
