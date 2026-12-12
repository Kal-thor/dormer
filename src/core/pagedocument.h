// SPDX-License-Identifier: GPL-3.0-or-later
// PageDocument: one page file loaded for editing, exposed as a list of canvas objects. Autosaves.
#pragma once
#include <QAbstractListModel>
#include <QColor>
#include <QDateTime>
#include <QRectF>
#include <QJsonObject>
#include <QSize>
#include <QTimer>
#include <QUrl>
#include <QVector>
#include <QVariantList>
#include <atomic>
#include <memory>
#include <QtQml/qqmlregistration.h>

class PageDocument : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString pageId READ pageId NOTIFY loadedChanged)
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY titleChanged)
    Q_PROPERTY(QDateTime created READ created NOTIFY loadedChanged)
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY loadedChanged)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY dirtyChanged)
    Q_PROPERTY(qreal extentRight READ extentRight NOTIFY extentChanged)
    // ink only (the canvas measures boxes itself, at their real size)
    Q_PROPERTY(qreal inkRight MEMBER m_inkRight NOTIFY extentChanged)
    Q_PROPERTY(qreal inkBottom MEMBER m_inkBottom NOTIFY extentChanged)
    Q_PROPERTY(qreal extentBottom READ extentBottom NOTIFY extentChanged)
    Q_PROPERTY(int autosaveDelay READ autosaveDelay WRITE setAutosaveDelay NOTIFY autosaveDelayChanged)
    // Per-page look: {pattern, spacing, paper, paperColor}. Empty = use the app default.
    Q_PROPERTY(QVariantMap background READ background WRITE setBackground NOTIFY backgroundChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoStateChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoStateChanged)
    // Read-only documents (history previews) never save.
    Q_PROPERTY(bool readOnly READ isReadOnly NOTIFY readOnlyChanged)
    // Keep a version at most every N minutes (0 = no history); thin and drop versions older than N days (0 = keep).
    Q_PROPERTY(int historyMinutes READ historyMinutes WRITE setHistoryMinutes NOTIFY historyChanged)
    Q_PROPERTY(int historyKeepDays READ historyKeepDays WRITE setHistoryKeepDays NOTIFY historyChanged)
