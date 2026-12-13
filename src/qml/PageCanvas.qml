// SPDX-License-Identifier: GPL-3.0-or-later
// The free-form page: click anywhere to start a text box.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import Qt.labs.qmlmodels
import org.kde.kirigami as Kirigami
import Dormer

Item {
    id: canvas

    required property PageDocument document
    // History previews: nothing on the page can be changed.
    readonly property bool readOnly: document.readOnly
    // Extra UI the app puts above / beside the page (history timeline or panel).
    property Component topComponent: null
    property Component sideComponent: null
    // the app window: the ribbon's History/Review/View buttons call into it
    property var app: null
    property string readOnlyText: ""
    // The text box most recently edited (format bar target).
    property var activeBox: null
    // vertical scroll position (back/forward after following a link restores it)
    property alias scrollY: flick.contentY

    // ---- ink ----
    property string tool: "none"
    // Presets; "auto" ink follows the page's text colour (dark on light paper, light on dark).
    readonly property var penColors: [
        { key: "auto", color: Kirigami.Theme.textColor, label: i18nc("pen colour", "Ink (matches the page)") },
        { key: "blue", color: "#2e6fd8", label: i18nc("pen colour", "Blue") },
        { key: "red", color: "#d93b3b", label: i18nc("pen colour", "Red") },
        { key: "green", color: "#2e9e5b", label: i18nc("pen colour", "Green") },
        { key: "custom", color: "", label: i18nc("pen colour", "Custom colour…") }
    ]
    readonly property var highlighterColors: [
        { key: "yellow", color: "#ffe14d", label: i18nc("highlighter colour", "Yellow") },
        { key: "green", color: "#7ce38b", label: i18nc("highlighter colour", "Green") },
        { key: "pink", color: "#ff8ad8", label: i18nc("highlighter colour", "Pink") },
        { key: "blue", color: "#7cc8ff", label: i18nc("highlighter colour", "Blue") },
        { key: "custom", color: "", label: i18nc("highlighter colour", "Custom colour…") }
    ]
    readonly property var penWidths: [
        { key: 1.5, label: i18nc("pen width", "Fine") },
        { key: 2.5, label: i18nc("pen width", "Medium") },
        { key: 4, label: i18nc("pen width", "Bold") }
    ]
    readonly property var highlighterWidths: [
        { key: 12, label: i18nc("highlighter width", "Thin") },
        { key: 18, label: i18nc("highlighter width", "Medium") },
        { key: 26, label: i18nc("highlighter width", "Wide") }
    ]
    Settings {
        id: inkSettings
        category: "Ink"
        property string penColor: "auto"
        property string penCustom: "#6a3fb5"
        property real penWidth: 2.5
        property string hlColor: "yellow"
        property string hlCustom: "#ffb347"
        property real hlWidth: 18
    }
    function colorFor(list, key, custom) {
        if (key === "custom")
            return custom
        for (const c of list)
            if (c.key === key)
                return c.color
        return list[0].color
    }
    readonly property bool isPen: tool === "pen"
    // "auto" ink is dark where the pen is over a file printout (white paper), like text there
    property bool inkOverPrintout: false
    readonly property color inkColor: isPen ? (inkSettings.penColor === "auto" && inkOverPrintout ? "#1f1f1f"
                                                : colorFor(penColors, inkSettings.penColor, inkSettings.penCustom))
                                            : colorFor(highlighterColors, inkSettings.hlColor, inkSettings.hlCustom)
    function pickTool(t) {
        tool = t
        if (t !== "none")
            canvas.forceActiveFocus() // leave any text box
    }
    Shortcut { sequence: "Ctrl+Alt+D"; enabled: !canvas.readOnly; onActivated: canvas.pickTool(canvas.tool === "pen" ? "none" : "pen") }
    Shortcut { sequence: "Ctrl+Alt+H"; enabled: !canvas.readOnly; onActivated: canvas.pickTool(canvas.tool === "highlighter" ? "none" : "highlighter") }
    Shortcut { sequence: "Ctrl+Alt+E"; enabled: !canvas.readOnly; onActivated: canvas.pickTool(canvas.tool === "eraser" ? "none" : "eraser") }
    Shortcut { sequence: "Ctrl+Alt+S"; enabled: !canvas.readOnly; onActivated: canvas.pickTool(canvas.tool === "lasso" ? "none" : "lasso") }
    // Esc drops an ink selection first, then goes back to typing
    Shortcut {
        sequence: "Escape"
        enabled: canvas.tool !== "none"
        onActivated: ink.hasSelection ? ink.clearSelection() : canvas.pickTool("none")
    }
    readonly property alias inkLayer: ink
    // Lasso: where every box is (page coordinates), and how the selected ones are shifted while dragged/resized
    function objectRects() {
        let out = []
        for (let i = 0; i < boxes.count; ++i) {
            const it = boxes.itemAt(i)
            if (it && it.visible && it.width > 0)
                out.push({ id: it.objId, x: it.x, y: it.y, w: it.width * it.scale, h: it.height * it.scale, rot: it.objRot })
        }
        return out
    }
    function lassoOffset(id, x, y) {
        ink.previewRevision // re-evaluate as the preview changes
        return ink.selectedObjects.indexOf(id) < 0 ? Qt.point(0, 0) : ink.previewOffset(id)
    }
    // a turned box that grows from w0×h0 to w1×h1 (drawn sizes) must move by this to keep its turned top-left corner still
    function turnShift(deg, w0, h0, w1, h1) {
        const a = deg * Math.PI / 180, c = Math.cos(a), s = Math.sin(a)
        const g = (w, h) => Qt.point(w / 2 - (w / 2 * c - h / 2 * s), h / 2 - (w / 2 * s + h / 2 * c))
        const p = g(w0, h0), q = g(w1, h1)
        return Qt.point(p.x - q.x, p.y - q.y)
    }
    // a pointer move (page coordinates) along a box turned by deg: how far along its own width and height axes
    function alongTurn(deg, dx, dy) {
        const a = deg * Math.PI / 180, c = Math.cos(a), s = Math.sin(a)
        return Qt.point(dx * c + dy * s, -dx * s + dy * c)
    }
    function lassoRotation(id) {
        ink.previewRevision
        return ink.selectedObjects.indexOf(id) < 0 ? 0 : ink.previewRotationFor(id)
    }
    function lassoScale(id) {
        ink.previewRevision
        return ink.selectedObjects.indexOf(id) < 0 ? 1 : ink.previewScaleFor(id)
    }
    // ribbon swatches while the lasso has strokes: they restyle the selection instead of the pen
    readonly property string restyleTool: tool === "lasso" ? ink.selectionStrokeTool : ""
    // Ink pasted from Dormer arrives selected, with the lasso tool, so it can be moved straight away.
    function pasteInk() {
        if (!ink.canPaste())
            return false
        if (tool !== "lasso")
            pickTool("lasso")
        return ink.pasteInk()
    }
    // Keys for the lasso selection (only while the page itself has focus, so lists and text keep their keys)
    // (Keys handlers accept by default: everything not handled here must be passed on, or Ctrl+Z etc. die)
    Keys.onPressed: (event) => {
        event.accepted = false
        if (canvas.readOnly || !ink.hasSelection) {
            if (canvas.tool === "lasso" && event.matches(StandardKey.SelectAll)) {
                ink.selectAll()
                event.accepted = true
            }
            return
        }
        const step = (event.modifiers & Qt.ShiftModifier) ? 10 : 1
        if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace)
            ink.deleteSelection()
        else if (event.matches(StandardKey.Copy))
            ink.copySelection()
        else if (event.matches(StandardKey.Cut))
            ink.cutSelection()
        else if (event.matches(StandardKey.SelectAll))
            ink.selectAll()
        else if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier))
            ink.duplicateSelection()
        else if (event.key === Qt.Key_Left)
            ink.nudge(-step, 0)
        else if (event.key === Qt.Key_Right)
            ink.nudge(step, 0)
        else if (event.key === Qt.Key_Up)
            ink.nudge(0, -step)
        else if (event.key === Qt.Key_Down)
            ink.nudge(0, step)
        else
            return
        event.accepted = true
    }

    // ---- page look ----
    property var patterns: []
    property var spacings: []
    property var papers: []
    property var defaults: ({ pattern: "plain", spacing: 28, paper: "theme", paperColor: "#f4f1e8" })
    signal makeDefault(var bg)
    readonly property var look: Object.assign({}, defaults, document.background)
    readonly property color paperColor: {
        if (look.paper === "custom")
            return look.paperColor
        for (const p of papers)
            if (p.key === look.paper && p.color)
                return p.color
        return "transparent"
    }
    readonly property bool ownPaper: look.paper !== "theme" && paperColor.a > 0
    readonly property color ink: Kirigami.ColorUtils.brightnessForColor(paperColor) === Kirigami.ColorUtils.Light ? "#202124" : "#e8e8ea"
    function setLook(key, value) {
        let bg = Object.assign({}, look)
        bg[key] = value
        canvas.document.background = bg
    }

    // ---- pictures ----
    // Where pasted/inserted pictures go: below the box being edited, else the last clicked spot, else the
    // top-left of what's visible.
    property point lastClick: Qt.point(-1, -1)
    // ---- zoom + the visible part of the page, in page coordinates ----
    property real zoom: 1.0
    readonly property bool touchPan: (Kirigami.Settings.tabletMode || Kirigami.Settings.hasTransientTouchInput)
                                     && (canvas.tool === "none" || canvas.readOnly)
    readonly property var zoomSteps: [0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0]
    readonly property real viewX: flick.contentX / zoom
    readonly property real viewY: flick.contentY / zoom
    readonly property real viewW: flick.width / zoom
    readonly property real viewH: flick.height / zoom
    // Zoom so the page point under (vx, vy) in the view stays put (default: top-left).
    function setZoom(z, vx, vy) {
        z = Math.max(zoomSteps[0], Math.min(zoomSteps[zoomSteps.length - 1], z))
        if (Math.abs(z - zoom) < 0.001)
            return
        vx = vx === undefined ? 0 : vx
        vy = vy === undefined ? 0 : vy
        const px = (flick.contentX + vx) / zoom, py = (flick.contentY + vy) / zoom
        zoom = z
        flick.contentX = Math.max(0, px * z - vx)
        flick.contentY = Math.max(0, py * z - vy)
    }
    function zoomStep(dir, vx, vy) {
        let i = 0
        while (i < zoomSteps.length && zoomSteps[i] < zoom - 0.001)
            ++i
        if (dir > 0)
            setZoom(zoomSteps[Math.min(zoomSteps.length - 1, Math.abs(zoomSteps[i] - zoom) < 0.001 ? i + 1 : i)], vx, vy)
        else
            setZoom(zoomSteps[Math.max(0, i - 1)], vx, vy)
    }
    // ---- page size: measured from the boxes on it ----
    property real itemsRight: 0
    property real itemsBottom: 0
    function measure() {
        let r = 0, b = 0
        for (let i = 0; i < boxes.count; ++i) {
            const it = boxes.itemAt(i)
            if (!it)
                continue
            const w = it.width * it.scale, h = it.height * it.scale
            const a = it.objRot * Math.PI / 180, c = Math.abs(Math.cos(a)), sn = Math.abs(Math.sin(a))
            const bw = w * c + h * sn, bh = w * sn + h * c // turned about the centre
            r = Math.max(r, it.x + (w + bw) / 2)
            b = Math.max(b, it.y + (h + bh) / 2)
        }
        // the title area always counts
        r = Math.max(r, Kirigami.Units.gridUnit * 20)
        b = Math.max(b, Kirigami.Units.gridUnit * 6)
        itemsRight = r
        itemsBottom = b
    }
    function measureSoon() { Qt.callLater(measure) }
    function boxChanged(item) {
        if (item.x + item.width > itemsRight || item.y + item.height > itemsBottom)
            measure() // growing: right away, so a drag never runs off the page
        else
            measureSoon()
        if (item.dragActive) {
            // follow a dragged box when its grab point (top-left, where the pointer is) nears the edge of the
            // view; the rest of the box may hang past it, the page has already grown to hold it
            const m = Kirigami.Units.gridUnit * 2
            const gx = (item.x + Math.min(item.width, m * 3)) * zoom, gy = (item.y + m) * zoom
            if (gx > flick.contentX + flick.width - m)
                flick.contentX = Math.min(flick.contentWidth - flick.width, gx - flick.width + m)
            if (gy > flick.contentY + flick.height - m)
                flick.contentY = Math.min(flick.contentHeight - flick.height, gy - flick.height + m)
            if (item.x * zoom < flick.contentX + m)
                flick.contentX = Math.max(0, item.x * zoom - m)
            if (item.y * zoom < flick.contentY + m)
                flick.contentY = Math.max(0, item.y * zoom - m)
        }
    }
    function insertPoint() {
        let p
        if (activeBox && activeBox.editor && activeBox.editor.activeFocus)
            p = Qt.point(activeBox.x, activeBox.y + activeBox.height + Kirigami.Units.gridUnit)
        else if (lastClick.x >= 0 && lastClick.y >= viewY && lastClick.y < viewY + viewH)
            p = lastClick
        else
            p = Qt.point(viewX + Kirigami.Units.gridUnit * 3, viewY + Kirigami.Units.gridUnit * 6)
        // keep at least ~16 grid units of room to the right, so new pictures fit in view
        const room = Kirigami.Units.gridUnit * 16
        const right = viewX + viewW - Kirigami.Units.gridUnit
        if (right - p.x < room)
            p.x = Math.max(viewX + Kirigami.Units.gridUnit, right - room)
        return clearSpot(p)
    }
    // Moves p down below any object it would land on, so repeated inserts stack instead of overlapping.
    function clearSpot(p) {
        const gap = Kirigami.Units.gridUnit * 0.6
        for (let pass = 0; pass < 50; ++pass) {
            let moved = false
            for (let i = 0; i < boxes.count; ++i) {
                const it = boxes.itemAt(i)
                if (!it || !it.visible)
                    continue
                if (p.x >= it.x - gap * 2 && p.x <= it.x + Math.max(it.width, Kirigami.Units.gridUnit * 4)
                        && p.y >= it.y - gap && p.y <= it.y + it.height + gap) {
                    p = Qt.point(p.x, it.y + it.height + gap * 1.5)
                    moved = true
                }
            }
            if (!moved)
                break
        }
        return p
    }
    // widest a new picture may start, so it fits in the visible page
    // a new text box where the page was clicked (blank paper, or on a file printout)
    function startTextAt(x, y) {
        if (readOnly)
            return
        lastClick = Qt.point(x, y)
        const id = document.addTextBox(x - Kirigami.Units.smallSpacing, y - Kirigami.Units.gridUnit * 0.7)
        const item = boxes.itemAt(document.rowOf(id))
        if (item)
            item.startEditing()
    }
    // ---- file printouts ----
    // is page point (x, y) on a printout page? Text there is drawn dark, like on paper. `rev` is a dependency only.
    property int printoutRevision: 0
    function printoutAt(x, y, rev) {
        for (let i = 0; i < boxes.count; ++i) {
            const b = boxes.itemAt(i)
            if (b && b.isPrintout && x >= b.posX && x <= b.posX + b.boxWidth && y >= b.posY && y <= b.posY + b.boxHeight)
                return true
        }
        return false
    }
    Connections {
        target: canvas.document
        function onRowsInserted() { Qt.callLater(() => ++canvas.printoutRevision) }
        function onRowsRemoved() { ++canvas.printoutRevision }
        function onModelReset() { Qt.callLater(() => ++canvas.printoutRevision) }
        function onDataChanged() { ++canvas.printoutRevision }
    }
    property int printoutDone: -1     // pages rendered so far while a printout is being inserted, else -1
    property int printoutTotal: 0
    function insertPrintouts(urls) {
        const u = urls.find(x => document.isPrintable(x))
        if (!u) {
            if (app)
                app.showPassiveNotification(i18n("File printouts work with PDF files"))
            return
        }
        const p = insertPoint()
        const width = Math.max(Kirigami.Units.gridUnit * 20, Math.min(680, viewX + viewW - Kirigami.Units.gridUnit * 2 - p.x))
        if (document.addPrintout(u, p.x, p.y, width))
            printoutDone = 0
    }
    Connections {
        target: canvas.document
        function onPrintoutProgress(done, total) {
            canvas.printoutDone = done
            canvas.printoutTotal = total
        }
        function onPrintoutFinished(firstId, pages, error) {
            canvas.printoutDone = -1
            if (error && canvas.app)
                canvas.app.showPassiveNotification(i18n("Couldn't insert the printout: %1", error))
            else if (firstId)
                Qt.callLater(() => {
                    const item = boxes.itemAt(canvas.document.rowOf(firstId))
                    if (item)
                        canvas.ensureVisible(item)
                })
        }
    }
    function fitWidth(x) {
        return Math.min(560, viewX + viewW - Kirigami.Units.gridUnit * 2 - x)
    }
    function focusObject(id) {
        const item = boxes.itemAt(document.rowOf(id))
        if (!item)
            return
        item.forceActiveFocus()
        ensureVisible(item)
    }
    function revealObject(id, text) {
        const item = boxes.itemAt(document.rowOf(id))
        if (!item)
            return false
        ensureVisible(item)
        if (item.reveal)
            item.reveal(text)
        else
            item.forceActiveFocus()
        return true
    }
    // From the Linked from panel: the paragraph with this hash in box `id` (or anywhere on the page), else `text`
    function revealSource(id, hash, text) {
        if (!document.loaded || boxes.count < document.rowCount())
            return false
        const item = boxes.itemAt(document.rowOf(id))
        if (item && hash && item.revealParagraph && item.revealParagraph(0, hash, true)) {
            if (text && item.selectWithin)
                item.selectWithin(text)
            return true
        }
        return item ? revealObject(id, text) : true
    }
    // Followed a link to a paragraph. Returns false while the boxes are still being created (the caller retries).
    // The box first; if the paragraph moved to another box, any text box with that paragraph; else the page's top.
    function revealParagraph(id, paragraph, hash) {
        if (!document.loaded || boxes.count < document.rowCount())
            return false
        const row = document.rowOf(id)
        const item = row >= 0 ? boxes.itemAt(row) : null
        if (row >= 0 && !item)
            return false
        if (item && item.revealParagraph && item.revealParagraph(paragraph, hash, false))
            return true
        for (let i = 0; i < boxes.count; ++i) {
            const b = boxes.itemAt(i)
            if (hash && b && b !== item && b.revealParagraph && b.revealParagraph(paragraph, hash, true))
                return true
        }
        if (item) {
            ensureVisible(item)
            item.forceActiveFocus()
        }
        if (app)
            app.showPassiveNotification(i18n("That paragraph isn't on the page any more."))
        return true
    }
    // page coordinates (y) of something that should be on screen, e.g. a linked paragraph
    function ensureRangeVisible(top, bottom) {
        const m = Kirigami.Units.gridUnit * 2
        top *= zoom
        bottom *= zoom
        if (bottom > flick.contentY + flick.height - m || top < flick.contentY + m)
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, (top + bottom) / 2 - flick.height / 3))
    }
    // Keep the caret of the box being typed in on screen: phones shrink the view when the keyboard opens,
    // and typing can run past the bottom or the right edge.
    function ensureCaretVisible() {
        const box = activeBox
        if (!box || !box.editor || !box.editor.activeFocus || flick.height <= 0)
            return
        const r = box.editor.cursorRectangle
        const p = box.editor.mapToItem(pageArea, r.x, r.y)
        const m = Kirigami.Units.gridUnit
        const top = p.y * zoom, bottom = (p.y + r.height) * zoom, left = p.x * zoom
        if (bottom > flick.contentY + flick.height - m)
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, bottom - flick.height + m * 2))
        else if (top < flick.contentY + m)
            flick.contentY = Math.max(0, top - m * 2)
        if (left > flick.contentX + flick.width - m)
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, left - flick.width + m * 3))
        else if (left < flick.contentX + m)
            flick.contentX = Math.max(0, left - m * 3)
    }
    Connections {
        target: canvas.activeBox && canvas.activeBox.editor ? canvas.activeBox.editor : null
        function onCursorRectangleChanged() { Qt.callLater(canvas.ensureCaretVisible) }
        function onActiveFocusChanged() { Qt.callLater(canvas.ensureCaretVisible) }
    }
    function ensureVisible(item) {
        const m = Kirigami.Units.gridUnit
        const top = item.y * zoom, bottom = (item.y + item.height) * zoom
        if (bottom > flick.contentY + flick.height - m)
            flick.contentY = Math.min(flick.contentHeight - flick.height,
                                      Math.max(top - m, bottom - flick.height + m * 2))
        if (top < flick.contentY)
            flick.contentY = Math.max(0, top - m)
    }
    // Insert ▸ Date/Time: at the caret of the box being edited, else in a new box at the insert point
    function insertText(text) {
        const box = activeBox
        if (box && box.editor && box.editor.activeFocus) {
            box.editor.insert(box.editor.cursorPosition, text)
            return
        }
        const p = insertPoint()
        const id = document.addTextBox(p.x, p.y)
        document.setMarkdown(id, text)
        Qt.callLater(() => focusObject(id))
    }
    function insertFiles(urls) {
        const p = insertPoint()
        let y = p.y, last = ""
        for (const u of urls) {
            const id = document.addAttachment(u, p.x, y)
            if (id.length > 0) {
                last = id
                y += Kirigami.Units.gridUnit * 2
            }
        }
        if (last.length > 0)
            Qt.callLater(() => focusObject(last))
    }
    function pasteImage() {
        if (pasteInk())
            return true
        const p = insertPoint()
        const id = document.pasteImage(p.x, p.y, fitWidth(p.x))
        if (id.length > 0)
            Qt.callLater(() => focusObject(id))
        return id.length > 0
    }
    function insertImages(urls) {
        const p = insertPoint()
        let y = p.y, last = ""
        for (const u of urls) {
            const id = document.addImageFile(u, p.x, y, fitWidth(p.x))
            if (id.length > 0) {
                last = id
                y += document.heightOf(id) + Kirigami.Units.gridUnit
            }
        }
        if (last.length > 0)
            Qt.callLater(() => focusObject(last))
    }
    function insertTable(rows, columns) {
        const p = insertPoint()
        const id = document.addTable(p.x, p.y, rows, columns, fitWidth(p.x))
        if (id.length > 0)
            Qt.callLater(() => {
                const item = boxes.itemAt(document.rowOf(id))
                if (item) {
                    ensureVisible(item)
                    item.startEditing()
                }
            })
    }
    TablePicker {
        id: tablePicker
        parent: canvas
        onPicked: (rows, columns) => canvas.insertTable(rows, columns)
    }

    Shortcut {
        // Text boxes handle Ctrl+V themselves (and hand pictures back to pasteImage()).
        sequences: [StandardKey.Paste]
        enabled: canvas.document.loaded && !canvas.readOnly && !formatBar.editing
        onActivated: canvas.pasteImage()
    }
    FileDialog {
        id: imageDialog
        title: i18nc("@title:window", "Insert Picture")
        fileMode: FileDialog.OpenFiles
        nameFilters: [i18n("Pictures (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.svg *.avif *.heic)"), i18n("All files (*)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.PicturesLocation)
        onAccepted: canvas.insertImages(selectedFiles)
    }
    FileDialog {
        id: printoutDialog
        title: i18nc("@title:window", "Insert File Printout")
        nameFilters: [i18n("PDF documents (*.pdf *.PDF)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: canvas.insertPrintouts([selectedFile])
    }
    FileDialog {
        id: attachDialog
        title: i18nc("@title:window", "Attach File")
        fileMode: FileDialog.OpenFiles
        onAccepted: canvas.insertFiles(selectedFiles)
    }
    Settings {
        category: "View"
        property alias zoom: canvas.zoom
    }
    Connections {
        target: canvas.document
        function onImportFailed(message) {
            const w = QQC2.ApplicationWindow.window
            if (w && w.showPassiveNotification)
                w.showPassiveNotification(i18n("Couldn't add the picture: %1", message))
        }
    }

    // ---- find on this page (Ctrl+F) ----
    property string findTerm: ""
    property bool findVisible: false
    property int findIndex: -1
    function showFind(term) {
        if (term !== undefined)
            findTerm = term
        findVisible = true
        findIndex = -1
        Qt.callLater(() => {
            findBar.focusField()
            if (findTerm.length > 0)
                gotoMatch(+1)
        })
    }
    function hideFind() {
        findVisible = false
        findTerm = ""
        findIndex = -1
        pageArea.forceActiveFocus()
    }
    // Matches across the page in reading order: [{item, start, end}]
    function allMatches() {
        let items = []
        for (let i = 0; i < boxes.count; ++i) {
            const it = boxes.itemAt(i)
            if (it && it.findTargets)
                items.push(it)
        }
        items.sort((a, b) => a.y !== b.y ? a.y - b.y : a.x - b.x)
        let out = []
        for (const it of items)
            for (const t of it.findTargets())
                for (const m of t.highlighter.matches())
                    out.push({ item: it, edit: t.edit, start: m[0], end: m[1] })
        return out
    }
    property int findCount: 0
    function updateFindCount() { findCount = findVisible && findTerm.length > 0 ? allMatches().length : 0 }
    onFindTermChanged: Qt.callLater(updateFindCount)
    onFindVisibleChanged: Qt.callLater(updateFindCount)
    // text can change under the find bar (typing, undo, another page): keep the count honest
    Timer {
        interval: 400
        repeat: true
        running: canvas.findVisible && canvas.findTerm.length > 0
        onTriggered: canvas.updateFindCount()
    }
    Connections {
        target: canvas.document
        function onPathChanged() { canvas.findIndex = -1; Qt.callLater(canvas.updateFindCount) }
    }
    function gotoMatch(step) {
        const ms = allMatches()
        if (ms.length === 0) {
            findIndex = -1
            return
        }
        findIndex = (findIndex + step + ms.length) % ms.length
        const m = ms[findIndex]
        m.edit.select(m.start, m.end)
        ensureVisible(m.item)
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: canvas.document.loaded
        onActivated: {
            const box = canvas.activeBox
            const sel = box && box.editor && box.editor.selectedText.length > 0 && box.editor.selectedText.length < 60 ? box.editor.selectedText : ""
            canvas.showFind(sel.length > 0 ? sel : canvas.findTerm)
        }
    }
    Shortcut {
        sequences: [StandardKey.FindNext] // F3 (+ Ctrl+G on some platforms); listing "F3" too makes it ambiguous
        enabled: canvas.findVisible
        onActivated: canvas.gotoMatch(+1)
    }
    Shortcut {
        sequences: [StandardKey.FindPrevious]
        enabled: canvas.findVisible
        onActivated: canvas.gotoMatch(-1)
    }

    function focusTitle() {
        titleInput.forceActiveFocus()
        titleInput.selectAll()
    }

    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    // A page with its own paper colour gets matching text colours (e.g. warm paper in a dark scheme).
    Kirigami.Theme.backgroundColor: ownPaper ? paperColor : undefined
    Kirigami.Theme.textColor: ownPaper ? ink : undefined
    Kirigami.Theme.disabledTextColor: ownPaper ? Qt.alpha(ink, 0.55) : undefined

    Rectangle {
        anchors.fill: parent
        color: Kirigami.Theme.backgroundColor
    }

    PagePattern {
        anchors.fill: flick
        visible: canvas.document.loaded
        pattern: canvas.look.pattern
        lineColor: canvas.look.pattern === "ruled"
            ? Qt.alpha(Kirigami.Theme.highlightColor, 0.35)
            : Qt.alpha(Kirigami.Theme.textColor, canvas.look.pattern === "dots" ? 0.35 : 0.13)
        offsetX: flick.contentX
        offsetY: flick.contentY
        spacing: canvas.look.spacing * canvas.zoom
        firstLine: Kirigami.Units.gridUnit * 6 * canvas.zoom
    }

    QQC2.Menu {
        id: pageMenu
        QQC2.Menu {
            id: patternMenu
            title: i18nc("@title:menu", "Lines")
            Instantiator {
                model: canvas.patterns
                delegate: QQC2.MenuItem {
                    required property var modelData
                    text: modelData.label
                    checkable: true
                    checked: canvas.look.pattern === modelData.key
                    onTriggered: canvas.setLook("pattern", modelData.key)
                }
                onObjectAdded: (i, o) => patternMenu.insertItem(i, o)
                onObjectRemoved: (i, o) => patternMenu.removeItem(o)
            }
        }
        QQC2.Menu {
            id: spacingMenu
            title: i18nc("@title:menu", "Line Spacing")
            enabled: canvas.look.pattern !== "plain"
            Instantiator {
                model: canvas.spacings
                delegate: QQC2.MenuItem {
                    required property var modelData
                    text: modelData.label
                    checkable: true
                    checked: canvas.look.spacing === modelData.key
                    onTriggered: canvas.setLook("spacing", modelData.key)
                }
                onObjectAdded: (i, o) => spacingMenu.insertItem(i, o)
                onObjectRemoved: (i, o) => spacingMenu.removeItem(o)
            }
        }
        QQC2.Menu {
            id: paperMenu
            title: i18nc("@title:menu", "Page Colour")
            Instantiator {
                model: canvas.papers
                delegate: QQC2.MenuItem {
                    required property var modelData
                    text: modelData.label
                    checkable: true
                    checked: canvas.look.paper === modelData.key
                    onTriggered: {
                        if (modelData.key === "custom") {
                            colorDialog.selectedColor = canvas.look.paperColor
                            colorDialog.open()
                        } else {
                            canvas.setLook("paper", modelData.key)
                        }
                    }
                }
                onObjectAdded: (i, o) => paperMenu.insertItem(i, o)
                onObjectRemoved: (i, o) => paperMenu.removeItem(o)
            }
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Use This Look for New Pages")
            icon.name: "bookmark-new"
            onTriggered: canvas.makeDefault(canvas.look)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Reset to Default Look")
            icon.name: "edit-reset"
            enabled: Object.keys(canvas.document.background).length > 0
            onTriggered: canvas.document.background = ({})
        }
    }

    function askLink(box) {
        const e = box.editor
        linkDialog.box = box
        linkDialog.hasSelection = e.selectionStart !== e.selectionEnd
        linkDialog.existing = TextFormatter.linkAt(e.textDocument, e.selectionStart)
        linkDialog.pages = app ? app.pageList() : []
        linkDialog.open()
    }

    // Link: a web address, or a page picked from the list below (type part of its title to find it)
    Kirigami.Dialog {
        id: linkDialog
        property var box: null
        property bool hasSelection: false
        property string existing: ""
        property var pages: []
        // the address field doubles as the page filter until it holds an address
        readonly property bool looksLikeAddress: /^[a-z][a-z0-9+.-]*:|^www\.|^_assets\//i.test(urlField.text.trim())
        readonly property var matches: {
            if (looksLikeAddress)
                return []
            const words = urlField.text.trim().toLowerCase().split(/\s+/).filter(w => w.length > 0)
            return pages.filter(p => {
                const hay = (p.title + " " + p.where).toLowerCase()
                return words.every(w => hay.indexOf(w) >= 0)
            }).slice(0, 200)
        }
        title: i18nc("@title:dialog", "Link")
        padding: Kirigami.Units.largeSpacing
        preferredWidth: Kirigami.Units.gridUnit * 26
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onOpened: {
            urlField.text = existing
            textField.text = ""
            pageList.currentIndex = -1
            urlField.forceActiveFocus()
            urlField.selectAll()
        }
        function pick(p) {
            urlField.text = LinkHelper.itemUrl("page", p.id)
            if (!hasSelection && textField.text.trim().length === 0)
                textField.text = p.title
            accept()
        }
        onAccepted: {
            let url = urlField.text.trim()
            if (url.length === 0)
                return
            // a bare name that matches exactly one page links to it
            if (!looksLikeAddress && matches.length === 1) {
                const p = matches[0]
                url = LinkHelper.itemUrl("page", p.id)
                if (!hasSelection && textField.text.trim().length === 0)
                    textField.text = p.title
            }
            if (box)
                box.insertLink(url, textField.text.length > 0 || hasSelection || !LinkHelper.isInternal(url)
                               ? textField.text : app.linkName(url))
        }
        onRejected: if (box) box.startEditing()
        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.TextField {
                id: urlField
                objectName: "linkAddress"
                Layout.fillWidth: true
                placeholderText: i18n("Address (https://…), or part of a page title")
                onAccepted: {
                    if (pageList.currentIndex >= 0 && linkDialog.matches.length > 0)
                        linkDialog.pick(linkDialog.matches[pageList.currentIndex])
                    else
                        linkDialog.accept()
                }
                Keys.onDownPressed: pageList.currentIndex = Math.min(pageList.count - 1, pageList.currentIndex + 1)
                Keys.onUpPressed: pageList.currentIndex = Math.max(-1, pageList.currentIndex - 1)
                onTextChanged: pageList.currentIndex = -1
            }
            QQC2.TextField {
                id: textField
                Layout.fillWidth: true
                visible: !linkDialog.hasSelection
                placeholderText: i18n("Text to show (optional)")
                onAccepted: linkDialog.accept()
            }
            QQC2.Label {
                visible: !linkDialog.looksLikeAddress
                text: urlField.text.trim().length > 0 ? i18n("Pages matching “%1”:", urlField.text.trim()) : i18n("Or link to a page:")
                opacity: 0.7
                Layout.topMargin: Kirigami.Units.smallSpacing
            }
            QQC2.ScrollView {
                visible: !linkDialog.looksLikeAddress
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 12
                ListView {
                    id: pageList
                    objectName: "linkPageList"
                    clip: true
                    model: linkDialog.matches
                    currentIndex: -1
                    highlightMoveDuration: 0
                    delegate: QQC2.ItemDelegate {
                        id: pageRow
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        highlighted: ListView.isCurrentItem
                        leftPadding: Kirigami.Units.largeSpacing + Math.min(modelData.depth, 4) * Kirigami.Units.gridUnit
                        contentItem: ColumnLayout {
                            spacing: 0
                            QQC2.Label {
                                text: pageRow.modelData.title || i18n("Untitled")
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            QQC2.Label {
                                text: pageRow.modelData.where
                                font: Kirigami.Theme.smallFont
                                opacity: 0.7
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                        onClicked: linkDialog.pick(modelData)
                    }
                    Kirigami.PlaceholderMessage {
                        anchors.centerIn: parent
                        width: parent.width - Kirigami.Units.gridUnit * 2
                        visible: pageList.count === 0
                        text: i18n("No page matches")
                    }
                }
            }
        }
    }

    ColorDialog {
        id: colorDialog
        title: i18nc("@title:window", "Page Colour")
        onAccepted: {
            let bg = Object.assign({}, canvas.look)
            bg.paper = "custom"
            bg.paperColor = selectedColor.toString()
            canvas.document.background = bg
        }
    }

    readonly property alias ribbon: formatBar
    FormatBar {
        id: formatBar
        anchors { left: parent.left; right: parent.right; top: parent.top }
        box: canvas.activeBox
        document: canvas.document
        tool: canvas.tool
        penColors: canvas.penColors
        highlighterColors: canvas.highlighterColors
        penWidths: canvas.penWidths
        highlighterWidths: canvas.highlighterWidths
        restyleTool: canvas.restyleTool
        currentColorKey: canvas.restyleTool !== "" ? "" : canvas.isPen ? inkSettings.penColor : inkSettings.hlColor
        currentCustomColor: (canvas.restyleTool !== "" ? canvas.restyleTool === "pen" : canvas.isPen) ? inkSettings.penCustom : inkSettings.hlCustom
        currentWidth: canvas.restyleTool !== "" ? -1 : canvas.isPen ? inkSettings.penWidth : inkSettings.hlWidth
        onToolPicked: (t) => canvas.pickTool(t)
        onColorPicked: (key) => {
            if (canvas.restyleTool !== "")
                ink.recolorSelection(canvas.colorFor(canvas.restyleTool === "pen" ? canvas.penColors : canvas.highlighterColors, key, ""))
            else if (canvas.isPen) inkSettings.penColor = key
            else inkSettings.hlColor = key
        }
        onWidthPicked: (w) => {
            if (canvas.restyleTool !== "")
                ink.rewidthSelection(w, canvas.restyleTool)
            else if (canvas.isPen) inkSettings.penWidth = w
            else inkSettings.hlWidth = w
        }
        onCustomColorRequested: {
            inkColorDialog.forSelection = canvas.restyleTool !== ""
            const pen = inkColorDialog.forSelection ? canvas.restyleTool === "pen" : canvas.isPen
            inkColorDialog.selectedColor = pen ? inkSettings.penCustom : inkSettings.hlCustom
            inkColorDialog.open()
        }
        onPageMenuRequested: (button) => pageMenu.popup(button, 0, button.height)
        onInsertImageRequested: imageDialog.open()
        onInsertFileRequested: attachDialog.open()
        onInsertPrintoutRequested: printoutDialog.open()
        canvas: canvas
        app: canvas.app
        onInsertTableRequested: (button) => tablePicker.popup(button, 0, button.height)
        visible: canvas.document.loaded && !canvas.readOnly
    }

    Loader {
        id: topExtra
        anchors { left: parent.left; right: sideExtra.left; top: formatBar.visible ? formatBar.bottom : parent.top }
        sourceComponent: canvas.topComponent
        height: item ? item.implicitHeight : 0
    }
    Kirigami.InlineMessage {
        id: readOnlyBanner
        objectName: "readOnlyBanner"
        anchors { left: parent.left; right: sideExtra.left; top: topExtra.bottom; margins: Kirigami.Units.smallSpacing }
        visible: canvas.readOnly
        type: Kirigami.MessageType.Information
        icon.name: "view-history"
        text: canvas.readOnlyText
    }
    // File sync: this page was changed on two devices at once; the other copy waits in History.
    readonly property var syncConflict: {
        const list = app ? app.syncConflicts : []
        for (const c of list)
            if (c.pageId === canvas.document.pageId)
                return c
        return null
    }
    Kirigami.InlineMessage {
        id: syncBanner
        objectName: "syncBanner"
        anchors { left: parent.left; right: sideExtra.left; top: readOnlyBanner.visible ? readOnlyBanner.bottom : topExtra.bottom
                  margins: Kirigami.Units.smallSpacing }
        visible: !canvas.readOnly && canvas.syncConflict !== null && canvas.document.loaded
        type: Kirigami.MessageType.Warning
        icon.name: "document-sync"
        text: i18n("This page was changed on another device at the same time. Their copy is kept in History.")
        actions: [
            Kirigami.Action {
                text: i18nc("@action:button sync conflict", "Merge Both")
                icon.name: "merge"
                tooltip: i18n("Adds what's only in their copy. Where both of you changed the same box, theirs goes beside yours.")
                onTriggered: canvas.app.mergeConflict(canvas.syncConflict)
            },
            Kirigami.Action {
                text: i18nc("@action:button sync conflict", "Compare…")
                icon.name: "view-history"
                onTriggered: canvas.app.compareConflict(canvas.syncConflict)
            },
            Kirigami.Action {
                text: i18nc("@action:button sync conflict", "Keep Mine")
                icon.name: "dialog-ok"
                onTriggered: canvas.app.keepMineConflict(canvas.syncConflict)
            }
        ]
    }
    readonly property Item bannersBottom: syncBanner.visible ? syncBanner : readOnlyBanner.visible ? readOnlyBanner : topExtra
    Loader {
        id: sideExtra
        anchors { right: parent.right; top: formatBar.visible ? formatBar.bottom : parent.top; bottom: parent.bottom }
        sourceComponent: canvas.sideComponent
        width: item ? item.implicitWidth : 0
    }

    // Page-level undo when no text box is being edited (a focused TextEdit handles Ctrl+Z itself).
    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: canvas.document.canUndo && !canvas.readOnly && !(formatBar.editing)
        onActivated: canvas.document.undo()
    }
    Shortcut {
        sequences: [StandardKey.Redo, "Ctrl+Y"]
        enabled: canvas.document.canRedo && !canvas.readOnly && !(formatBar.editing)
        onActivated: canvas.document.redo()
    }

    FindBar {
        id: findBar
        anchors { left: parent.left; right: sideExtra.left; top: canvas.bannersBottom.bottom }
        visible: canvas.findVisible && canvas.document.loaded
        height: visible ? implicitHeight : 0
        term: canvas.findTerm
        count: canvas.findCount
        current: canvas.findIndex
        onTermEdited: (t) => { canvas.findTerm = t; canvas.findIndex = -1 }
        onNext: canvas.gotoMatch(+1)
        onPrevious: canvas.gotoMatch(-1)
        onClosed: canvas.hideFind()
        onSearchEverywhere: (t) => canvas.searchEverywhere(t)
    }
    signal searchEverywhere(string term)

    Flickable {
        id: flick
        anchors { left: parent.left; right: sideExtra.left; bottom: parent.bottom
                  top: findBar.visible ? findBar.bottom : canvas.bannersBottom.bottom }
        clip: true
        // Mouse: wheel + scroll bars, middle-drag to pan, Ctrl+wheel to zoom.
        // Touch (phones, touchscreens) with the Type tool: a finger drag pans (taps still reach the boxes);
        // with an ink tool the finger draws.
        interactive: canvas.touchPan
        // Infinite canvas: the page fits what's on it (measured from the real boxes, plus ink) with a small
        // margin, and is never smaller than the view. It grows only when something needs the room: typed wider,
        // resized, dragged or dropped past the edge (the view follows a dragged box).
        readonly property real margin: Kirigami.Units.gridUnit * 3
        contentWidth: Math.max(width, (Math.max(canvas.itemsRight, canvas.document.inkRight, ink.previewExtent.x) + margin) * canvas.zoom)
        contentHeight: Math.max(height, (Math.max(canvas.itemsBottom, canvas.document.inkBottom, ink.previewExtent.y) + margin) * canvas.zoom)
        // shrinking (a box moved back, zoom out) mustn't leave the view past the end
        onContentWidthChanged: if (contentX > contentWidth - width) contentX = Math.max(0, contentWidth - width)
        onContentHeightChanged: if (contentY > contentHeight - height) contentY = Math.max(0, contentHeight - height)
        // the on-screen keyboard opening shrinks the view: keep the caret above it
        onHeightChanged: Qt.callLater(canvas.ensureCaretVisible)
        Connections {
            target: canvas.document
            function onPathChanged() { flick.contentX = 0; flick.contentY = 0 }
        }

        QQC2.ScrollBar.vertical: QQC2.ScrollBar {}
        QQC2.ScrollBar.horizontal: QQC2.ScrollBar {}

        Item {
            id: pageArea
            // page coordinates inside; the zoom scales the whole page
            width: flick.contentWidth / canvas.zoom
            height: flick.contentHeight / canvas.zoom
            scale: canvas.zoom
            transformOrigin: Item.TopLeft
            visible: canvas.document.loaded

            // Empty-page clicks. Boxes sit above this, so they get their own clicks.
            MouseArea {
                id: blank
                objectName: "pageBlank"
                anchors.fill: parent
                cursorShape: Qt.IBeamCursor
                onPressed: (mouse) => {
                    pageArea.forceActiveFocus()
                    canvas.lastClick = Qt.point(mouse.x, mouse.y)
                }
                onClicked: (mouse) => canvas.startTextAt(mouse.x, mouse.y)
            }

            ColumnLayout {
                id: header
                // a narrower margin on phones
                x: canvas.app && canvas.app.compact ? Kirigami.Units.gridUnit : Kirigami.Units.gridUnit * 3
                y: Kirigami.Units.gridUnit * 1.5
                width: Math.min(Kirigami.Units.gridUnit * 32, flick.width - x * 2)
                spacing: Kirigami.Units.smallSpacing

                TextInput {
                    id: titleInput
                    objectName: "pageTitle"
                    Layout.fillWidth: true
                    text: canvas.document.title
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.9
                    color: Kirigami.Theme.textColor
                    selectionColor: Kirigami.Theme.highlightColor
                    selectedTextColor: Kirigami.Theme.highlightedTextColor
                    selectByMouse: true
                    clip: true
                    onTextEdited: canvas.document.title = text
                    Keys.onReturnPressed: pageArea.forceActiveFocus()
                    Keys.onEnterPressed: pageArea.forceActiveFocus()

                    QQC2.Label {
                        anchors.fill: parent
                        visible: titleInput.text.length === 0
                        text: i18n("Untitled page")
                        font: titleInput.font
                        opacity: 0.45
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: Kirigami.Theme.disabledTextColor
                    opacity: 0.6
                }
                RowLayout {
                    id: dateRow
                    spacing: Kirigami.Units.smallSpacing
                    // daily notes: their own date, then ‹ previous · today · next › and a calendar
                    readonly property string daily: canvas.document.daily
                    readonly property var dates: canvas.app && daily.length > 0 ? canvas.app.dailyDates : []
                    readonly property string prev: {
                        let p = ""
                        for (const d of dates)
                            if (d < daily)
                                p = d
                        return p
                    }
                    readonly property string next: {
                        for (const d of dates)
                            if (d > daily)
                                return d
                        return ""
                    }
                    readonly property string today: canvas.app ? canvas.app.isoDate(new Date()) : ""
                    function dayLabel(iso) {
                        return Qt.locale().toString(new Date(iso + "T12:00:00"), "ddd d MMM")
                    }
                    QQC2.Label {
                        id: dateLabel
                        // a daily note titled with the long date doesn't need it twice
                        visible: text !== canvas.document.title
                        text: dateRow.daily.length > 0
                            ? new Date(dateRow.daily + "T12:00:00").toLocaleDateString(Qt.locale(), Locale.LongFormat)
                            : canvas.document.created.toLocaleDateString(Qt.locale(), Locale.LongFormat) + "   "
                              + canvas.document.created.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                        opacity: 0.7
                        font: Kirigami.Theme.smallFont
                    }
                    Item { implicitWidth: Kirigami.Units.largeSpacing; visible: dailyNav.visible && dateLabel.visible }
                    RowLayout {
                        id: dailyNav
                        objectName: "dailyNav"
                        visible: dateRow.daily.length > 0 && !canvas.readOnly && canvas.app !== null
                        spacing: 0
                        component NavButton: QQC2.ToolButton {
                            font: Kirigami.Theme.smallFont
                            topPadding: 1
                            bottomPadding: 1
                            QQC2.ToolTip.visible: hovered && QQC2.ToolTip.text.length > 0
                            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        }
                        NavButton {
                            objectName: "dailyPrev"
                            text: "‹ " + (dateRow.prev ? dateRow.dayLabel(dateRow.prev) : i18n("Previous"))
                            enabled: dateRow.prev.length > 0
                            QQC2.ToolTip.text: i18n("The daily note before this one")
                            onClicked: canvas.app.openDailySibling(dateRow.prev)
                        }
                        NavButton {
                            objectName: "dailyToday"
                            text: i18n("Today")
                            visible: dateRow.daily !== dateRow.today
                            QQC2.ToolTip.text: i18n("Today's daily note (Ctrl+Shift+D)")
                            onClicked: canvas.app.openDailySibling(dateRow.today)
                        }
                        NavButton {
                            objectName: "dailyNext"
                            text: (dateRow.next ? dateRow.dayLabel(dateRow.next) : i18n("Next")) + " ›"
                            enabled: dateRow.next.length > 0
                            QQC2.ToolTip.text: i18n("The daily note after this one")
                            onClicked: canvas.app.openDailySibling(dateRow.next)
                        }
                        NavButton {
                            id: calButton
                            objectName: "dailyCalendar"
                            icon.name: "view-calendar"
                            QQC2.ToolTip.text: i18n("Pick a day")
                            onClicked: canvas.app.showDailyCalendar(calButton)
                        }
                    }
                }
            }

            Repeater {
                id: boxes
                model: canvas.document
                // every box reports moves and size changes, so the page can grow (and follow a drag)
                onItemAdded: (index, item) => {
                    const f = () => canvas.boxChanged(item)
                    item.xChanged.connect(f)
                    item.yChanged.connect(f)
                    item.widthChanged.connect(f)
                    item.heightChanged.connect(f)
                    item.scaleChanged.connect(f)
                    item.objRotChanged.connect(f)
                    canvas.measureSoon()
                }
                onItemRemoved: canvas.measureSoon()
                delegate: DelegateChooser {
                    role: "kind"
                    DelegateChoice { roleValue: "image"; ImageBox { page: canvas } }
                    DelegateChoice { roleValue: "table"; TableBox { page: canvas } }
                    DelegateChoice { TextBox { page: canvas } }
                }
            }

            // Drop picture files (Dolphin, file pickers, browsers that give file URLs) onto the page.
            DropArea {
                id: dropArea
                anchors.fill: parent
                keys: ["text/uri-list"]
                onEntered: (drag) => { drag.accepted = canvas.document.canImport(drag.urls) || drag.urls.some(u => canvas.document.isPrintable(u)) }
                onDropped: (drop) => {
                    // a PDF becomes a file printout where it's dropped
                    const pdf = drop.urls.find(u => canvas.document.isPrintable(u))
                    if (pdf && !canvas.readOnly) {
                        canvas.lastClick = Qt.point(drop.x, drop.y)
                        const width = Math.max(Kirigami.Units.gridUnit * 20, Math.min(680, canvas.viewX + canvas.viewW - Kirigami.Units.gridUnit * 2 - drop.x))
                        if (canvas.document.addPrintout(pdf, drop.x, drop.y, width))
                            canvas.printoutDone = 0
                        drop.acceptProposedAction()
                        return
                    }
                    let y = drop.y
                    for (const u of drop.urls) {
                        const id = canvas.document.addImageFile(u, drop.x, y, canvas.fitWidth(drop.x))
                        if (id.length > 0)
                            y += canvas.document.heightOf(id) + Kirigami.Units.gridUnit
                    }
                    drop.acceptProposedAction()
                }
                Rectangle {
                    anchors.fill: parent
                    visible: dropArea.containsDrag
                    color: Qt.alpha(Kirigami.Theme.highlightColor, 0.08)
                    border.color: Kirigami.Theme.highlightColor
                    border.width: 2
                }
            }
        }
    }

    // Ink above the page content. With the Type tool it ignores input, so text boxes work as usual.
    InkCanvas {
        id: ink
        objectName: "ink"
        anchors.fill: flick
        visible: canvas.document.loaded
        document: canvas.document
        tool: canvas.readOnly ? "none" : canvas.tool
        color: canvas.inkColor
        penWidth: canvas.isPen ? inkSettings.penWidth : inkSettings.hlWidth
        offsetX: flick.contentX
        offsetY: flick.contentY
        zoom: canvas.zoom
        selectionColor: Kirigami.Theme.highlightColor
        // the page takes the keys (Delete, arrows, Ctrl+C…) for a selection made with the mouse or pen
        onDrawingChanged: if (drawing && tool === "lasso") canvas.forceActiveFocus()
        onContextMenuRequested: (pos) => inkMenu.popup(ink, pos.x, pos.y)
        onObjectRectsNeeded: setObjectRects(canvas.objectRects())
        onAutoScrollRequested: (dx, dy) => {
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX + dx))
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + dy))
        }

        QQC2.Menu {
            id: inkMenu
            QQC2.MenuItem { text: i18n("Cut"); icon.name: "edit-cut"; onTriggered: ink.cutSelection() }
            QQC2.MenuItem { text: i18n("Copy"); icon.name: "edit-copy"; onTriggered: ink.copySelection() }
            QQC2.MenuItem { text: i18n("Duplicate"); icon.name: "edit-duplicate"; onTriggered: ink.duplicateSelection() }
            QQC2.MenuItem { text: i18n("Rotate Left"); icon.name: "object-rotate-left"; onTriggered: ink.rotateSelection(-90) }
            QQC2.MenuItem { text: i18n("Rotate Right"); icon.name: "object-rotate-right"; onTriggered: ink.rotateSelection(90) }
            QQC2.MenuItem { text: i18n("Delete"); icon.name: "edit-delete"; onTriggered: ink.deleteSelection() }
            QQC2.MenuSeparator {}
            QQC2.MenuItem { text: i18n("Select All"); icon.name: "edit-select-all"; onTriggered: ink.selectAll() }
        }

        // where the pen hovers decides the "auto" ink colour (dark over printouts)
        HoverHandler {
            enabled: ink.tool === "pen"
            onPointChanged: {
                const x = (point.position.x + flick.contentX) / canvas.zoom
                const y = (point.position.y + flick.contentY) / canvas.zoom
                canvas.inkOverPrintout = canvas.printoutAt(x, y, canvas.printoutRevision)
            }
        }
        // Pens and styluses (with pressure). Mouse and touch go through InkCanvas itself.
        PointHandler {
            id: penHandler
            enabled: ink.tool !== "none"
            acceptedDevices: PointerDevice.Stylus | PointerDevice.Airbrush
            acceptedPointerTypes: PointerDevice.Pen | PointerDevice.Eraser
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            onActiveChanged: {
                if (active)
                    ink.penBegin(point.position, point.pressure, point.device.pointerType === PointerDevice.Eraser)
                else
                    ink.penEnd()
            }
            onPointChanged: if (active) ink.penMove(point.position, point.pressure)
        }
    }

    ColorDialog {
        id: inkColorDialog
        property bool forSelection: false
        title: forSelection ? i18nc("@title:window", "Ink Colour") : canvas.isPen ? i18nc("@title:window", "Pen Colour") : i18nc("@title:window", "Highlighter Colour")
        onAccepted: {
            if (forSelection) {
                ink.recolorSelection(selectedColor)
                return
            }
            if (canvas.isPen) {
                inkSettings.penCustom = selectedColor.toString()
                inkSettings.penColor = "custom"
            } else {
                inkSettings.hlCustom = selectedColor.toString()
                inkSettings.hlColor = "custom"
            }
        }
    }

    // Read-only (old version): swallow clicks and drags on the page; scrolling still works.
    MouseArea {
        anchors.fill: flick
        visible: canvas.readOnly
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        cursorShape: Qt.ArrowCursor
        onWheel: (wheel) => wheel.accepted = false
    }

    // middle-button drag pans the page (works over boxes and ink too)
    DragHandler {
        id: panner
        target: null
        acceptedButtons: Qt.MiddleButton
        grabPermissions: PointerHandler.CanTakeOverFromAnything
        property point start
        onActiveChanged: if (active) start = Qt.point(flick.contentX, flick.contentY)
        onTranslationChanged: {
            if (!active)
                return
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, start.x - translation.x))
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, start.y - translation.y))
        }
        cursorShape: active ? Qt.ClosedHandCursor : undefined
    }
    WheelHandler {
        // Ctrl+wheel (and touchpad pinch-as-wheel) zooms around the pointer
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        acceptedModifiers: Qt.ControlModifier
        onWheel: (event) => {
            const p = flick.mapFromItem(canvas, point.position.x, point.position.y)
            canvas.zoomStep(event.angleDelta.y > 0 ? 1 : -1, p.x, p.y)
        }
    }
    PinchHandler {
        target: null
        property real startZoom: 1
        onActiveChanged: if (active) startZoom = canvas.zoom
        onActiveScaleChanged: if (active) canvas.setZoom(startZoom * activeScale, centroid.position.x - flick.x, centroid.position.y - flick.y)
    }
    Shortcut { sequences: [StandardKey.ZoomIn, "Ctrl+="]; onActivated: canvas.zoomStep(1) }
    Shortcut { sequences: [StandardKey.ZoomOut]; onActivated: canvas.zoomStep(-1) }
    Shortcut { sequence: "Ctrl+0"; onActivated: canvas.setZoom(1) }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: (event) => {
            if (event.modifiers & Qt.ControlModifier)
                return // zoom (handler above)
            const step = Kirigami.Units.gridUnit * 3
            // A wheel scrolls by notches (exact multiples of 120; on Wayland it can arrive tagged as a touchpad
            // with a 15 px pixel delta); real touchpads send fine-grained deltas and scroll by pixels.
            const notches = (event.angleDelta.x !== 0 || event.angleDelta.y !== 0)
                            && event.angleDelta.x % 120 === 0 && event.angleDelta.y % 120 === 0
            let dy = !notches && event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y / 120 * step
            let dx = !notches && event.pixelDelta.x !== 0 ? event.pixelDelta.x : event.angleDelta.x / 120 * step
            // Shift+wheel scrolls sideways (some systems already deliver it as horizontal)
            if ((event.modifiers & Qt.ShiftModifier) && dx === 0) { dx = dy; dy = 0 }
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - dx))
        }
    }

    Kirigami.PlaceholderMessage {
        anchors.centerIn: parent
        width: parent.width - Kirigami.Units.gridUnit * 4
        visible: !canvas.document.loaded
        icon.name: "note"
        text: i18n("No page open")
        explanation: canvas.app && canvas.app.compact ? i18n("Go back to the pages to pick one, or add a new page.")
                                                      : i18n("Pick a page on the left, or press Ctrl+N for a new one.")
    }

    // inserting a printout: progress and Cancel
    Kirigami.AbstractCard {
        objectName: "printoutProgress"
        visible: canvas.printoutDone >= 0
        z: 1000
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Kirigami.Units.gridUnit * 2
        width: Kirigami.Units.gridUnit * 20
        contentItem: RowLayout {
            spacing: Kirigami.Units.largeSpacing
            Kirigami.Icon { source: "application-pdf"; implicitWidth: Kirigami.Units.iconSizes.medium; implicitHeight: implicitWidth }
            ColumnLayout {
                Layout.fillWidth: true
                QQC2.Label {
                    Layout.fillWidth: true
                    text: canvas.printoutTotal > 0 ? i18n("Inserting printout… page %1 of %2", Math.min(canvas.printoutDone + 1, canvas.printoutTotal), canvas.printoutTotal)
                                                   : i18n("Inserting printout…")
                    elide: Text.ElideRight
                }
                QQC2.ProgressBar {
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(1, canvas.printoutTotal)
                    value: canvas.printoutDone
                    indeterminate: canvas.printoutTotal <= 0
                }
            }
            QQC2.Button {
                text: i18n("Cancel")
                onClicked: canvas.document.cancelPrintout()
            }
        }
    }
}
