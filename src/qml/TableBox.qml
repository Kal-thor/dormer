// SPDX-License-Identifier: GPL-3.0-or-later
// A table on the page.
// Keys in a cell: Tab / Shift+Tab next/previous cell (Tab in the last cell adds a row); Enter goes down a row and adds
// one at the bottom (Enter again on that empty row leaves the table); Shift+Enter breaks the line inside the cell;
// Ctrl+Enter / Ctrl+Shift+Enter insert a row below / above; Ctrl+Alt+E / Ctrl+Alt+R a column left / right;
// Alt+Shift+arrows move the row or column; arrows cross into the next cell at the edge of the text.
// Cell ranges: drag across cells, Shift+click, Shift+arrows past the edge of the text, Ctrl+A twice. A range can be
// cleared (Delete), copied / cut as tab-separated text (spreadsheets paste it), and pasting a grid fills it.
// Drag the bar above to move, drag column edges to resize (double-click an edge fits the column to its text).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Item {
    id: table

    required property var page
    required property string objId
    required property string kind
    required property real posX
    required property real posY
    required property int zOrder
    required property var cells
    required property var columnWidths
    required property var tableStyle

    readonly property int rowCount: cells ? cells.length : 0
    readonly property int columnCount: columnWidths ? columnWidths.length : 0
    readonly property bool header: !tableStyle || tableStyle.header !== false
    readonly property bool borders: !tableStyle || tableStyle.borders !== false
    function alignOf(c) { return tableStyle && tableStyle.align ? (tableStyle.align[c] || "") : "" }
    readonly property bool dragActive: dragger.active
    // the grab bar sits above the box, outside its hover area: it needs its own hover
    readonly property bool chrome: hover.hovered || barHover.hovered || table.activeFocus || focusedCell >= 0 || dragger.active
    property int focusedCell: -1         // index (row * columns + column) of the cell being edited
    // the last cell edited (kept when focus goes to a menu or the ribbon, which act on it)
    property int curR: 0
    property int curC: 0
    property int prevR: 0 // the cell before (Shift+click ranges start there)
    property int prevC: 0
    property var pendingFocus: null      // {r, c} to focus once the grid has been rebuilt
    readonly property color lineColor: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.35)

    // ---- cell range (several cells selected) ----
    property bool rangeOn: false
    property int anchorR: 0
    property int anchorC: 0
    property int endR: 0
    property int endC: 0
    readonly property int r0: rangeOn ? Math.min(anchorR, endR) : curR
    readonly property int r1: rangeOn ? Math.max(anchorR, endR) : curR
    readonly property int c0: rangeOn ? Math.min(anchorC, endC) : curC
    readonly property int c1: rangeOn ? Math.max(anchorC, endC) : curC
    function inRange(r, c) { return rangeOn && r >= r0 && r <= r1 && c >= c0 && c <= c1 }
    function setRange(ar, ac, er, ec) {
        anchorR = clampR(ar); anchorC = clampC(ac); endR = clampR(er); endC = clampC(ec)
        rangeOn = anchorR !== endR || anchorC !== endC
        if (rangeOn)
            deselectAll()
    }
    function clearRange() { rangeOn = false }
    function clampR(r) { return Math.max(0, Math.min(rowCount - 1, r)) }
    function clampC(c) { return Math.max(0, Math.min(columnCount - 1, c)) }
    function deselectAll() {
        for (let i = 0; i < cellRepeater.count; ++i) {
            const it = cellRepeater.itemAt(i)
            if (it)
                it.edit.deselect()
        }
    }
    function selectRows() { setRange(r0, 0, r1, columnCount - 1); keepFocus() }
    function selectColumns() { setRange(0, c0, rowCount - 1, c1); keepFocus() }
    function selectAllCells() { setRange(0, 0, rowCount - 1, columnCount - 1); keepFocus() }
    // menus and the ribbon act on the range (or the current cell); put the caret back afterwards
    function keepFocus() {
        const it = cellItem(curR * columnCount + curC)
        if (it && !it.edit.activeFocus)
            it.edit.forceActiveFocus()
    }

    objectName: "table:" + objId
    x: posX
    y: posY
    // lasso resize makes boxes larger as a whole ("scale" in the page file); the preview multiplies in
    required property real objScale
    readonly property real lassoK: page.lassoScale ? page.lassoScale(objId) : 1
    scale: objScale * lassoK
    transformOrigin: Item.TopLeft
    // lasso drag/resize preview (the move itself is saved on release)
    // turned about its centre ("rot" in the page file) plus the lasso's live turn; then the lasso drag offset
    required property real objRot
    transform: [
        Rotation {
            origin.x: table.width * table.scale / 2
            origin.y: table.height * table.scale / 2
            angle: table.objRot + (table.page.lassoRotation ? table.page.lassoRotation(table.objId) : 0)
        },
        Translate {
            readonly property point d: table.page.lassoOffset ? table.page.lassoOffset(table.objId, table.posX, table.posY) : Qt.point(0, 0)
            x: d.x
            y: d.y
        }
    ]
    z: zOrder + (focusedCell >= 0 || table.activeFocus ? 100000 : 0)
    width: grid.width
    height: grid.height

    function cellItem(i) { return cellRepeater.itemAt(i) }
    function focusCell(i, atStart) {
        const c = cellItem(i)
        if (c) {
            c.edit.forceActiveFocus()
            c.edit.cursorPosition = atStart ? 0 : c.edit.length
        }
    }
    function focusAt(r, c, atStart) { focusCell(clampR(r) * columnCount + clampC(c), atStart) }
    function startEditing() { focusCell(0) }
    // Structural changes rebuild the cells; remember where the caret should go.
    function afterRebuild(r, c) {
        pendingFocus = { r: r, c: c }
        Qt.callLater(() => {
            if (pendingFocus) {
                focusCell(Math.min(pendingFocus.r, rowCount - 1) * columnCount + Math.min(pendingFocus.c, columnCount - 1))
                pendingFocus = null
            }
        })
    }
    function remove() { page.document.removeObject(objId) }
    function findTargets() {
        let out = []
        for (let i = 0; i < cellRepeater.count; ++i) {
            const c = cellRepeater.itemAt(i)
            if (c)
                out.push({ edit: c.edit, highlighter: c.finder })
        }
        return out
    }
    function rowOfCell(i) { return Math.floor(i / columnCount) }
    function colOfCell(i) { return i % columnCount }
    function insertRow(at, focusColumn) {
        clearRange()
        page.document.insertTableRow(objId, at)
        afterRebuild(at, focusColumn || 0)
    }
    function insertColumn(at, focusRow) {
        clearRange()
        page.document.insertTableColumn(objId, at)
        afterRebuild(focusRow || 0, at)
    }

    // ---- commands (right-click menu, Table ribbon tab, keys); they act on the range or the current cell ----
    function insertRowAbove() { insertRow(r0, curC) }
    function insertRowBelow() { insertRow(r1 + 1, curC) }
    function insertColumnLeft() { insertColumn(c0, curR) }
    function insertColumnRight() { insertColumn(c1 + 1, curR) }
    function deleteRows() {
        const n = r1 - r0 + 1, at = r0
        clearRange()
        if (n >= rowCount)
            return remove()
        page.document.removeTableRows(objId, at, n)
        afterRebuild(Math.min(at, rowCount - 1), curC)
    }
    function deleteColumns() {
        const n = c1 - c0 + 1, at = c0
        clearRange()
        if (n >= columnCount)
            return remove()
        page.document.removeTableColumns(objId, at, n)
        afterRebuild(curR, Math.min(at, columnCount - 1))
    }
    function moveRows(delta) {
        const first = r0, n = r1 - r0 + 1, had = rangeOn, ar = anchorR, er = endR, ac = anchorC, ec = endC
        if (!page.document.moveTableRows(objId, first, n, delta))
            return
        if (had)
            setRange(ar + delta, ac, er + delta, ec)
        afterRebuild(curR + delta, curC)
    }
    function moveColumns(delta) {
        const first = c0, n = c1 - c0 + 1, had = rangeOn, ar = anchorR, er = endR, ac = anchorC, ec = endC
        if (!page.document.moveTableColumns(objId, first, n, delta))
            return
        if (had)
            setRange(ar, ac + delta, er, ec + delta)
        afterRebuild(curR, curC + delta)
    }
    function sortBy(descending) {
        clearRange()
        page.document.sortTable(objId, curC, descending, header && rowCount > 1)
        afterRebuild(curR, curC)
    }
    function setHeader(on) { page.document.setTableOption(objId, "header", on); afterRebuild(curR, curC) }
    function setBorders(on) { page.document.setTableOption(objId, "borders", on); afterRebuild(curR, curC) }
    function setAlign(a) { page.document.setColumnAlign(objId, c0, c1 - c0 + 1, a); afterRebuild(curR, curC) }
    readonly property string currentAlign: alignOf(curC)
    function clearCells() {
        page.document.clearTableCells(objId, r0, c0, r1, c1)
        afterRebuild(curR, curC)
    }
    function cutCells() { copyCells(); clearCells() }
    // Paste a grid from the clipboard at the range (or the cell). Returns false when the clipboard isn't a grid,
    // so a plain Ctrl+V pastes text into the cell as usual.
    function pasteCells(anyText) {
        const grid = page.document.clipboardGrid(anyText)
        if (grid.length === 0)
            return false
        const fillR = rangeOn ? r1 - r0 + 1 : 1, fillC = rangeOn ? c1 - c0 + 1 : 1
        const at = { r: r0, c: c0 }
        const size = page.document.setTableCells(objId, at.r, at.c, grid, fillR, fillC)
        if (size.rows > 1 || size.columns > 1)
            setRange(at.r, at.c, at.r + size.rows - 1, at.c + size.columns - 1)
        else
            clearRange()
        afterRebuild(at.r, at.c)
        return true
    }

    // Page undo/redo from inside a cell: the page rebuilds every box (this one too), so find the table again by id
    // and put the caret back in the same cell.
    // the ribbon's Undo/Redo while a cell has the caret: the cell's typing first, then the page
    function undoStep(redo) {
        const it = cellItem(curR * columnCount + curC)
        if (it && (redo ? it.edit.canRedo : it.edit.canUndo))
            redo ? it.edit.redo() : it.edit.undo()
        else
            pageUndo(redo)
    }
    function pageUndo(redo) {
        const pg = page, id = objId, r = curR, c = curC
        if (redo)
            pg.document.redo()
        else
            pg.document.undo()
        Qt.callLater(() => {
            const t = pg.itemFor ? pg.itemFor(id) : null
            if (t && t.focusAt)
                t.focusAt(r, c)
        })
    }

    // ---- column widths ----
    readonly property string noteFamily: page.app ? page.app.noteFamily : Kirigami.Theme.defaultFont.family
    readonly property real noteSize: page.app ? page.app.noteSize : Kirigami.Theme.defaultFont.pointSize
    TextMetrics { id: metrics; font.family: table.noteFamily; font.pointSize: table.noteSize }
    TextMetrics { id: boldMetrics; font.family: table.noteFamily; font.pointSize: table.noteSize; font.bold: true }
    // `cells` is only what the table was built from: typing doesn't update it (that would rebuild the cells), so
    // read the current text from the page
    function textAt(r, c) { return String(page.document.cellText(objId, r, c)) }
    function fitWidth(c) {
        let w = 0
        for (let r = 0; r < rowCount; ++r) {
            const m = r === 0 && header && rowCount > 1 ? boldMetrics : metrics
            for (const line of textAt(r, c).split("\n")) {
                m.text = line
                w = Math.max(w, m.advanceWidth)
            }
        }
        return Math.max(40, Math.min(480, Math.ceil(w + 2 * Kirigami.Units.smallSpacing + 6)))
    }
    function fitColumns(all, newStep) {
        const ws = []
        for (let c = 0; c < columnCount; ++c)
            ws.push(all || (c >= c0 && c <= c1) ? fitWidth(c) : columnWidths[c])
        page.document.setColumnWidths(objId, ws, newStep !== false)
        afterRebuild(curR, curC)
    }
    function distributeColumns() {
        let total = 0
        for (let c = c0; c <= c1; ++c)
            total += columnWidths[c]
        const all = c1 === c0
        if (all) // one column picked: share out the whole table
            total = columnWidths.reduce((a, b) => a + b, 0)
        const ws = columnWidths.slice()
        const from = all ? 0 : c0, to = all ? columnCount - 1 : c1
        for (let c = from; c <= to; ++c)
            ws[c] = Math.round(total / (to - from + 1))
        page.document.setColumnWidths(objId, ws, true)
        afterRebuild(curR, curC)
    }

    // Enter on the last row: a new row; Enter on that row while it's still empty: leave the table (row removed,
    // the caret goes into a new text box under it).
    function enterFromLastRow(c) {
        let empty = true
        for (let i = 0; i < columnCount; ++i)
            empty = empty && textAt(rowCount - 1, i).length === 0
        if (rowCount > 1 && empty) {
            page.document.removeTableRows(objId, rowCount - 1, 1)
            const below = posY + (height - lastRowHeight()) * scale + Kirigami.Units.gridUnit
            Qt.callLater(() => page.startTextAt(posX + Kirigami.Units.smallSpacing, below + Kirigami.Units.gridUnit * 0.7))
            return
        }
        insertRow(rowCount, c)
    }
    function lastRowHeight() {
        const it = cellItem((rowCount - 1) * columnCount)
        return it ? it.height - 1 : 0
    }

    Keys.onDeletePressed: remove()
    Keys.onEscapePressed: page.forceActiveFocus()

    HoverHandler { id: hover }

    // Grab bar above the table: drag to move, click to select, right-click for the menu.
    Rectangle {
        id: bar
        HoverHandler { id: barHover }
        objectName: "tableBar"
        anchors.bottom: parent.top
        width: parent.width
        height: Kirigami.Units.largeSpacing + 2
        radius: 2
        visible: table.chrome
        color: dragger.active || table.activeFocus
            ? Kirigami.Theme.highlightColor
            : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.18)
        Row {
            anchors.centerIn: parent
            spacing: 3
            Repeater {
                model: 3
                Rectangle { width: 3; height: 3; radius: 1.5; color: Kirigami.Theme.textColor; opacity: 0.6 }
            }
        }
        DragHandler {
            id: dragger
            target: table
            cursorShape: Qt.SizeAllCursor
            xAxis.minimum: 0
            yAxis.minimum: 0
            onActiveChanged: {
                if (active)
                    return
                table.page.document.moveObject(table.objId, table.x, table.y)
                table.x = Qt.binding(() => table.posX)
                table.y = Qt.binding(() => table.posY)
            }
        }
        TapHandler { acceptedButtons: Qt.LeftButton; onTapped: table.forceActiveFocus() }
        TapHandler { acceptedButtons: Qt.RightButton; acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus; onTapped: menu.popup() }
    }

    component MenuEntry: QQC2.MenuItem { icon.color: "transparent" }
    QQC2.Menu {
        id: menu
        readonly property int nRows: table.r1 - table.r0 + 1
        readonly property int nCols: table.c1 - table.c0 + 1
        onClosed: table.keepFocus()
        MenuEntry {
            text: i18nc("@action:inmenu", "Cut Cells"); icon.source: Icons.get("edit-cut")
            visible: table.rangeOn; height: visible ? implicitHeight : 0
            onTriggered: table.cutCells()
        }
        MenuEntry {
            text: i18nc("@action:inmenu", "Copy Cells"); icon.source: Icons.get("edit-copy")
            visible: table.rangeOn; height: visible ? implicitHeight : 0
            onTriggered: table.copyCells()
        }
        MenuEntry {
            text: i18nc("@action:inmenu", "Clear Cells"); icon.source: Icons.get("edit-clear")
            visible: table.rangeOn; height: visible ? implicitHeight : 0
            onTriggered: table.clearCells()
        }
        QQC2.MenuSeparator { visible: table.rangeOn; height: visible ? implicitHeight : 0 }
        QQC2.Menu {
            title: i18nc("@title:menu", "Insert")
            MenuEntry { text: i18nc("@action:inmenu", "Row Above (Ctrl+Shift+Enter)"); icon.source: Icons.get("edit-table-insert-row-above"); onTriggered: table.insertRowAbove() }
            MenuEntry { text: i18nc("@action:inmenu", "Row Below (Ctrl+Enter)"); icon.source: Icons.get("edit-table-insert-row-below"); onTriggered: table.insertRowBelow() }
            MenuEntry { text: i18nc("@action:inmenu", "Column Left (Ctrl+Alt+E)"); icon.source: Icons.get("edit-table-insert-column-left"); onTriggered: table.insertColumnLeft() }
            MenuEntry { text: i18nc("@action:inmenu", "Column Right (Ctrl+Alt+R)"); icon.source: Icons.get("edit-table-insert-column-right"); onTriggered: table.insertColumnRight() }
        }
        QQC2.Menu {
            title: i18nc("@title:menu", "Delete")
            MenuEntry { text: i18ncp("@action:inmenu", "Row", "%1 Rows", menu.nRows); icon.source: Icons.get("edit-table-delete-row"); onTriggered: table.deleteRows() }
            MenuEntry { text: i18ncp("@action:inmenu", "Column", "%1 Columns", menu.nCols); icon.source: Icons.get("edit-table-delete-column"); onTriggered: table.deleteColumns() }
            MenuEntry { text: i18nc("@action:inmenu", "Table"); icon.source: Icons.get("edit-delete"); onTriggered: table.remove() }
        }
        QQC2.Menu {
            title: i18nc("@title:menu", "Select")
            MenuEntry { text: i18nc("@action:inmenu", "Row"); icon.source: Icons.get("edit-table-select-row"); onTriggered: table.selectRows() }
            MenuEntry { text: i18nc("@action:inmenu", "Column"); icon.source: Icons.get("edit-table-select-column"); onTriggered: table.selectColumns() }
            MenuEntry { text: i18nc("@action:inmenu", "Table"); icon.source: Icons.get("edit-select-all"); onTriggered: table.selectAllCells() }
        }
        QQC2.Menu {
            title: i18nc("@title:menu", "Move")
            MenuEntry { text: i18nc("@action:inmenu", "Row Up (Alt+Shift+Up)"); icon.source: Icons.get("go-up"); enabled: table.r0 > 0; onTriggered: table.moveRows(-1) }
            MenuEntry { text: i18nc("@action:inmenu", "Row Down (Alt+Shift+Down)"); icon.source: Icons.get("go-down"); enabled: table.r1 < table.rowCount - 1; onTriggered: table.moveRows(1) }
            MenuEntry { text: i18nc("@action:inmenu", "Column Left (Alt+Shift+Left)"); icon.source: Icons.get("go-previous"); enabled: table.c0 > 0; onTriggered: table.moveColumns(-1) }
            MenuEntry { text: i18nc("@action:inmenu", "Column Right (Alt+Shift+Right)"); icon.source: Icons.get("go-next"); enabled: table.c1 < table.columnCount - 1; onTriggered: table.moveColumns(1) }
        }
        QQC2.Menu {
            title: i18nc("@title:menu", "Sort by This Column")
            MenuEntry { text: i18nc("@action:inmenu", "A to Z, 1 to 9"); icon.source: Icons.get("view-sort-ascending"); onTriggered: table.sortBy(false) }
            MenuEntry { text: i18nc("@action:inmenu", "Z to A, 9 to 1"); icon.source: Icons.get("view-sort-descending"); onTriggered: table.sortBy(true) }
        }
        QQC2.Menu {
            title: i18nc("@title:menu", "Align Column")
            MenuEntry { text: i18nc("@action:inmenu", "Left"); icon.source: Icons.get("format-justify-left"); onTriggered: table.setAlign("") }
            MenuEntry { text: i18nc("@action:inmenu", "Centre"); icon.source: Icons.get("format-justify-center"); onTriggered: table.setAlign("center") }
            MenuEntry { text: i18nc("@action:inmenu", "Right"); icon.source: Icons.get("format-justify-right"); onTriggered: table.setAlign("right") }
        }
        QQC2.Menu {
            title: i18nc("@title:menu", "Column Width")
            MenuEntry { text: i18nc("@action:inmenu", "Fit to Contents"); icon.source: Icons.get("edit-table-fit"); onTriggered: table.fitColumns(false) }
            MenuEntry { text: i18nc("@action:inmenu", "Fit All Columns"); icon.source: Icons.get("edit-table-fit"); onTriggered: table.fitColumns(true) }
            MenuEntry { text: i18nc("@action:inmenu", "Distribute Evenly"); icon.source: Icons.get("edit-table-distribute"); onTriggered: table.distributeColumns() }
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Header Row")
            checkable: true
            checked: table.header
            onTriggered: { table.setHeader(!table.header); checked = Qt.binding(() => table.header) }
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Hide Borders")
            checkable: true
            checked: !table.borders
            onTriggered: { table.setBorders(!table.borders); checked = Qt.binding(() => !table.borders) }
        }
        QQC2.MenuSeparator {}
        MenuEntry {
            text: i18nc("@action:inmenu", "Duplicate Table")
            icon.source: Icons.get("edit-copy")
            onTriggered: table.page.document.duplicateObject(table.objId)
        }
        MenuEntry {
            text: i18nc("@action:inmenu", "Delete Table")
            icon.source: Icons.get("edit-delete")
            onTriggered: table.remove()
        }
    }

    GridLayout {
        id: grid
        columns: Math.max(1, table.columnCount)
        // cells overlap by one pixel so shared borders are drawn once
        rowSpacing: -1
        columnSpacing: -1

        Repeater {
            id: cellRepeater
            model: table.rowCount * table.columnCount
            delegate: Rectangle {
                id: cell
                required property int index
                readonly property int r: Math.floor(index / table.columnCount)
                readonly property int c: index % table.columnCount
                readonly property alias edit: cellEdit
                readonly property alias finder: cellFinder
                readonly property bool isHeader: r === 0 && table.header && table.rowCount > 1
                readonly property bool picked: table.inRange(r, c)
                FindHighlighter {
                    id: cellFinder
                    textDocument: cellEdit.textDocument
                    term: table.page.findVisible ? table.page.findTerm : ""
                    color: Qt.alpha("#ffd400", 0.55)
                }
                objectName: "cell:" + r + ":" + c
                Layout.preferredWidth: table.columnWidths[c] + 1
                Layout.fillHeight: true
                implicitHeight: cellEdit.implicitHeight + 2 * Kirigami.Units.smallSpacing
                color: picked ? Qt.alpha(Kirigami.Theme.highlightColor, 0.4)
                     : isHeader ? Qt.alpha(Kirigami.Theme.textColor, 0.05) : "transparent"
                border.width: 1
                // hidden borders still show faintly while the table is being worked on
                border.color: cellEdit.activeFocus && !table.rangeOn ? Kirigami.Theme.highlightColor
                            : table.borders ? table.lineColor
                            : table.chrome ? Qt.alpha(table.lineColor, 0.3) : "transparent"
                z: cellEdit.activeFocus ? 1 : 0 // the focus border sits on top of its neighbours

                TextEdit {
                    id: cellEdit
                    objectName: "cellText"
                    renderType: table.page.pageTextRender !== undefined ? table.page.pageTextRender : Text.NativeRendering
                    x: Kirigami.Units.smallSpacing
                    y: Kirigami.Units.smallSpacing
                    width: parent.width - 2 * Kirigami.Units.smallSpacing
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    horizontalAlignment: table.alignOf(cell.c) === "center" ? TextEdit.AlignHCenter
                                       : table.alignOf(cell.c) === "right" ? TextEdit.AlignRight : TextEdit.AlignLeft
                    selectByMouse: true
                    persistentSelection: true
                    font.family: table.noteFamily
                    font.pointSize: table.noteSize
                    font.bold: cell.isHeader
                    color: Kirigami.Theme.textColor
                    selectionColor: Kirigami.Theme.highlightColor
                    selectedTextColor: Kirigami.Theme.highlightedTextColor
                    property bool ready: false
                    Component.onCompleted: { text = table.cells[cell.r][cell.c]; ready = true }
                    onTextChanged: if (ready) table.page.document.setCell(table.objId, cell.r, cell.c, text)
                    onActiveFocusChanged: {
                        if (activeFocus) {
                            table.focusedCell = cell.index
                            table.prevR = table.curR
                            table.prevC = table.curC
                            table.curR = cell.r
                            table.curC = cell.c
                            table.page.activeTable = table
                        } else if (table.focusedCell === cell.index) {
                            table.focusedCell = -1
                        }
                    }
                    readonly property bool onFirstLine: cursorRectangle.y < 2
                    readonly property bool onLastLine: cursorRectangle.y + cursorRectangle.height > height - 2
                    // keys the app also uses elsewhere (move page, eraser) belong to the table while typing in it
                    Keys.onShortcutOverride: (event) => {
                        const m = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.ShiftModifier)
                        const arrow = [Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(event.key)
                        event.accepted = (m === (Qt.AltModifier | Qt.ShiftModifier) && arrow)
                            || (m === (Qt.ControlModifier | Qt.AltModifier) && (event.key === Qt.Key_E || event.key === Qt.Key_R))
                            || (table.rangeOn && (event.matches(StandardKey.Copy) || event.matches(StandardKey.Cut)
                                                  || event.matches(StandardKey.Paste) || event.key === Qt.Key_Delete))
                    }
                    Keys.onTabPressed: (event) => {
                        table.clearRange()
                        if (cell.index + 1 < table.rowCount * table.columnCount)
                            table.focusCell(cell.index + 1)
                        else
                            table.insertRow(table.rowCount, 0) // Tab in the last cell: new row
                    }
                    Keys.onBacktabPressed: { table.clearRange(); if (cell.index > 0) table.focusCell(cell.index - 1) }
                    Keys.onEscapePressed: {
                        if (table.rangeOn)
                            table.clearRange()
                        else
                            table.forceActiveFocus()
                    }
                    Keys.onPressed: (event) => {
                        const ctrl = event.modifiers & Qt.ControlModifier
                        const shift = event.modifiers & Qt.ShiftModifier
                        const alt = event.modifiers & Qt.AltModifier
                        const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                        const k = event.key
                        if ([Qt.Key_Shift, Qt.Key_Control, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr].includes(k))
                            return void (event.accepted = false) // a modifier alone changes nothing (mustn't drop the range)
                        event.accepted = true
                        // ---- with a range of cells ----
                        if (table.rangeOn) {
                            if (k === Qt.Key_Delete || k === Qt.Key_Backspace) { table.clearCells(); return }
                            if (event.matches(StandardKey.Copy)) { table.copyCells(); return }
                            if (event.matches(StandardKey.Cut)) { table.cutCells(); return }
                            if (event.matches(StandardKey.Paste)) { table.pasteCells(true); return }
                            if (shift && !ctrl && !alt && [Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(k)) {
                                const dr = k === Qt.Key_Up ? -1 : k === Qt.Key_Down ? 1 : 0
                                const dc = k === Qt.Key_Left ? -1 : k === Qt.Key_Right ? 1 : 0
                                table.setRange(table.anchorR, table.anchorC, table.endR + dr, table.endC + dc)
                                return
                            }
                            if (event.matches(StandardKey.SelectAll)) { table.selectAllCells(); return }
                            if (!(alt && shift))
                                table.clearRange() // anything else: back to the one cell, and the key goes on
                        }
                        // ---- rows and columns ----
                        if (ctrl && enter) {
                            if (shift)
                                table.insertRow(cell.r, cell.c)
                            else
                                table.insertRow(cell.r + 1, cell.c)
                            return
                        }
                        if (ctrl && alt && !shift && k === Qt.Key_E) { table.insertColumn(cell.c, cell.r); return }
                        if (ctrl && alt && !shift && k === Qt.Key_R) { table.insertColumn(cell.c + 1, cell.r); return }
                        if (alt && shift && !ctrl) {
                            if (k === Qt.Key_Up) { table.moveRows(-1); return }
                            if (k === Qt.Key_Down) { table.moveRows(1); return }
                            if (k === Qt.Key_Left) { table.moveColumns(-1); return }
                            if (k === Qt.Key_Right) { table.moveColumns(1); return }
                        }
                        if (enter && shift && !ctrl && !alt) { // a line break inside the cell
                            if (cellEdit.selectedText.length > 0)
                                cellEdit.remove(cellEdit.selectionStart, cellEdit.selectionEnd)
                            cellEdit.insert(cellEdit.cursorPosition, "\n")
                            return
                        }
                        if (enter && !ctrl && !alt) { // down a row; at the bottom a new row
                            if (cell.r + 1 < table.rowCount)
                                table.focusAt(cell.r + 1, cell.c)
                            else
                                table.enterFromLastRow(cell.c)
                            return
                        }
                        // ---- moving between cells ----
                        const noSel = cellEdit.selectionStart === cellEdit.selectionEnd
                        if (!ctrl && !alt && !shift) {
                            if (k === Qt.Key_Up && cellEdit.onFirstLine && cell.r > 0) { table.focusAt(cell.r - 1, cell.c); return }
                            if (k === Qt.Key_Down && cellEdit.onLastLine && cell.r + 1 < table.rowCount) { table.focusAt(cell.r + 1, cell.c); return }
                            if (k === Qt.Key_Left && noSel && cellEdit.cursorPosition === 0 && cell.index > 0) { table.focusCell(cell.index - 1); return }
                            if (k === Qt.Key_Right && noSel && cellEdit.cursorPosition === cellEdit.length
                                    && cell.index + 1 < table.rowCount * table.columnCount) { table.focusCell(cell.index + 1, true); return }
                        }
                        // Shift+arrows past the edge of the text start a range of cells
                        if (shift && !ctrl && !alt) {
                            const all = cellEdit.selectionStart === 0 && cellEdit.selectionEnd === cellEdit.length
                            if ((k === Qt.Key_Right && cellEdit.selectionEnd === cellEdit.length && cellEdit.cursorPosition === cellEdit.length && cell.c + 1 < table.columnCount)
                                    || (k === Qt.Key_Left && cellEdit.selectionStart === 0 && cellEdit.cursorPosition === 0 && cell.c > 0)
                                    || (k === Qt.Key_Down && cellEdit.onLastLine && (all || cellEdit.length === 0 || cellEdit.cursorPosition === cellEdit.length) && cell.r + 1 < table.rowCount)
                                    || (k === Qt.Key_Up && cellEdit.onFirstLine && (all || cellEdit.length === 0 || cellEdit.cursorPosition === 0) && cell.r > 0)) {
                                const dr = k === Qt.Key_Up ? -1 : k === Qt.Key_Down ? 1 : 0
                                const dc = k === Qt.Key_Left ? -1 : k === Qt.Key_Right ? 1 : 0
                                table.setRange(cell.r, cell.c, cell.r + dr, cell.c + dc)
                                return
                            }
                        }
                        // Ctrl+A: the cell's text, then (pressed again) the whole table
                        if (event.matches(StandardKey.SelectAll) && (cellEdit.length === 0
                                || (cellEdit.selectionStart === 0 && cellEdit.selectionEnd === cellEdit.length))) {
                            table.selectAllCells()
                            return
                        }
                        // a grid on the clipboard (copied from a spreadsheet or another table) fills cells
                        if (event.matches(StandardKey.Paste) && table.pasteCells(false))
                            return
                        // nothing left to undo in the cell: undo the page (row added, sort, paste…)
                        if (event.matches(StandardKey.Undo) && !cellEdit.canUndo) { table.pageUndo(false); return }
                        if (event.matches(StandardKey.Redo) && !cellEdit.canRedo) { table.pageUndo(true); return }
                        event.accepted = false
                    }
                    PointHandler {
                        target: null
                        acceptedButtons: Qt.LeftButton
                        acceptedModifiers: Qt.NoModifier
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        onActiveChanged: active ? table.rangePress(cell.r, cell.c) : (table.dragFromR = -1)
                        onPointChanged: if (active) table.rangeMove(cellEdit.mapToItem(grid, point.position))
                    }
                    PointHandler {
                        target: null
                        acceptedButtons: Qt.LeftButton
                        acceptedModifiers: Qt.ShiftModifier
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        onActiveChanged: if (active) table.rangeShiftClick(cell.r, cell.c)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        // touch taps ignore acceptedButtons, so without this every tap opened the menu
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        onTapped: {
                            // right-click outside the range: the menu is about this cell
                            if (!table.inRange(cell.r, cell.c)) {
                                table.clearRange()
                                table.curR = cell.r
                                table.curC = cell.c
                            }
                            menu.popup()
                        }
                    }
                }
            }
        }
    }

    // Dragging across cells (or Shift+click) picks a range. Each cell's TextEdit holds passive PointHandlers (a
    // parent's handlers never see a press the TextEdit took); they keep getting the moves while the TextEdit selects.
    function cellAt(p) {
        const it = grid.childAt(p.x, p.y)
        return it && it.r !== undefined ? it : null
    }
    property int dragFromR: -1
    property int dragFromC: -1
    function rangePress(r, c) {
        clearRange()
        dragFromR = r
        dragFromC = c
    }
    function rangeMove(gridPos) {
        if (dragFromR < 0)
            return
        const it = cellAt(gridPos)
        if (it && (it.r !== dragFromR || it.c !== dragFromC || rangeOn))
            setRange(dragFromR, dragFromC, it.r, it.c)
    }
    function rangeShiftClick(r, c) {
        // the clicked cell may already have taken focus (then the range starts at the one before it)
        const fromCur = curR !== r || curC !== c
        const ar = fromCur ? curR : prevR, ac = fromCur ? curC : prevC
        Qt.callLater(() => setRange(ar, ac, r, c)) // after the TextEdit's own shift-click selection
    }

    // Column edges: drag to resize the column on their left; double-click fits it to its text.
    Repeater {
        model: table.chrome ? table.columnCount : 0
        delegate: MouseArea {
            id: edge
            required property int index
            readonly property real edgeX: {
                let x = 0
                for (let i = 0; i <= index; ++i)
                    x += table.columnWidths[i]
                return x
            }
            objectName: "colEdge:" + index
            x: edgeX - width / 2 + (dragging ? delta : 0)
            y: 0
            width: Kirigami.Units.smallSpacing * 2
            height: table.height
            cursorShape: Qt.SplitHCursor
            property bool dragging: false
            property real startX: 0
            property real delta: 0
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 2
                height: parent.height
                color: Kirigami.Theme.highlightColor
                visible: edge.dragging || edge.containsMouse
            }
            hoverEnabled: true
            QQC2.ToolTip.text: i18n("Drag to resize; double-click to fit the text")
            QQC2.ToolTip.visible: containsMouse && !dragging
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay * 2
            onPressed: (mouse) => { startX = mapToItem(table, mouse.x, 0).x; delta = 0; dragging = true }
            onPositionChanged: (mouse) => {
                if (dragging)
                    delta = Math.max(32 - table.columnWidths[index], mapToItem(table, mouse.x, 0).x - startX)
            }
            onReleased: {
                dragging = false
                if (Math.abs(delta) >= 1)
                    table.page.document.setColumnWidth(table.objId, index, table.columnWidths[index] + delta)
                delta = 0
            }
            onCanceled: { dragging = false; delta = 0 }
            onDoubleClicked: table.page.document.setColumnWidth(table.objId, index, table.fitWidth(index))
        }
    }

    Component.onDestruction: {
        if (page.activeBox === table)
            page.activeBox = null
        if (page.activeTable === table)
            page.activeTable = null
    }
}
