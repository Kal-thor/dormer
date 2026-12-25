// SPDX-License-Identifier: GPL-3.0-or-later
// PageDocument: one page file loaded for editing, exposed as a list of canvas objects. Autosaves.
#pragma once
#include <QAbstractListModel>
#include <QColor>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QPolygonF>
#include <QRectF>
#include <QTransform>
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
    // A daily note's date (yyyy-MM-dd), "" for other pages
    Q_PROPERTY(QString daily READ daily NOTIFY loadedChanged)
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
    // the title's own font: {family, size (points)}, either optional; empty = Settings ▸ Text's title font
    Q_PROPERTY(QVariantMap titleStyle READ titleStyle WRITE setTitleStyle NOTIFY titleStyleChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoStateChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoStateChanged)
    // Read-only documents (history previews) never save.
    Q_PROPERTY(bool readOnly READ isReadOnly NOTIFY readOnlyChanged)
    // Keep a version at most every N minutes (0 = no history); thin and drop versions older than N days (0 = keep).
    Q_PROPERTY(int historyMinutes READ historyMinutes WRITE setHistoryMinutes NOTIFY historyChanged)
    Q_PROPERTY(int historyKeepDays READ historyKeepDays WRITE setHistoryKeepDays NOTIFY historyChanged)
    // File sync: the page file disappeared from disk while open (renamed, moved or deleted on another device).
    // Nothing is written until relocate() or keepDeleted() says where it lives now.
    Q_PROPERTY(bool missing READ isMissing NOTIFY missingChanged)
