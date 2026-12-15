// SPDX-License-Identifier: GPL-3.0-or-later
// A table on the page. Tab / Shift+Tab move between cells (Tab in the last cell adds a row);
// Ctrl+Enter adds a row below; drag the bar above to move; drag column edges to resize.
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

    readonly property int rowCount: cells ? cells.length : 0
    readonly property int columnCount: columnWidths ? columnWidths.length : 0
    readonly property bool dragActive: dragger.active
    // the grab bar sits above the box, outside its hover area: it needs its own hover
    readonly property bool chrome: hover.hovered || barHover.hovered || table.activeFocus || focusedCell >= 0 || dragger.active
    property int focusedCell: -1         // index (row * columns + column) of the cell being edited
    property var pendingFocus: null      // {r, c} to focus once the grid has been rebuilt
    readonly property color lineColor: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.35)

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
    function focusCell(i) {
        const c = cellItem(i)
        if (c) {
            c.edit.forceActiveFocus()
            c.edit.cursorPosition = c.edit.length
        }
    }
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
        page.document.insertTableRow(objId, at)
        afterRebuild(at, focusColumn || 0)
    }
    function insertColumn(at, focusRow) {
        page.document.insertTableColumn(objId, at)
        afterRebuild(focusRow || 0, at)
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
        TapHandler { acceptedButtons: Qt.RightButton; acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus; onTapped: { menu.cell = -1; menu.popup() } }
    }

    QQC2.Menu {
        id: menu
        property int cell: -1
        readonly property int r: cell >= 0 ? table.rowOfCell(cell) : table.rowCount - 1
        readonly property int c: cell >= 0 ? table.colOfCell(cell) : table.columnCount - 1
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Insert Row Above")
            icon.source: Icons.get("edit-table-insert-row-above"); icon.color: "transparent"
            onTriggered: table.insertRow(menu.r, menu.c)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Insert Row Below")
            icon.source: Icons.get("edit-table-insert-row-below"); icon.color: "transparent"
            onTriggered: table.insertRow(menu.r + 1, menu.c)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Insert Column Left")
            icon.source: Icons.get("edit-table-insert-column-left"); icon.color: "transparent"
            onTriggered: table.insertColumn(menu.c, menu.r)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Insert Column Right")
            icon.source: Icons.get("edit-table-insert-column-right"); icon.color: "transparent"
            onTriggered: table.insertColumn(menu.c + 1, menu.r)
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Delete Row")
            icon.source: Icons.get("edit-table-delete-row"); icon.color: "transparent"
            onTriggered: table.page.document.removeTableRow(table.objId, menu.r)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Delete Column")
            icon.source: Icons.get("edit-table-delete-column"); icon.color: "transparent"
            onTriggered: table.page.document.removeTableColumn(table.objId, menu.c)
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Duplicate Table")
            icon.source: Icons.get("edit-copy"); icon.color: "transparent"
            onTriggered: table.page.document.duplicateObject(table.objId)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Delete Table")
            icon.source: Icons.get("edit-delete"); icon.color: "transparent"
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
                color: r === 0 && table.rowCount > 1 ? Qt.alpha(Kirigami.Theme.textColor, 0.05) : "transparent"
                border.width: 1
                border.color: cellEdit.activeFocus ? Kirigami.Theme.highlightColor : table.lineColor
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
                    selectByMouse: true
                    persistentSelection: true
                    font: Kirigami.Theme.defaultFont
                    color: Kirigami.Theme.textColor
                    selectionColor: Kirigami.Theme.highlightColor
                    selectedTextColor: Kirigami.Theme.highlightedTextColor
                    property bool ready: false
                    Component.onCompleted: { text = table.cells[cell.r][cell.c]; ready = true }
                    onTextChanged: if (ready) table.page.document.setCell(table.objId, cell.r, cell.c, text)
                    onActiveFocusChanged: {
                        if (activeFocus)
                            table.focusedCell = cell.index
                        else if (table.focusedCell === cell.index)
                            table.focusedCell = -1
                    }
                    Keys.onTabPressed: (event) => {
                        if (cell.index + 1 < table.rowCount * table.columnCount)
                            table.focusCell(cell.index + 1)
                        else
                            table.insertRow(table.rowCount, 0) // Tab in the last cell: new row
                    }
                    Keys.onBacktabPressed: if (cell.index > 0) table.focusCell(cell.index - 1)
                    Keys.onEscapePressed: table.forceActiveFocus()
                    Keys.onPressed: (event) => {
                        const ctrl = event.modifiers & Qt.ControlModifier
                        if (ctrl && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                            table.insertRow(cell.r + 1, cell.c)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Up && cellEdit.cursorRectangle.y < 2 && cell.r > 0) {
                            table.focusCell(cell.index - table.columnCount)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Down && cellEdit.cursorRectangle.y + cellEdit.cursorRectangle.height > cellEdit.height - 2
                                   && cell.r + 1 < table.rowCount) {
                            table.focusCell(cell.index + table.columnCount)
                            event.accepted = true
                        }
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        // touch taps ignore acceptedButtons, so without this every tap opened the menu
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        onTapped: { menu.cell = cell.index; menu.popup() }
                    }
                }
            }
        }
    }

    // Column edges: drag to resize the column on their left.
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
            onPressed: (mouse) => { startX = mapToItem(table, mouse.x, 0).x; delta = 0; dragging = true }
            onPositionChanged: (mouse) => {
                if (dragging)
                    delta = Math.max(32 - table.columnWidths[index], mapToItem(table, mouse.x, 0).x - startX)
            }
            onReleased: {
                dragging = false
                table.page.document.setColumnWidth(table.objId, index, table.columnWidths[index] + delta)
                delta = 0
            }
        }
    }

    Component.onDestruction: {
        if (page.activeBox === table)
            page.activeBox = null
    }
}