public:
    enum Roles { ObjIdRole = Qt::UserRole + 1, KindRole, PosXRole, PosYRole, BoxWidthRole, ZOrderRole, MarkdownRole,
                 BoxHeightRole, ImageUrlRole, CellsRole, ColumnWidthsRole, PrintoutRole };

    struct Object {
        QString id;
        QString kind;
        qreal x = 0, y = 0, w = 0, h = 0; // h: images only (text boxes grow with their text)
        int z = 0;
        QString markdown;
        QString src; // images: "_assets/<hash>.<ext>", relative to the notebook folder
        QVector<QStringList> cells; // tables: rows of cell text
        QVector<qreal> colWidths;   // tables
        QJsonObject raw; // unknown keys survive a load/save round trip
    };

    struct Stroke {
        QString id;
        QString tool; // "pen" | "highlighter"
        QColor color;
        qreal width = 2;
        QVector<float> pts; // x, y, pressure, t(ms) per point
        QRectF bounds;      // includes half the max width
        QJsonObject raw;
        void updateBounds();
        int pointCount() const { return int(pts.size() / 4); }
    };

    explicit PageDocument(QObject *parent = nullptr);
    ~PageDocument() override;

    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString pageId() const { return m_raw.value(QStringLiteral("id")).toString(); }
    QString title() const { return m_title; }
    void setTitle(const QString &title);
    QDateTime created() const { return m_created; }
    bool isLoaded() const { return m_loaded; }
    bool isDirty() const { return m_dirty; }
    qreal extentRight() const { return m_extentRight; }
    qreal extentBottom() const { return m_extentBottom; }
    int autosaveDelay() const { return m_timer.interval(); }
    QVariantMap background() const;
    void setBackground(const QVariantMap &background);
    void setAutosaveDelay(int ms);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QString addTextBox(qreal x, qreal y, qreal width = 0);
    Q_INVOKABLE void moveObject(const QString &id, qreal x, qreal y);
    Q_INVOKABLE void resizeObject(const QString &id, qreal width, qreal height = -1);

    // ---- images ----
    // Copies the file into the notebook's _assets folder and places it with its top-left at (x, y).
    // Accepts file:// and content:// (Android) URLs or plain paths. Returns the new object's id, or "".
    Q_INVOKABLE QString addImageFile(const QUrl &url, qreal x, qreal y, qreal maxWidth = 560);
    // Pastes an image from the clipboard (bitmap data, or copied image files). Returns the id, or "".
    Q_INVOKABLE QString pasteImage(qreal x, qreal y, qreal maxWidth = 560);
    Q_INVOKABLE bool clipboardHasImage() const;
    Q_INVOKABLE qreal heightOf(const QString &id) const;

    // ---- tables ----
    Q_INVOKABLE QString addTable(qreal x, qreal y, int rows, int columns, qreal maxWidth = 600);
    // Typing in a cell: no undo step (the cell's own undo handles it) and no model signal, so the cell keeps focus.
    Q_INVOKABLE void setCell(const QString &id, int row, int column, const QString &text);
    Q_INVOKABLE QString cellText(const QString &id, int row, int column) const;
    Q_INVOKABLE void insertTableRow(const QString &id, int at);
    Q_INVOKABLE void insertTableColumn(const QString &id, int at);
    Q_INVOKABLE void removeTableRow(const QString &id, int row);
    Q_INVOKABLE void removeTableColumn(const QString &id, int column);
    Q_INVOKABLE void setColumnWidth(const QString &id, int column, qreal width);
    Q_INVOKABLE int tableRows(const QString &id) const;
    Q_INVOKABLE int tableColumns(const QString &id) const;
    static bool isImageUrl(const QUrl &url);
    Q_INVOKABLE bool canImport(const QList<QUrl> &urls) const;
    QString addImageData(const QByteArray &data, const QString &ext, QSize natural, qreal x, qreal y, qreal maxWidth = 560);
    QString notebookRoot() const;
    // Links in text: "_assets/…" (attachments, e.g. from OneNote import) resolve inside the notebook folder.
    Q_INVOKABLE QUrl resolveLink(const QString &link) const;
    // Insert ▸ File: stores the file in the notebook's _assets and adds a text box linking to it. Returns the box id.
    Q_INVOKABLE QString addAttachment(const QUrl &file, qreal x, qreal y);
    // File printout: the PDF is kept in _assets (with a link to it above), its pages go on the page as pictures
    // `width` wide, behind everything else, each with its text (search finds it). Renders on a worker thread;
    // printoutProgress / printoutFinished report back. Returns false if it can't start.
    Q_INVOKABLE bool addPrintout(const QUrl &file, qreal x, qreal y, qreal width);
    Q_INVOKABLE void cancelPrintout();
    Q_INVOKABLE bool isPrintable(const QUrl &file) const;
    Q_INVOKABLE bool printoutAvailable() const;
    // all objects of the printout that `id` belongs to (its pages and the link above them)
    Q_INVOKABLE QStringList printoutObjects(const QString &id) const;
    Q_INVOKABLE void removeObjects(const QStringList &ids);
    // Review ▸ word count: {words, characters, textBoxes, pictures, tables, strokes}
    Q_INVOKABLE QVariantMap stats() const;
    Q_INVOKABLE void setMarkdown(const QString &id, const QString &markdown);
    Q_INVOKABLE void removeObject(const QString &id);
    Q_INVOKABLE QString duplicateObject(const QString &id);
    Q_INVOKABLE void bringToFront(const QString &id);
    Q_INVOKABLE void sendToBack(const QString &id);
    // Page-level undo: object creation/removal, moves, resizes, stacking. Text edits inside a box use
    // the box's own undo; undoing a move never reverts text typed since.
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    Q_INVOKABLE int rowOf(const QString &id) const;

    // ---- ink ----
    const QVector<Stroke> &strokes() const { return m_strokes; }
    void addStroke(Stroke stroke);
    // An erase gesture is one undo step: beginErase(), eraseAt() while moving, endErase().
    void beginErase();
    bool eraseAt(const QPointF &pagePos, qreal radius);
    void endErase();
    Q_INVOKABLE int strokeCount() const { return int(m_strokes.size()); }
    Q_INVOKABLE QString markdownOf(const QString &id) const;
    // Writes now (normally the autosave timer does this). Renames the file when the title changed.
    Q_INVOKABLE bool save();
    // Unlinked mentions → links on the page file at `path` (only box `objectId` if given), saved like an edit
    // (history included). Returns how many were linked. Not for the page that's open in an editor.
    static int linkMentionsIn(const QString &path, const QString &title, const QString &url, const QString &objectId = QString());

    // ---- history ----
    bool isReadOnly() const { return m_readOnly; }
    int historyMinutes() const { return m_historyMinutes; }
    void setHistoryMinutes(int m);
    int historyKeepDays() const { return m_historyKeepDays; }
    void setHistoryKeepDays(int d);
    // Shows an old version (read-only). pagePath is the live page (used for pictures).
    Q_INVOKABLE bool loadSnapshot(const QString &snapshotFile, const QString &pagePath);
    // Replaces this page's content with an old version, after saving the current state as a version.
    // One page-undo step; title and look come back too.
    Q_INVOKABLE bool restoreVersion(const QString &snapshotFile);

Q_SIGNALS:
    void printoutProgress(int done, int total);
    void printoutFinished(const QString &firstId, int pages, const QString &error);
    void pathChanged();
    void titleChanged();
    void loadedChanged();
    void dirtyChanged();
    void extentChanged();
    void autosaveDelayChanged();
    void undoStateChanged();
    void backgroundChanged();
    void strokesChanged();
    void readOnlyChanged();
    void historyChanged();
    // Emitted after every successful save; oldPath != newPath when the title renamed the file.
    void saved(const QString &oldPath, const QString &newPath, const QString &title);
    void saveFailed(const QString &message);
    void importFailed(const QString &message);

private:
    void load();
    void markDirty();
    void updateExtent();
    qreal m_inkRight = 0, m_inkBottom = 0;
    struct Snapshot {
        QVector<Object> objects;
        QVector<Stroke> strokes;
        bool fullText = false; // undo brings text back too (history restore); normal page undo keeps typing
    };
    void pushUndo();
    void restore(Snapshot snapshot);
    void loadInk();
    bool saveInk(const QString &pagePath, QString *error);

    QString m_path;
    QJsonObject m_raw;
    QString m_title;
    QDateTime m_created;
    QVector<Object> m_objects;
    bool m_loaded = false;
    bool m_dirty = false;
    int m_maxZ = 0;
    std::shared_ptr<std::atomic_bool> m_printoutCancel; // set while a printout renders
    void finishPrintout(const QString &pdfRel, const QString &name, const QVariantList &pages, qreal x, qreal y, qreal width);
    qreal m_extentRight = 0;
    qreal m_extentBottom = 0;
    QTimer m_timer;
    QVector<Snapshot> m_undo, m_redo;
    QVector<Stroke> m_strokes;
    bool m_inkDirty = false;
    bool m_eraseChanged = false;
    bool m_readOnly = false;
    QString m_snapshotFile;
    int m_historyMinutes = 0;
    int m_historyKeepDays = 0;
};