public:
    enum Roles { ObjIdRole = Qt::UserRole + 1, KindRole, PosXRole, PosYRole, BoxWidthRole, ZOrderRole, MarkdownRole,
                 BoxHeightRole, ImageUrlRole, CellsRole, ColumnWidthsRole, PrintoutRole, ObjScaleRole, ObjRotRole,
                 TableStyleRole };

    struct Object {
        QString id;
        QString kind;
        qreal x = 0, y = 0, w = 0, h = 0; // h: images only (text boxes grow with their text)
        qreal scale = 1; // text boxes and tables: drawn this much larger (lasso resize); pictures change w/h instead
        qreal rot = 0;   // degrees clockwise about the box's centre (-180, 180]
        int z = 0;
        QString markdown;
        QString src; // images: "_assets/<hash>.<ext>", relative to the notebook folder
        QVector<QStringList> cells; // tables: rows of cell text
        QVector<qreal> colWidths;   // tables
        QStringList colAlign;       // tables: per column "" (left) | "center" | "right"; empty list = all left
        bool header = true;         // tables: the first row is shaded as a header (when there is more than one row)
        bool borders = true;        // tables: grid lines drawn (off: only while the table is being edited)
        QJsonObject raw; // unknown keys survive a load/save round trip
    };

    struct Stroke {
        QString id;
        QString tool; // "pen" | "pencil" | "highlighter"
        QColor color; // with an effect: a plain colour standing in for it
        QString effect; // "" or a pen effect (InkStyle::effects(): rainbow, galaxy, lava, ocean, gold, …)
        qreal nib = 45; // fountain pens: the nib's angle in degrees, counter-clockwise from the x axis
        QString shape;  // "" (freehand) or the shape it was drawn as (InkStyle::shapes()): drawn as is, not smoothed
        qreal width = 2;
        QVector<float> pts; // x, y, pressure, t(ms) per point
        QRectF bounds;      // includes half the max width
        QJsonObject raw;
        void updateBounds();
        int pointCount() const { return int(pts.size() / 4); }
    };
    // one `.ink.jsonl` line ↔ a stroke (unknown keys are kept in `raw` and written back)
    static Stroke strokeFromJson(const QJsonObject &o);
    static QJsonObject strokeToJson(const Stroke &s);

    explicit PageDocument(QObject *parent = nullptr);
    ~PageDocument() override;

    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString pageId() const { return m_raw.value(QStringLiteral("id")).toString(); }
    QString daily() const { return m_raw.value(QStringLiteral("daily")).toString(); }
    // _assets file names this page uses now or could bring back with undo/redo (Tidy Notebook keeps them).
    Q_INVOKABLE QStringList assetRefs() const;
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
    QVariantMap titleStyle() const;
    void setTitleStyle(const QVariantMap &style);
    void setAutosaveDelay(int ms);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QString addTextBox(qreal x, qreal y, qreal width = 0);
    Q_INVOKABLE void moveObject(const QString &id, qreal x, qreal y);
    Q_INVOKABLE void resizeObject(const QString &id, qreal width, qreal height = -1);
    // resize and move in one undo step (a turned box grows from its turned top-left corner)
    Q_INVOKABLE void resizeObjectAt(const QString &id, qreal width, qreal height, qreal x, qreal y);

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
    // Ranges of rows/columns, each call one undo step. Removing every row or column removes the table.
    Q_INVOKABLE void removeTableRows(const QString &id, int first, int count);
    Q_INVOKABLE void removeTableColumns(const QString &id, int first, int count);
    // Moves a block of rows/columns one step (delta -1 or +1). Returns false at the edge.
    Q_INVOKABLE bool moveTableRows(const QString &id, int first, int count, int delta);
    Q_INVOKABLE bool moveTableColumns(const QString &id, int first, int count, int delta);
    // Sorts the rows by a column (natural order, case-insensitive, empty cells last); keepHeader leaves row 0.
    Q_INVOKABLE void sortTable(const QString &id, int column, bool descending, bool keepHeader);
    // Writes a grid of text (rows of strings) at (row, column), growing the table as needed. One undo step.
    // A 1×1 grid with fill = {rows, columns} > 1 fills that whole range with the one value.
    Q_INVOKABLE QVariantMap setTableCells(const QString &id, int row, int column, const QVariantList &grid,
                                          int fillRows = 1, int fillColumns = 1);
    Q_INVOKABLE void clearTableCells(const QString &id, int r0, int c0, int r1, int c1);
    // Cells r0..r1 × c0..c1 to the clipboard as tab-separated text (what spreadsheets paste) plus an HTML table.
    Q_INVOKABLE void copyTableCells(const QString &id, int r0, int c0, int r1, int c1);
    // The clipboard's text as a grid, or [] when it isn't one: needs a tab unless `anyText`.
    Q_INVOKABLE QVariantList clipboardGrid(bool anyText = false) const;
    // A new table from tab-separated clipboard text (pasted from a spreadsheet). Returns its id, or "".
    Q_INVOKABLE QString addTableFromClipboard(qreal x, qreal y);
    // "header" / "borders" on or off; one undo step.
    Q_INVOKABLE void setTableOption(const QString &id, const QString &key, bool on);
    Q_INVOKABLE void setColumnAlign(const QString &id, int first, int count, const QString &align);
    // All column widths at once (fit to contents, distribute evenly). newStep=false folds into the last undo step.
    Q_INVOKABLE void setColumnWidths(const QString &id, const QVariantList &widths, bool newStep = true);
    // Tab-separated text with spreadsheet quoting (cells holding tabs, line breaks or quotes are "quoted").
    static QVector<QStringList> parseGrid(const QString &text, bool requireTabs);
    static QString gridToTsv(const QVector<QStringList> &grid);
    static QString gridToHtml(const QVector<QStringList> &grid);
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
    bool eraseAt(const QPointF &pagePos, qreal radius);       // removes every stroke it touches
    bool eraseAreaAt(const QPointF &pagePos, qreal radius);   // cuts away only the ink under the circle
    void endErase();
    void cancelErase(); // puts back what this erase gesture removed, leaving no undo step
    // ---- ink selection (lasso) ----
    // Strokes mostly inside the closed polygon (page coordinates): at least 60 % of their points.
    QStringList strokesInPolygon(const QPolygonF &polygon) const;
    // The topmost stroke within `radius` of pos ("" if none).
    QString strokeAt(const QPointF &pos, qreal radius) const;
    QRectF strokesBounds(const QStringList &ids) const;
    // Each of these is one undo step. widthScale multiplies the stroke widths (resizing).
    void transformStrokes(const QStringList &ids, const QTransform &transform, qreal widthScale = 1);
    Q_INVOKABLE void moveStrokes(const QStringList &ids, qreal dx, qreal dy);
    // Insert Space (OneNote): every box whose top is at or below `y`, and every stroke whose bounds start there, moves
    // down by `dy`. A negative `dy` removes space, but never pulls anything above `y` (things straddling `y` stay put).
    // One undo step. Returns how far things actually moved (0 if nothing did).
    Q_INVOKABLE qreal insertSpace(qreal y, qreal dy);
    // How much space insertSpace(y, -d) can take out: from `y` down to the highest box/stroke top below it (0 if none).
    Q_INVOKABLE qreal spaceLimit(qreal y) const;
    Q_INVOKABLE void removeStrokes(const QStringList &ids);
    QJsonArray strokesJson(const QStringList &ids) const;
    // Adds copies of `strokes` (new ids) shifted by `offset`; returns the new ids.
    QStringList insertStrokes(const QJsonArray &strokes, const QPointF &offset);
    // Mixed selections (lasso: strokes plus text boxes, pictures, tables), each call one undo step.
    // Objects keep their shape: their centre follows the transform and they grow by `scale` (pictures through w/h,
    // text boxes and tables through their `scale`); a rotation moves them round without turning them.
    // `rects` are the objects' drawn rectangles (text box heights only exist in the UI; missing ones are estimated).
    // Calls with the same non-empty `mergeKey` within 1.5 s share one undo step (arrow-key nudges).
    void transformSelection(const QStringList &strokeIds, const QStringList &objectIds, const QTransform &transform, qreal scale = 1,
                            const QHash<QString, QRectF> &rects = {}, const QString &mergeKey = QString());
    // where an object drawn at `rect` ends up under the transform (shared with the ink layer's live preview)
    static QRectF transformedRect(const QRectF &rect, const QTransform &transform, qreal scale);
    // the turn a transform adds (degrees clockwise), and a rect turned about its centre
    static qreal transformAngle(const QTransform &transform);
    static QPolygonF turnedRect(const QRectF &rect, qreal degrees);
    static qreal normalAngle(qreal degrees); // into (-180, 180], tiny turns snap to 0
    void removeSelection(const QStringList &strokeIds, const QStringList &objectIds);
    // {"strokes": [...], "objects": [...], "root": notebook folder (so pictures can follow to another notebook)}
    QJsonObject selectionJson(const QStringList &strokeIds, const QStringList &objectIds) const;
    // Adds copies (new ids, objects on top) shifted by offset; copies _assets files from another notebook.
    // Returns {strokes: [ids], objects: [ids]}.
    QVariantMap insertSelection(const QJsonObject &selection, const QPointF &offset);
    // Recolour (valid colour) and/or re-width (width > 0, only strokes made with `widthTool`) strokes; one undo step.
    void setStrokeStyle(const QStringList &ids, const QColor &color, qreal width = 0, const QString &widthTool = QString());
    // gives the strokes another pen's whole look (kind, colour, effect, width); one undo step
    void restyleStrokes(const QStringList &ids, const QString &tool, const QColor &color, const QString &effect, qreal width);
    // lasso rule for objects: at least 60 % of a 3×3 grid of points over the rectangle inside the polygon
    static bool rectInPolygon(const QRectF &rect, const QPolygonF &polygon, qreal degrees = 0); // rect turned about its centre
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

    // ---- file sync (see syncmerge.h) ----
    bool isMissing() const { return m_missing; }
    // Compares the files on disk with what was last loaded or saved (a file watcher calls this). Untouched page:
    // the new content is shown. Unsaved edits: both sides are merged (3-way), the disk version goes to history.
    Q_INVOKABLE void checkDisk();
    // The library found the page under a new file name after a sync: follow it without writing the old one.
    Q_INVOKABLE void relocate(const QString &newPath);
    // Another device deleted the open page: write it back where it was (returns false if its folder is gone).
    Q_INVOKABLE bool keepDeleted();
    // Adds another copy of this page (a sync conflict copy, or a history version) to it: one undo step.
    // Returns {added, conflicts} (conflicts = objects that differ; the other copy's version goes beside ours).
    Q_INVOKABLE QVariantMap mergeFrom(const QString &file);
    // This page as it would be saved.
    QJsonObject pageJson() const;
    QJsonArray inkJson() const;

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
    void titleStyleChanged();
    void strokesChanged();
    void readOnlyChanged();
    void historyChanged();
    void missingChanged();
    // The page was reloaded or merged from disk (another device). conflicts > 0: both sides changed the same
    // object; the other device's version was placed beside ours.
    void externallyChanged(int conflicts);
    // Emitted after every successful save; oldPath != newPath when the title renamed the file.
    void saved(const QString &oldPath, const QString &newPath, const QString &title);
    void saveFailed(const QString &message);
    void importFailed(const QString &message);

private:
    void load();
    static Object objectFromJson(const QJsonObject &o);
    static QJsonObject objectToJson(const Object &o);
    // Replaces the content with `page` + `ink`, updating only the rows that changed (open editors survive).
    void applyJson(const QJsonObject &page, const QJsonArray &ink);
    QByteArray diskStamp() const;
    void rememberBase();
    void watchFiles();
    void setMissing(bool missing);
    QFileSystemWatcher m_watcher;
    QTimer m_diskTimer;
    QJsonObject m_basePage; // last loaded/saved state: the common ancestor for a 3-way merge
    QJsonArray m_baseInk;
    QByteArray m_stamp;     // hash of the files as last loaded/saved ("" = not on disk yet)
    bool m_missing = false;
    int m_diskRetries = 0;
    void markDirty();
    void updateExtent();
    qreal m_inkRight = 0, m_inkBottom = 0;
    struct Snapshot {
        QVector<Object> objects;
        QVector<Stroke> strokes;
        bool fullText = false; // undo brings text back too (history restore); normal page undo keeps typing
        QString contentId;     // this table's cells come back too (sort, paste, clear: the step was about content)
    };
    void pushUndo(const QString &contentId = {});
    void emitTable(int row, bool widths = false);
    QString m_mergeKey;       // last undo step that later calls with the same key may extend
    qint64 m_mergeAt = 0;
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
