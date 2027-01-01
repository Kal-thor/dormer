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
    // the table last typed in (the ribbon's Table tab acts on it); cleared when a text box takes over
    property var activeTable: null
    // a table cell has the caret: it handles paste/undo itself (page undo when the cell has nothing to undo)
    readonly property bool inTableCell: activeTable !== null && activeTable.focusedCell >= 0
    // vertical scroll position (back/forward after following a link restores it)
    property alias scrollY: flick.contentY

    // ---- ink ----
    property string tool: "none" // none | pen | pencil | fountain | brush | highlighter | laser | eraser | lasso
    readonly property var drawTools: ["pen", "pencil", "fountain", "brush", "highlighter", "laser"]
    readonly property bool drawTool: drawTools.indexOf(tool) >= 0
    // The pens on the Draw ribbon, OneNote-style: each is {id, type: one of drawTools, color: "#rrggbb" or
    // "auto" (follows the page's text colour), effect: "" or an InkLook effect (galaxy, lava…), width}.
    // Kept app-wide in [Ink] pens as JSON; empty = this default set.
    readonly property var defaultPens: [
        { id: "ink", type: "pen", color: "auto", effect: "", width: 2.5 },
        { id: "blue", type: "pen", color: "#2e6fd8", effect: "", width: 2.5 },
        { id: "red", type: "pen", color: "#d93b3b", effect: "", width: 2.5 },
        { id: "pencil", type: "pencil", color: "auto", effect: "", width: 2.5 },
        { id: "fountain", type: "fountain", color: "#1f3a93", effect: "", width: 4 },
        { id: "brush", type: "brush", color: "auto", effect: "", width: 6 },
        { id: "galaxy", type: "pen", color: "#5a2ab0", effect: "galaxy", width: 4 },
        { id: "lava", type: "pen", color: "#e0450a", effect: "lava", width: 4 },
        { id: "yellow", type: "highlighter", color: "#ffe14d", effect: "", width: 18 },
        { id: "green", type: "highlighter", color: "#7ce38b", effect: "", width: 18 },
        { id: "laser", type: "laser", color: "#ff2a2a", effect: "", width: 5 }
    ]
    // what the pen editor offers
    readonly property var penPalette: [
        { color: "auto", label: i18nc("pen colour", "Ink (matches the page)") },
        { color: "#111111", label: i18nc("pen colour", "Black") },
        { color: "#6b6f76", label: i18nc("pen colour", "Grey") },
        { color: "#ffffff", label: i18nc("pen colour", "White") },
        { color: "#d93b3b", label: i18nc("pen colour", "Red") },
        { color: "#e8730c", label: i18nc("pen colour", "Orange") },
        { color: "#f2c12e", label: i18nc("pen colour", "Yellow") },
        { color: "#8bc34a", label: i18nc("pen colour", "Lime") },
        { color: "#2e9e5b", label: i18nc("pen colour", "Green") },
        { color: "#14a3a3", label: i18nc("pen colour", "Teal") },
        { color: "#4aa3ef", label: i18nc("pen colour", "Light Blue") },
        { color: "#2e6fd8", label: i18nc("pen colour", "Blue") },
        { color: "#1f3a93", label: i18nc("pen colour", "Navy") },
        { color: "#6a3fb5", label: i18nc("pen colour", "Purple") },
        { color: "#e0529c", label: i18nc("pen colour", "Pink") },
        { color: "#8b5a2b", label: i18nc("pen colour", "Brown") }
    ]
    // the laser pointer: bright colours that show on any page
    readonly property var laserPalette: [
        { color: "#ff2a2a", label: i18nc("laser colour", "Red") },
        { color: "#ff8a1a", label: i18nc("laser colour", "Orange") },
        { color: "#ffe62a", label: i18nc("laser colour", "Yellow") },
        { color: "#2aff5a", label: i18nc("laser colour", "Green") },
        { color: "#2ae5ff", label: i18nc("laser colour", "Cyan") },
        { color: "#2a7dff", label: i18nc("laser colour", "Blue") },
        { color: "#c22aff", label: i18nc("laser colour", "Purple") },
        { color: "#ff2ad4", label: i18nc("laser colour", "Pink") }
    ]
    function paletteFor(type) {
        return type === "highlighter" ? highlighterPalette : type === "laser" ? laserPalette : penPalette
    }
    readonly property var highlighterPalette: [
        { color: "#ffe14d", label: i18nc("highlighter colour", "Yellow") },
        { color: "#c6f24a", label: i18nc("highlighter colour", "Lime") },
        { color: "#7ce38b", label: i18nc("highlighter colour", "Green") },
        { color: "#5ee0d6", label: i18nc("highlighter colour", "Turquoise") },
        { color: "#7cc8ff", label: i18nc("highlighter colour", "Blue") },
        { color: "#b9a3ff", label: i18nc("highlighter colour", "Lavender") },
        { color: "#ff8ad8", label: i18nc("highlighter colour", "Pink") },
        { color: "#ffb347", label: i18nc("highlighter colour", "Orange") },
        { color: "#ff7a7a", label: i18nc("highlighter colour", "Red") },
        { color: "#c8c8c8", label: i18nc("highlighter colour", "Grey") }
    ]
    readonly property var penEffects: [
        { key: "rainbow", label: i18nc("ink effect", "Rainbow") },
        { key: "galaxy", label: i18nc("ink effect", "Galaxy") },
        { key: "lava", label: i18nc("ink effect", "Lava") },
        { key: "ocean", label: i18nc("ink effect", "Ocean") },
        { key: "gold", label: i18nc("ink effect", "Gold") },
        { key: "silver", label: i18nc("ink effect", "Silver") },
        { key: "rosegold", label: i18nc("ink effect", "Rose Gold") },
        { key: "bronze", label: i18nc("ink effect", "Bronze") }
    ]
    // every kind of pen, with the look a new one starts with (Add Pen, or switching kind in the pen editor)
    readonly property var penKinds: [
        { key: "pen", label: i18nc("pen kind", "Pen"), color: "auto", width: 2.5 },
        { key: "pencil", label: i18nc("pen kind", "Pencil"), color: "auto", width: 2.5 },
        { key: "fountain", label: i18nc("pen kind", "Fountain Pen"), color: "#1f3a93", width: 4 },
        { key: "brush", label: i18nc("pen kind", "Brush Pen"), color: "auto", width: 6 },
        { key: "highlighter", label: i18nc("pen kind", "Highlighter"), color: "#ffe14d", width: 18 },
        { key: "laser", label: i18nc("pen kind", "Laser Pointer"), color: "#ff2a2a", width: 5 }
    ]
    function penKind(key) { return penKinds.find(k => k.key === key) || penKinds[0] }
    readonly property var penSizes: [1, 1.5, 2.5, 4, 6, 9]
    readonly property var highlighterSizes: [8, 12, 18, 26, 36]
    function sizesFor(type) {
        return type === "highlighter" ? highlighterSizes
             : type === "brush" ? [2, 4, 6, 9, 13, 18]
             : type === "fountain" ? [2, 3, 4, 6, 9, 13]
             : type === "laser" ? [3, 5, 8, 12] : penSizes
    }
    Settings {
        id: inkSettings
        category: "Ink"
        property string pens: ""
        property string currentPen: "ink"
        property string lastPen: "ink"          // Ctrl+Alt+D
        property string lastHighlighter: "yellow" // Ctrl+Alt+H
        property string eraserMode: "stroke"      // stroke | area (small/medium/large from before read as area)
        property real eraserSize: 8               // the area eraser's radius in page pixels
        property string eraserLook: "pencil"      // the ribbon picture: pencil (a pencil's eraser end) | block
        property bool keepShape: false            // after drawing a shape, keep drawing that shape (else back to freehand)
        property bool holdToStraighten: true      // rest the pen at the end of a straight-ish stroke: a straight line
        property bool inkToShape: false           // Draw ▸ Ink to Shape: drawn rectangles, circles… become neat shapes
        property bool touchPansOnly: false        // Draw ▸ Pen Mode: fingers scroll instead of drawing
        property real steadiness: 1.5             // Settings ▸ Pens: smoothing of the shake in quick strokes, 0 = off
    }
    // the eraser on the ribbon: whole strokes, or the ink under a circle whose size you set (EraserEditor)
    readonly property bool eraserArea: inkSettings.eraserMode !== "stroke"
    readonly property real eraserMinSize: 2
    readonly property real eraserMaxSize: 48
    readonly property real eraserSize: Math.max(eraserMinSize, Math.min(eraserMaxSize, inkSettings.eraserSize))
    readonly property var eraserPresets: [
        { key: "small", label: i18n("Small"), size: 3 },
        { key: "medium", label: i18n("Medium"), size: 8 },
        { key: "large", label: i18n("Large"), size: 20 }
    ]
    readonly property string eraserLabel: eraserArea ? i18n("Area Eraser") : i18n("Stroke Eraser")
    readonly property string eraserHint: eraserArea ? i18n("Erases only the ink it passes over, %1 px wide", Math.round(eraserSize * 2))
                                                    : i18n("Removes whole strokes")
    function setEraserArea(on) {
        inkSettings.eraserMode = on ? "area" : "stroke"
        pickTool("eraser")
    }
    function setEraserSize(size) {
        inkSettings.eraserSize = Math.max(eraserMinSize, Math.min(eraserMaxSize, Math.round(size)))
        if (!eraserArea)
            inkSettings.eraserMode = "area"
    }
    readonly property string eraserLook: inkSettings.eraserLook === "block" ? "block" : "pencil"
    function setEraserLook(look) { inkSettings.eraserLook = look }
    function editEraser(button) {
        eraserEditor.openFor(button)
    }
    // [ and ] make the area eraser smaller or bigger while it's in hand
    Shortcut {
        sequence: "["
        enabled: canvas.tool === "eraser" && canvas.eraserArea
        onActivated: canvas.setEraserSize(canvas.eraserSize - Math.max(1, Math.round(canvas.eraserSize * 0.2)))
    }
    Shortcut {
        sequence: "]"
        enabled: canvas.tool === "eraser" && canvas.eraserArea
        onActivated: canvas.setEraserSize(canvas.eraserSize + Math.max(1, Math.round(canvas.eraserSize * 0.2)))
    }
    // The pens live in the library (library.json), so they follow the notebooks to other devices. Pens kept on this
    // device by an earlier version ([Ink] pens) move there the first time.
    readonly property var library: app ? app.appLibrary : null
    readonly property var libraryPens: library ? library.pens : []
    readonly property var pens: {
        if (libraryPens.length > 0)
            return libraryPens
        try {
            const list = JSON.parse(inkSettings.pens)
            if (Array.isArray(list) && list.length > 0)
                return list
        } catch (e) {}
        return defaultPens
    }
    function movePensToLibrary() {
        if (!library || inkSettings.pens === "")
            return
        try {
            const list = JSON.parse(inkSettings.pens)
            if (Array.isArray(list) && list.length > 0 && library.pens.length === 0)
                library.pens = list
        } catch (e) {}
        inkSettings.pens = ""
    }
    onLibraryChanged: Qt.callLater(movePensToLibrary)
    Component.onCompleted: Qt.callLater(movePensToLibrary)
    readonly property var currentPen: penById(inkSettings.currentPen) || pens[0]
    readonly property string currentPenId: currentPen.id
    function penById(id) {
        for (const p of pens)
            if (p.id === id)
                return p
        return null
    }
    function setPens(list) {
        if (library)
            library.pens = list
        else
            inkSettings.pens = JSON.stringify(list)
    }
    function resetPens() {
        inkSettings.pens = ""
        if (library)
            library.pens = []
        inkSettings.currentPen = defaultPens[0].id
        inkSettings.lastPen = defaultPens[0].id
        inkSettings.lastHighlighter = "yellow"
        if (drawTool)
            tool = defaultPens[0].type
    }
    // ---- shapes, drawn with the pen in hand (InkStyle::shapes) ----
    readonly property var shapes: [
        { key: "line", label: i18n("Line"), icon: "draw-line" },
        { key: "arrow", label: i18n("Arrow"), icon: "draw-arrow" },
        { key: "double-arrow", label: i18n("Double Arrow"), icon: "draw-arrow-double" },
        { key: "rectangle", label: i18n("Rectangle"), icon: "draw-rectangle" },
        { key: "ellipse", label: i18n("Ellipse"), icon: "draw-ellipse" },
        { key: "triangle", label: i18n("Triangle"), icon: "draw-triangle" },
        { key: "diamond", label: i18n("Diamond"), icon: "draw-diamond" }
    ]
    property string shape: "" // "" = freehand
    readonly property bool keepShape: inkSettings.keepShape
    readonly property bool holdToStraighten: inkSettings.holdToStraighten
    function setKeepShape(on) { inkSettings.keepShape = on }
    function setHoldToStraighten(on) { inkSettings.holdToStraighten = on }
    // how strongly the wobble of quick strokes is evened out when drawn (saved points never change)
    readonly property var steadinessPresets: [
        { key: 0, label: i18nc("stroke smoothing", "Off: exactly as recorded") },
        { key: 0.8, label: i18nc("stroke smoothing", "Light") },
        { key: 1.5, label: i18nc("stroke smoothing", "Normal") },
        { key: 3, label: i18nc("stroke smoothing", "Strong") }
    ]
    readonly property real steadiness: Math.max(0, Math.min(6, inkSettings.steadiness))
    function setSteadiness(v) { inkSettings.steadiness = v }
    function pickShape(key) {
        // shapes use the pen in hand; from Type, the eraser, the lasso or the laser, take up the last pen
        if (!drawTool || tool === "laser") {
            const p = penById(inkSettings.lastPen) || pens.find(q => q.type !== "highlighter" && q.type !== "laser")
            if (p)
                usePen(p.id)
        }
        shape = shape === key ? "" : key
    }
    onToolChanged: if (!drawTool || tool === "laser") shape = ""
    function usePen(id) {
        const p = penById(id)
        if (!p)
            return
        shape = "" // a pen from the gallery draws freehand
        inkSettings.currentPen = id
        if (p.type === "highlighter")
            inkSettings.lastHighlighter = id
        else if (p.type !== "laser")
            inkSettings.lastPen = id
        pickTool(p.type)
    }
    function updatePen(id, changes) {
        setPens(pens.map(p => p.id === id ? Object.assign({}, p, changes) : p))
        // the pen in hand changed kind (pen ↔ highlighter): the ink layer follows
        if (id === currentPenId && drawTool && changes.type !== undefined)
            tool = changes.type
    }
    function addPen(type) {
        const kind = penKind(type)
        const pen = { id: "p" + Date.now().toString(36) + Math.floor(Math.random() * 1296).toString(36), type: kind.key, effect: "",
                      color: kind.color, width: kind.width }
        setPens(pens.concat([pen]))
        usePen(pen.id)
        return pen
    }
    function removePen(id) {
        if (pens.length < 2)
            return
        const at = pens.findIndex(p => p.id === id)
        const list = pens.filter(p => p.id !== id)
        setPens(list)
        if (inkSettings.currentPen === id) {
            const next = list[Math.min(Math.max(at, 0), list.length - 1)]
            inkSettings.currentPen = next.id
            if (drawTool)
                tool = next.type
        }
    }
    function movePen(id, by) {
        const list = pens.slice()
        const at = list.findIndex(p => p.id === id)
        const to = at + by
        if (at < 0 || to < 0 || to >= list.length)
            return
        list.splice(to, 0, list.splice(at, 1)[0])
        setPens(list)
    }
    // the colour strokes are stored with ("auto" resolves to the page's text colour, effects to their stand-in)
    function penColor(pen, overPrintout) {
        if (!pen)
            return Kirigami.Theme.textColor
        if (pen.effect)
            return InkLook.baseColor(pen.effect)
        if (pen.color === "auto")
            return overPrintout ? "#1f1f1f" : Kirigami.Theme.textColor
        return pen.color
    }
    function penName(pen) {
        const kind = penKind(pen.type).label
        let look = ""
        if (pen.effect)
            look = (penEffects.find(e => e.key === pen.effect) || { label: pen.effect }).label
        else {
            const c = paletteFor(pen.type).find(c => c.color === pen.color)
            look = pen.color === "auto" ? i18nc("pen colour, short", "Ink") : c ? c.label : i18nc("pen colour", "Custom colour")
        }
        return i18nc("pen tooltip: look, kind, width", "%1 %2, %3 px", look, kind.toLowerCase(), pen.width)
    }
    // lasso: give the selected ink this pen's look
    function restyleSelectionWith(id) {
        const p = penById(id)
        if (p && p.type !== "laser")
            ink.restyleSelection(p.type, penColor(p, false), p.effect || "", p.width)
    }
    function editPen(id, button) {
        penEditor.openFor(button, id)
    }
    // "auto" ink is dark where the pen is over a file printout (white paper), like text there
    property bool inkOverPrintout: false
    readonly property color inkColor: penColor(currentPen, inkOverPrintout)
    function pickTool(t) {
        tool = t
        if (t !== "none")
            canvas.forceActiveFocus() // leave any text box
    }
    // the last pen / highlighter used from the ribbon (or the first one there)
    Shortcut {
        sequence: "Ctrl+Alt+D"
        enabled: !canvas.readOnly
        onActivated: {
            if (canvas.drawTool && canvas.tool !== "highlighter" && canvas.tool !== "laser")
                return canvas.pickTool("none")
            const writes = (q) => q && q.type !== "highlighter" && q.type !== "laser"
            const p = canvas.penById(inkSettings.lastPen)
            const pen = writes(p) ? p : canvas.pens.find(writes)
            if (pen)
                canvas.usePen(pen.id)
        }
    }
    Shortcut {
        sequence: "Ctrl+Alt+H"
        enabled: !canvas.readOnly
        onActivated: {
            if (canvas.tool === "highlighter")
                return canvas.pickTool("none")
            const p = canvas.penById(inkSettings.lastHighlighter)
            const pen = p && p.type === "highlighter" ? p : canvas.pens.find(q => q.type === "highlighter")
            if (pen)
                canvas.usePen(pen.id)
        }
    }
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
    // View ▸ Switch Background: pages that follow the colour scheme show the opposite (light in a dark scheme)
    readonly property bool switchedBackground: app ? app.appSettings.switchBackground : false
    readonly property bool schemeDark: Kirigami.ColorUtils.brightnessForColor(schemeProbe.Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Dark
    Item {
        id: schemeProbe // the colour scheme's own page colour (the canvas's theme follows the paper)
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false
    }
    readonly property color paperColor: {
        if (look.paper === "theme" && switchedBackground)
            return schemeDark ? "#ffffff" : "#1f2023"
        if (look.paper === "custom")
            return look.paperColor
        for (const p of papers)
            if (p.key === look.paper && p.color)
                return p.color
        return "transparent"
    }
    readonly property bool ownPaper: (look.paper !== "theme" || switchedBackground) && paperColor.a > 0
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
    // KDE draws text natively (hinted, sharpest at 100%), but that's a bitmap the page's scale then stretches, so
    // zoomed text went blurry. Away from 100% the page's text is drawn from the glyph outlines instead (sharp at any size).
    readonly property int pageTextRender: Math.abs(zoom - 1) < 0.001 ? Text.NativeRendering : Text.CurveRendering
    readonly property bool touchPan: (Kirigami.Settings.tabletMode || Kirigami.Settings.hasTransientTouchInput)
                                     && (canvas.tool === "none" || canvas.readOnly || canvas.touchPansOnly)
    readonly property var zoomSteps: [0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0]
    readonly property real viewX: flick.contentX / zoom
    readonly property real viewY: flick.contentY / zoom
    readonly property real viewW: flick.width / zoom
    readonly property real viewH: flick.height / zoom
    // Zoom so the page point under (vx, vy) in the view stays put (default: top-left).
    function setZoom(z, vx, vy) {
        z = Math.max(zoomSteps[0], Math.min(zoomSteps[zoomSteps.length - 1], z))
        if (Math.abs(z - zoom) < 0.0001)
            return
        vx = vx === undefined ? 0 : vx
        vy = vy === undefined ? 0 : vy
        const px = (flick.contentX + vx) / zoom, py = (flick.contentY + vy) / zoom
        zoom = z // contentWidth/Height follow at once (bindings)
        flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, px * z - vx))
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, py * z - vy))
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
    function itemFor(id) {
        const r = document.rowOf(id)
        return r >= 0 ? boxes.itemAt(r) : null
    }
    // With a size (w, h), the whole new object must stay clear, not just its top-left corner.
    function clearSpot(p, w, h) {
        const gap = Kirigami.Units.gridUnit * 0.6
        w = w || 0
        h = h || 0
        for (let pass = 0; pass < 50; ++pass) {
            let moved = false
            for (let i = 0; i < boxes.count; ++i) {
                const it = boxes.itemAt(i)
                if (!it || !it.visible)
                    continue
                if (p.x + w >= it.x - gap * 2 && p.x <= it.x + Math.max(it.width, Kirigami.Units.gridUnit * 4)
                        && p.y + h >= it.y - gap && p.y <= it.y + it.height + gap) {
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
    // the page's right-click ▸ Paste: pictures, ink and tables as Ctrl+V does, text in a new box at the clicked spot
    function pasteHere(plain) {
        if (readOnly)
            return
        if (!plain && pasteImage())
            return
        const id = document.addTextBox(lastClick.x - Kirigami.Units.smallSpacing, lastClick.y - Kirigami.Units.gridUnit * 0.7)
        const item = boxes.itemAt(document.rowOf(id))
        if (!item)
            return
        item.startEditing()
        Qt.callLater(() => { if (plain) item.pastePlain(); else item.editor.paste(); item.sync() })
    }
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
    // ---- OneNote ribbon commands ----
    // the page's text, top to bottom (Send Page, Immersive Reader, Translate)
    function pageText() {
        let items = []
        for (let i = 0; i < boxes.count; ++i) {
            const it = boxes.itemAt(i)
            if (it && (it.kind === "text" || it.kind === "table"))
                items.push(it)
        }
        items.sort((a, b) => a.posY - b.posY || a.posX - b.posX)
        let parts = []
        for (const it of items) {
            if (it.kind === "text") {
                const t = it.editor.getText(0, it.editor.length).trim()
                if (t.length > 0)
                    parts.push(t)
            } else {
                let rows = []
                for (let r = 0; r < document.tableRows(it.objId); ++r) {
                    let cols = []
                    for (let c = 0; c < document.tableColumns(it.objId); ++c)
                        cols.push(document.cellText(it.objId, r, c))
                    rows.push(cols.join("\t"))
                }
                parts.push(rows.join("\n"))
            }
        }
        return parts.join("\n\n")
    }
    function sendPage() {
        const title = document.title || i18n("Untitled page")
        Qt.openUrlExternally("mailto:?subject=" + encodeURIComponent(title) + "&body=" + encodeURIComponent(pageText().slice(0, 6000)))
    }
    function insertMeetingDetails() {
        const now = new Date()
        insertText("## " + i18n("Meeting: %1", document.title || i18n("Untitled page")) + "\n\n"
                   + "- " + i18n("Date: %1", now.toLocaleDateString(Qt.locale(), Locale.LongFormat)) + "\n"
                   + "- " + i18n("Time: %1", now.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) + "\n"
                   + "- " + i18n("Location:") + " \u00a0\n"
                   + "- " + i18n("Participants:") + " \u00a0\n\n"
                   + "**" + i18n("Agenda") + "**\n\n- \u00a0\n\n"
                   + "**" + i18n("Notes") + "**\n\n- \u00a0\n\n"
                   + "**" + i18n("Action items") + "**\n\n- [ ] \u00a0")
    }
    function insertOnlineVideo(url) {
        let u = url.trim()
        if (!/^[a-z]+:/i.test(u))
            u = "https://" + u
        const host = u.replace(/^[a-z]+:\/\//i, "").split("/")[0].replace(/^www\./, "")
        const p = insertPoint()
        const id = document.addTextBox(p.x, p.y)
        document.setMarkdown(id, "▶ [" + i18n("Video on %1", host) + "](" + u + ")")
        Qt.callLater(() => focusObject(id))
    }
    function wordAtCaret() {
        const b = activeBox
        if (!b || !b.editor)
            return ""
        const t = b.editor.getText(0, b.editor.length), at = b.editor.cursorPosition
        let s = at, e = at
        while (s > 0 && /[\p{L}\p{N}'-]/u.test(t[s - 1])) --s
        while (e < t.length && /[\p{L}\p{N}'-]/u.test(t[e])) ++e
        return t.slice(s, e)
    }
    // Thesaurus and Translate open the web (no offline dictionary of meanings or translator is bundled)
    function lookUp(kind, text) {
        text = (text || "").trim()
        if (text.length === 0) {
            if (app) app.showPassiveNotification(i18n("Select a word first"))
            return
        }
        if (kind === "thesaurus")
            Qt.openUrlExternally("https://www.thesaurus.com/browse/" + encodeURIComponent(text.split(/\s+/)[0]))
        else
            Qt.openUrlExternally("https://translate.google.com/?sl=auto&tl=" + Qt.locale().name.split("_")[0]
                                 + "&op=translate&text=" + encodeURIComponent(text.slice(0, 4000)))
    }
    function fitPageWidth() {
        const w = Math.max(canvas.itemsRight, canvas.document.inkRight, Kirigami.Units.gridUnit * 20) + flick.margin
        setZoom(Math.max(zoomSteps[0], Math.min(zoomSteps[zoomSteps.length - 1], (flick.width - Kirigami.Units.largeSpacing) / w)))
        flick.contentX = 0
    }
    function pickPaperColor() {
        colorDialog.selectedColor = canvas.look.paperColor
        colorDialog.open()
    }
    // Check Accessibility: things on the page that are hard to read or follow
    function checkAccessibility() {
        let issues = []
        if (!document.title || document.title.trim().length === 0)
            issues.push(i18n("The page has no title, so it's hard to find and to tell apart in lists."))
        const lum = (c) => {
            const f = (v) => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
            return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b)
        }
        const paper = canvas.ownPaper ? canvas.paperColor : Kirigami.Theme.backgroundColor
        const contrast = (a, b) => { const x = lum(a), y = lum(b); return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05) }
        let lastLevel = 0, lowColors = {}, tiny = 0, headingJump = false, tablesNoHeader = 0
        for (let i = 0; i < boxes.count; ++i) {
            const it = boxes.itemAt(i)
            if (!it)
                continue
            if (it.kind === "table") {
                if (!it.header && document.tableRows(it.objId) > 2)
                    ++tablesNoHeader
                continue
            }
            if (it.kind !== "text")
                continue
            const md = document.markdownOf(it.objId)
            for (const m of md.matchAll(/^(#{1,6}) /gm)) {
                const level = m[1].length
                if (level > lastLevel + 1)
                    headingJump = true
                lastLevel = level
            }
            for (const m of md.matchAll(/color:(#[0-9a-fA-F]{6})/g))
                if (contrast(Qt.color(m[1]), paper) < 3)
                    lowColors[m[1]] = true
            for (const m of md.matchAll(/font-size:([0-9.]+)pt/g))
                if (parseFloat(m[1]) < 9)
                    ++tiny
        }
        if (headingJump)
            issues.push(i18n("Headings skip a level (e.g. Heading 1 then Heading 3); screen readers use them to move around."))
        const lc = Object.keys(lowColors)
        if (lc.length > 0)
            issues.push(i18np("Text in %2 is hard to read on this page colour (low contrast).", "Text in %1 colours (%2) is hard to read on this page colour (low contrast).", lc.length, lc.join(", ")))
        if (tiny > 0)
            issues.push(i18np("%1 piece of text is smaller than 9 pt.", "%1 pieces of text are smaller than 9 pt.", tiny))
        if (tablesNoHeader > 0)
            issues.push(i18np("A table has no header row (Table tab ▸ Header Row).", "%1 tables have no header row (Table tab ▸ Header Row).", tablesNoHeader))
        accessibilityDialog.issues = issues
        accessibilityDialog.open()
    }
    Kirigami.PromptDialog {
        id: accessibilityDialog
        objectName: "accessibilityDialog"
        property var issues: []
        parent: QQC2.Overlay.overlay
        title: i18n("Check Accessibility")
        subtitle: issues.length === 0 ? i18n("No problems found on this page.") : issues.map(s => "• " + s).join("\n\n")
        standardButtons: Kirigami.Dialog.Ok
    }
    // Insert ▸ Screen Clipping (Spectacle): the picture goes where pictures go
    function screenClip() {
        Platform.screenClip()
    }
    Connections {
        target: Platform
        function onScreenClipped(path) {
            canvas.insertImages(["file://" + path])
        }
    }
    // Alt+Shift+D / T / F: date, time, date and time (OneNote's keys)
    Shortcut { sequence: "Alt+Shift+D"; enabled: !canvas.readOnly && canvas.document.loaded; onActivated: canvas.insertText(new Date().toLocaleDateString(Qt.locale(), Locale.LongFormat)) }
    Shortcut { sequence: "Alt+Shift+T"; enabled: !canvas.readOnly && canvas.document.loaded; onActivated: canvas.insertText(new Date().toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) }
    Shortcut { sequence: "Alt+Shift+F"; enabled: !canvas.readOnly && canvas.document.loaded; onActivated: canvas.insertText(new Date().toLocaleString(Qt.locale(), Locale.ShortFormat)) }

    // ---- Draw tab: Ink to Shape, Ink Replay, Pen Mode ----
    readonly property bool inkToShape: inkSettings.inkToShape
    function setInkToShape(on) { inkSettings.inkToShape = on }
    readonly property bool replaying: ink.replaying
    function toggleReplay() { ink.replaying ? ink.stopReplay() : ink.startReplay() }
    readonly property bool touchPansOnly: inkSettings.touchPansOnly
    function setTouchPansOnly(on) { inkSettings.touchPansOnly = on }

    // ---- voice and recordings (optional: Dictation/Transcriber need voxtype, Recorder needs Qt Multimedia) ----
    readonly property bool dictationAvailable: Dictation.available
    readonly property bool dictating: Dictation.active
    function dictate() {
        if (!activeBox && !Dictation.active) {
            // something to type into
            const p = insertPoint()
            const id = document.addTextBox(p.x, p.y)
            Qt.callLater(() => focusObject(id))
        }
        Dictation.toggle()
    }
    readonly property bool transcribeAvailable: Transcriber.available
    readonly property bool audioAvailable: Recorder.audioAvailable
    readonly property bool videoAvailable: Recorder.videoAvailable
    property var transcribeBox: null
    function transcribeLive() {
        transcribeBox = activeBox && activeBox.editor ? activeBox : null
        if (!Transcriber.startRecording() && app)
            app.showPassiveNotification(i18n("Couldn't start recording"))
    }
    function transcribeFile() {
        transcribeBox = activeBox && activeBox.editor ? activeBox : null
        audioDialog.open()
    }
    FileDialog {
        id: audioDialog
        title: i18n("Transcribe a Recording")
        nameFilters: [i18n("Audio (*.wav *.mp3 *.m4a *.ogg *.oga *.opus *.flac *.webm)"), i18n("All files (*)")]
        onAccepted: if (!Transcriber.transcribeFile(selectedFile.toString()) && canvas.app) canvas.app.showPassiveNotification(i18n("Can't read that file"))
    }
    Connections {
        target: Transcriber
        function onTranscribed(text) {
            if (canvas.transcribeBox && canvas.transcribeBox.editor)
                canvas.transcribeBox.editor.forceActiveFocus()
            canvas.insertText(text.trim().length > 0 ? text.trim() : i18n("(Nothing was heard in the recording)"))
            canvas.transcribeBox = null
        }
        function onFailed(message) { if (canvas.app) canvas.app.showPassiveNotification(message) }
    }
    function startRecording(kind) {
        recorderBar.kind = kind
        recorderBar.visible = true
        if (!recorderBar.start()) {
            recorderBar.visible = false
            if (app) app.showPassiveNotification(Recorder.errorString || i18n("Couldn't start recording"))
        }
    }
    function attachRecording(path) {
        const p = insertPoint()
        const id = document.addAttachment(Recorder.toUrl(path), p.x, p.y)
        if (id.length > 0)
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
        if (id.length > 0) {
            Qt.callLater(() => focusObject(id))
            return true
        }
        return pasteTable(p)
    }
    // Tab-separated text on the clipboard (cells copied from a spreadsheet or a table) becomes a new table.
    function pasteTable(p) {
        const grid = document.clipboardGrid(false)
        if (grid.length === 0)
            return false
        // roughly the size it will have, so it lands below what's there rather than over it
        p = clearSpot(p, Math.min(grid[0].length, 20) * Kirigami.Units.gridUnit * 6, grid.length * Kirigami.Units.gridUnit * 1.6)
        const id = document.addTableFromClipboard(p.x, p.y)
        if (id.length === 0)
            return false
        Qt.callLater(() => {
            const item = boxes.itemAt(document.rowOf(id))
            if (item) {
                item.fitColumns(true, false) // part of the paste's undo step
                ensureVisible(item)
                item.startEditing()
            }
        })
        return true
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
        enabled: canvas.document.loaded && !canvas.readOnly && !formatBar.editing && !canvas.inTableCell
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

    // the title's font: the page's own (document.titleStyle), else Settings ▸ Text's title font
    readonly property string defaultTitleFamily: app ? app.titleFamily : Kirigami.Theme.defaultFont.family
    readonly property real defaultTitleSize: app ? app.titleSize : Math.round(Kirigami.Theme.defaultFont.pointSize * 1.9)
    readonly property string titleFamily: (document && document.titleStyle.family) || defaultTitleFamily
    readonly property real titleSize: document && document.titleStyle.size > 0 ? document.titleStyle.size : defaultTitleSize
    readonly property alias titleField: titleInput
    // prop "family" / "size"; "" / 0 goes back to the default
    function setTitleStyle(prop, value) {
        let s = Object.assign({}, document.titleStyle)
        if (value)
            s[prop] = value
        else
            delete s[prop]
        document.titleStyle = s
    }
    function stepTitleSize(dir) {
        const next = TextFormatter.stepFontSize(titleSize, dir)
        setTitleStyle("size", Math.abs(next - defaultTitleSize) < 0.01 ? 0 : next)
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
            icon.source: Icons.get("bookmark-new"); icon.color: "transparent"
            onTriggered: canvas.makeDefault(canvas.look)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Reset to Default Look")
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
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
    readonly property bool ribbonAtBottom: app ? app.compact : false
    // Desktop: the window gives the ribbon a slot of its own under the header, so it spans the window above the
    // notebook and page panes (OneNote-like). The phone layout keeps it inside the canvas, at the bottom.
    property Item ribbonHost: null
    readonly property bool ribbonOutside: ribbonHost !== null && !ribbonAtBottom
    readonly property Item ribbonTop: formatBar.visible && !ribbonAtBottom && !ribbonOutside ? formatBar : null
    FormatBar {
        id: formatBar
        parent: canvas.ribbonOutside ? canvas.ribbonHost : canvas
        // phone layout: at the bottom, so it sits right above the on-screen keyboard
        anchors { left: parent.left; right: parent.right
                  top: canvas.ribbonAtBottom ? undefined : parent.top
                  bottom: canvas.ribbonAtBottom ? parent.bottom : undefined }
        box: canvas.activeBox
        document: canvas.document
        tool: canvas.tool
        pens: canvas.pens
        currentPenId: canvas.currentPenId
        onToolPicked: (t) => canvas.pickTool(t)
        onPenPicked: (id) => canvas.usePen(id)
        onPenEditRequested: (id, button) => canvas.editPen(id, button)
        onPenRestyleRequested: (id) => canvas.restyleSelectionWith(id)
        onPenAddRequested: (type, button) => canvas.editPen(canvas.addPen(type).id, button)
        onPageMenuRequested: (button) => pageMenu.popup(button, 0, button.height)
        onInsertImageRequested: imageDialog.open()
        onInsertFileRequested: attachDialog.open()
        onInsertPrintoutRequested: printoutDialog.open()
        canvas: canvas
        app: canvas.app
        floatingHost: floatHost
        floatingShown: !!canvas.app && canvas.app.drawBarShown
        onFloatingCloseRequested: canvas.app.setDrawBar(false)
        onInsertTableRequested: (button) => tablePicker.popup(button, 0, button.height)
        // fully hidden (its arrow) only on desktop; the phone's bottom bar has its own Hide the Tools
        visible: canvas.document.loaded && !canvas.readOnly && !(canvas.ribbonOutside && hidden)
    }

    Loader {
        id: topExtra
        anchors { left: parent.left; right: sideExtra.left; top: canvas.ribbonTop ? formatBar.bottom : parent.top }
        sourceComponent: canvas.topComponent
        height: item ? item.implicitHeight : 0
    }
    Kirigami.InlineMessage {
        id: readOnlyBanner
        objectName: "readOnlyBanner"
        anchors { left: parent.left; right: sideExtra.left; top: topExtra.bottom; margins: Kirigami.Units.smallSpacing }
        visible: canvas.readOnly
        type: Kirigami.MessageType.Information
        icon.source: Icons.get("view-history"); icon.color: "transparent"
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
        icon.source: Icons.get("document-sync"); icon.color: "transparent"
        text: i18n("This page was changed on another device at the same time. Their copy is kept in History.")
        actions: [
            Kirigami.Action {
                text: i18nc("@action:button sync conflict", "Merge Both")
                icon.source: Icons.get("merge"); icon.color: "transparent"
                tooltip: i18n("Adds what's only in their copy. Where both of you changed the same box, theirs goes beside yours.")
                onTriggered: canvas.app.mergeConflict(canvas.syncConflict)
            },
            Kirigami.Action {
                text: i18nc("@action:button sync conflict", "Compare…")
                icon.source: Icons.get("view-history"); icon.color: "transparent"
                onTriggered: canvas.app.compareConflict(canvas.syncConflict)
            },
            Kirigami.Action {
                text: i18nc("@action:button sync conflict", "Keep Mine")
                icon.source: Icons.get("dialog-ok"); icon.color: "transparent"
                onTriggered: canvas.app.keepMineConflict(canvas.syncConflict)
            }
        ]
    }
    // Unused pictures and files in this notebook add up (Main checks in the background a few seconds after it opens).
    Kirigami.InlineMessage {
        id: tidyBanner
        objectName: "tidyBanner"
        anchors { left: parent.left; right: sideExtra.left
                  top: syncBanner.visible ? syncBanner.bottom : readOnlyBanner.visible ? readOnlyBanner.bottom : topExtra.bottom
                  margins: Kirigami.Units.smallSpacing }
        visible: !canvas.readOnly && canvas.document.loaded && !!canvas.app && canvas.app.visibleTidyText.length > 0
        type: Kirigami.MessageType.Information
        icon.source: Icons.get("edit-clear-all"); icon.color: "transparent"
        text: canvas.app ? canvas.app.visibleTidyText : ""
        actions: [
            Kirigami.Action {
                text: i18nc("@action:button unused files", "Tidy…")
                icon.source: Icons.get("edit-clear-all"); icon.color: "transparent"
                tooltip: i18n("See them and move the ones you don't need to the notebook's trash")
                onTriggered: canvas.app.askTidy(canvas.app.visibleTidyHint.notebook)
            },
            Kirigami.Action {
                text: i18nc("@action:button unused files", "Not Now")
                icon.source: Icons.get("dialog-cancel"); icon.color: "transparent"
                tooltip: i18n("Don't mention it again until more unused files pile up")
                onTriggered: canvas.app.dismissTidyHint()
            }
        ]
    }
    readonly property Item bannersBottom: tidyBanner.visible ? tidyBanner : syncBanner.visible ? syncBanner
        : readOnlyBanner.visible ? readOnlyBanner : topExtra
    Loader {
        id: sideExtra
        anchors { right: parent.right; top: canvas.ribbonTop ? formatBar.bottom : parent.top
                  bottom: formatBar.visible && canvas.ribbonAtBottom ? formatBar.top : parent.bottom }
        sourceComponent: canvas.sideComponent
        width: item ? item.implicitWidth : 0
    }

    // Page-level undo when no text box is being edited (a focused TextEdit handles Ctrl+Z itself).
    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: canvas.document.canUndo && !canvas.readOnly && !(formatBar.editing) && !canvas.inTableCell
        onActivated: canvas.document.undo()
    }
    Shortcut {
        // Ctrl+Y too, but only where StandardKey.Redo lacks it: on Windows it's already in there, and a sequence listed
        // twice makes the shortcut ambiguous, so neither fires (ink redo did nothing on Windows).
        sequences: Qt.platform.os === "windows" ? [StandardKey.Redo] : [StandardKey.Redo, "Ctrl+Y"]
        enabled: canvas.document.canRedo && !canvas.readOnly && !(formatBar.editing) && !canvas.inTableCell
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

    // The page's top-right buttons, as in OneNote: in Full Page the notebook drop-down and the floating Draw toolbar's
    // switch, then Search and Full Page in both desktop modes.
    component CornerButton: QQC2.ToolButton {
        id: cb
        property int glyphSize: Kirigami.Units.iconSizes.smallMedium
        property string tip
        focusPolicy: Qt.NoFocus
        implicitHeight: Math.round(Kirigami.Units.gridUnit * 1.9)
        // our own icon: the desktop style paints the icon in its background, which this replaces
        contentItem: Item {
            implicitWidth: Kirigami.Units.iconSizes.smallMedium
            implicitHeight: Kirigami.Units.iconSizes.smallMedium
            Kirigami.Icon {
                anchors.centerIn: parent
                width: cb.glyphSize
                height: width
                source: cb.icon.source
            }
        }
        background: Rectangle {
            radius: Kirigami.Units.cornerRadius
            color: cb.checked ? Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
                 : cb.down ? Qt.alpha(Kirigami.Theme.textColor, 0.15)
                 : cb.hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.08) : "transparent"
            border.width: 1
            border.color: cb.checked ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.3)
        }
        QQC2.ToolTip.visible: hovered && tip.length > 0
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        QQC2.ToolTip.text: tip
    }
    component PageAction: CornerButton {
        id: pageAction
        glyphSize: Kirigami.Units.iconSizes.small
        implicitHeight: Math.max(glyphSize + 10, Math.round(Kirigami.Units.gridUnit * 1.45))
        implicitWidth: implicitHeight
        anchors.verticalCenter: parent.verticalCenter
        display: QQC2.AbstractButton.IconOnly
        icon.color: "transparent"
        background: Rectangle {
            radius: 4
            color: pageAction.down ? Qt.alpha(Kirigami.Theme.textColor, 0.22)
                 : pageAction.hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.14) : "transparent"
            border.color: pageAction.hovered || pageAction.down ? Qt.alpha("black", 0.65) : "transparent"
        }
    }
    Row {
        id: cornerButtons
        objectName: "cornerButtons"
        anchors { top: flick.top; right: flick.right; topMargin: Kirigami.Units.smallSpacing
                  rightMargin: (vbar.visible ? vbar.width : 0) + Kirigami.Units.smallSpacing }
        z: 100
        spacing: Kirigami.Units.smallSpacing
        visible: !!canvas.app && !canvas.app.compact && canvas.document.loaded
        readonly property bool full: !!canvas.app && canvas.app.fullPage
        CornerButton {
            id: notebooksButton
            objectName: "notebooksButton"
            visible: cornerButtons.full
            readonly property var book: canvas.app ? lib.indexForPath(canvas.app.currentNotebookPath) : null
            readonly property string bookColor: book && book.valid ? lib.colorAt(book) : ""
            readonly property string bookIcon: book && book.valid ? (lib.iconNameAt(book) || "folder-notes") : "folder-notes"
            readonly property string coverUrl: book && book.valid ? Icons.cover(bookIcon, bookColor, lib.coverOnlyAt(book)) : ""
            Accessible.name: i18n("Notebooks")
            tip: i18n("Notebooks: pick a notebook, section and page. The pin docks them at the side (Ctrl+Shift+F11).")
            contentItem: RowLayout {
                spacing: 2
                Kirigami.Icon {
                    source: notebooksButton.coverUrl || Icons.get(notebooksButton.bookIcon)
                    isMask: notebooksButton.bookColor.length > 0 && !notebooksButton.coverUrl
                    color: isMask ? notebooksButton.bookColor : "transparent"
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Layout.preferredWidth
                }
                Kirigami.Icon {
                    source: Icons.get("arrow-down")
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small - 4
                    Layout.preferredHeight: Layout.preferredWidth
                }
            }
            onClicked: canvas.app.openNotebookFlyout(notebooksButton)
        }
        CornerButton {
            id: drawBarButton
            objectName: "drawBarButton"
            visible: cornerButtons.full && !canvas.readOnly
            implicitWidth: implicitHeight
            display: QQC2.AbstractButton.IconOnly
            icon.source: Icons.get("draw-pen-tip"); icon.color: "transparent"
            checkable: true
            checked: !!canvas.app && canvas.app.drawBarShown
            onToggled: { canvas.app.setDrawBar(checked); checked = Qt.binding(() => !!canvas.app && canvas.app.drawBarShown) }
            Accessible.name: i18n("Draw")
            tip: checked ? i18n("Hide the Draw toolbar") : i18n("Draw: pens, eraser and lasso over the page")
        }
        PageAction {
            objectName: "pageSearchButton"
            icon.source: Icons.get("page-search")
            Accessible.name: i18n("Search notes")
            tip: i18n("Search all notebooks (Ctrl+E)")
            onClicked: canvas.searchEverywhere(canvas.findTerm)
        }
        PageAction {
            id: fullPageButton
            objectName: "fullPageButton"
            readonly property bool on: !!canvas.app && canvas.app.focusMode
            icon.source: Icons.get(on ? "page-contract" : "page-expand")
            Accessible.name: on ? i18n("Leave Full Page View") : i18n("Full Page View")
            tip: on ? i18n("Leave Full Page View (F11)") : i18n("Full Page View: just the page (F11)")
            onClicked: canvas.app.focusMode = !canvas.app.focusMode
        }
    }
    // where the ribbon puts its floating Draw toolbar (Full Page): over the top of the page, clear of the corner buttons
    Item {
        id: floatHost
        objectName: "floatHost"
        anchors { fill: flick; rightMargin: vbar.visible ? vbar.width : 0 }
        z: 99
        readonly property real reserved: cornerButtons.width + Kirigami.Units.largeSpacing * 2
    }

    Flickable {
        id: flick
        anchors { left: parent.left; right: sideExtra.left
                  bottom: formatBar.visible && canvas.ribbonAtBottom ? formatBar.top : parent.bottom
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

        // full desktop bars whenever the page is bigger than the view; the desktop style otherwise shrinks them to a
        // 2 px line that only shows while scrolling once any touch input has been seen
        // Laid out here rather than by the Flickable (which runs both the full length, so they cross in the
        // bottom-right corner): each stops short of the other, leaving the corner square empty.
        QQC2.ScrollBar.vertical: QQC2.ScrollBar {
            id: vbar
            parent: flick.parent
            z: 1
            interactive: !Kirigami.Settings.isMobile
            anchors { top: flick.top; right: flick.right; bottom: flick.bottom
                      bottomMargin: hbar.visible ? hbar.height : 0 }
        }
        QQC2.ScrollBar.horizontal: QQC2.ScrollBar {
            id: hbar
            parent: flick.parent
            z: 1
            interactive: !Kirigami.Settings.isMobile
            anchors { left: flick.left; right: flick.right; bottom: flick.bottom
                      rightMargin: vbar.visible ? vbar.width : 0 }
        }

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
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                // Type tool (OneNote's "select objects or type text"): a click types, a drag selects ink and boxes
                property point pressAt
                property bool banding: false
                onPressed: (mouse) => {
                    pageArea.forceActiveFocus()
                    canvas.lastClick = Qt.point(mouse.x, mouse.y)
                    pressAt = Qt.point(mouse.x, mouse.y)
                    banding = false
                    // right-click on the page itself: paste / insert here, select all…
                    if (mouse.button === Qt.RightButton)
                        blankMenu.popup()
                }
                onPositionChanged: (mouse) => {
                    if (!pressed || !(mouse.buttons & Qt.LeftButton) || canvas.tool !== "none" || canvas.readOnly)
                        return
                    if (!banding && Math.hypot(mouse.x - pressAt.x, mouse.y - pressAt.y) * canvas.zoom < Qt.styleHints.startDragDistance)
                        return
                    banding = true
                    ink.boxSelect(Qt.rect(Math.min(pressAt.x, mouse.x), Math.min(pressAt.y, mouse.y),
                                          Math.abs(mouse.x - pressAt.x), Math.abs(mouse.y - pressAt.y)), false)
                }
                onReleased: (mouse) => {
                    if (!banding || mouse.button !== Qt.LeftButton)
                        return
                    ink.boxSelect(Qt.rect(Math.min(pressAt.x, mouse.x), Math.min(pressAt.y, mouse.y),
                                          Math.abs(mouse.x - pressAt.x), Math.abs(mouse.y - pressAt.y)), true)
                    canvas.forceActiveFocus() // Delete, arrows, Ctrl+C act on the selection
                }
                onClicked: (mouse) => {
                    if (!banding && mouse.button === Qt.LeftButton)
                        canvas.startTextAt(mouse.x, mouse.y)
                }
            }

            ColumnLayout {
                id: header
                visible: !(canvas.app && canvas.app.appSettings.hidePageTitle)
                // a narrower margin on phones
                x: canvas.app && canvas.app.compact ? Kirigami.Units.gridUnit : Kirigami.Units.gridUnit * 3
                y: Kirigami.Units.gridUnit * 1.5
                width: Math.min(Kirigami.Units.gridUnit * 32, flick.width - x * 2)
                spacing: Kirigami.Units.smallSpacing

                TextInput {
                    id: titleInput
                    objectName: "pageTitle"
                    renderType: canvas.pageTextRender
                    Layout.fillWidth: true
                    text: canvas.document.title
                    font.family: canvas.titleFamily
                    font.pointSize: canvas.titleSize
                    color: Kirigami.Theme.textColor
                    selectionColor: Kirigami.Theme.highlightColor
                    selectedTextColor: Kirigami.Theme.highlightedTextColor
                    selectByMouse: true
                    clip: true
                    onTextEdited: canvas.document.title = text
                    Keys.onReturnPressed: pageArea.forceActiveFocus()
                    Keys.onEnterPressed: pageArea.forceActiveFocus()
                    Keys.onEscapePressed: (event) => { event.accepted = formatBar.closeLists() }
                    // Ctrl+Shift+> / < : the title one size up or down (as in text boxes; not Settings)
                    Keys.onShortcutOverride: (event) => {
                        if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier)
                                && [Qt.Key_Less, Qt.Key_Greater, Qt.Key_Comma, Qt.Key_Period].indexOf(event.key) >= 0)
                            event.accepted = true
                    }
                    Keys.onPressed: (event) => {
                        if (!(event.modifiers & Qt.ControlModifier) || !(event.modifiers & Qt.ShiftModifier) || canvas.readOnly)
                            return
                        if (event.key === Qt.Key_Greater || event.key === Qt.Key_Period) {
                            canvas.stepTitleSize(1)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Less || event.key === Qt.Key_Comma) {
                            canvas.stepTitleSize(-1)
                            event.accepted = true
                        }
                    }

                    QQC2.Label {
                        anchors.fill: parent
                        visible: titleInput.text.length === 0
                        text: i18n("Untitled page")
                        font: titleInput.font
                        renderType: canvas.pageTextRender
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
                        renderType: canvas.pageTextRender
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
                            icon.source: Icons.get("view-calendar"); icon.color: "transparent"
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
        // over the page but not the scroll bars: ink stops at them, and they get the clicks
        anchors.fill: flick
        anchors.rightMargin: vbar.visible ? vbar.width : 0
        anchors.bottomMargin: hbar.visible ? hbar.height : 0
        visible: canvas.document.loaded
        document: canvas.document
        tool: canvas.readOnly || canvas.tool === "pan" || canvas.tool === "space" ? "none" : canvas.tool
        inkToShape: canvas.inkToShape
        touchDraws: !canvas.touchPansOnly
        color: canvas.inkColor
        penWidth: canvas.currentPen.width
        nibAngle: canvas.currentPen.nib !== undefined ? canvas.currentPen.nib : 45
        effect: canvas.currentPen.effect || ""
        eraserRadius: canvas.eraserArea ? canvas.eraserSize : 8
        eraseWholeStrokes: !canvas.eraserArea
        shape: canvas.drawTool ? canvas.shape : ""
        holdToStraighten: canvas.holdToStraighten
        steadiness: canvas.steadiness
        onShapeDrawn: if (!canvas.keepShape) canvas.shape = ""
        offsetX: flick.contentX
        offsetY: flick.contentY
        zoom: canvas.zoom
        selectionColor: Kirigami.Theme.highlightColor
        // the page takes the keys (Delete, arrows, Ctrl+C…) for a selection made with the mouse or pen
        onDrawingChanged: if (drawing && tool === "lasso") canvas.forceActiveFocus()
        onContextMenuRequested: (pos) => inkMenu.popup(ink, pos.x, pos.y)
        onObjectRectsNeeded: setObjectRects(canvas.objectRects())
        // two fingers while drawing: pinch zooms around them, moving them pans
        onViewGesture: (centre, pan, scale) => {
            if (Math.abs(scale - 1) > 0.0005)
                canvas.setZoom(canvas.zoom * scale, centre.x, centre.y)
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - pan.x))
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - pan.y))
        }
        onAutoScrollRequested: (dx, dy) => {
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX + dx))
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + dy))
        }

        // the page's own right-click menu (blank space): things that go at the clicked spot
        QQC2.Menu {
            id: blankMenu
            property bool hasText: false
            property bool hasOther: false
            onAboutToShow: {
                hasText = TextFormatter.clipboardHasText()
                hasOther = ink.canPaste() || canvas.document.clipboardHasImage() || canvas.document.clipboardGrid(false).length > 0
            }
            QQC2.MenuItem {
                text: i18n("Paste   (Ctrl+V)"); icon.source: Icons.get("edit-paste"); icon.color: "transparent"
                enabled: !canvas.readOnly && (blankMenu.hasText || blankMenu.hasOther)
                onTriggered: canvas.pasteHere(false)
            }
            QQC2.MenuItem {
                text: i18n("Paste as Plain Text"); icon.source: Icons.get("edit-paste-style"); icon.color: "transparent"
                enabled: !canvas.readOnly && blankMenu.hasText && !blankMenu.hasOther
                onTriggered: canvas.pasteHere(true)
            }
            QQC2.MenuSeparator {}
            QQC2.MenuItem {
                text: i18n("Type Here"); icon.source: Icons.get("edit-select-text"); icon.color: "transparent"
                enabled: !canvas.readOnly
                onTriggered: canvas.startTextAt(canvas.lastClick.x, canvas.lastClick.y)
            }
            QQC2.Menu {
                title: i18n("Insert")
                enabled: !canvas.readOnly
                QQC2.MenuItem { text: i18n("Picture…"); icon.source: Icons.get("insert-image"); icon.color: "transparent"; onTriggered: imageDialog.open() }
                QQC2.MenuItem { text: i18n("Table (3 × 2)"); icon.source: Icons.get("insert-table"); icon.color: "transparent"; onTriggered: canvas.insertTable(2, 3) }
                QQC2.MenuItem { text: i18n("Screen Clipping"); icon.source: Icons.get("screen-clipping"); icon.color: "transparent"; enabled: Platform.screenClipAvailable(); onTriggered: canvas.screenClip() }
                QQC2.MenuItem { text: i18n("File Printout…"); icon.source: Icons.get("document-print-preview"); icon.color: "transparent"; onTriggered: printoutDialog.open() }
                QQC2.MenuItem { text: i18n("File Attachment…"); icon.source: Icons.get("mail-attachment"); icon.color: "transparent"; onTriggered: attachDialog.open() }
            }
            QQC2.MenuItem {
                text: i18n("Select All"); icon.source: Icons.get("edit-select-all"); icon.color: "transparent"
                onTriggered: { canvas.pickTool("lasso"); ink.selectAll(); canvas.forceActiveFocus() }
            }
            QQC2.MenuItem {
                text: i18n("Page Lines and Colour…"); icon.source: Icons.get("format-background"); icon.color: "transparent"
                enabled: !canvas.readOnly
                onTriggered: Qt.callLater(() => pageMenu.popup())
            }
            QQC2.MenuSeparator {}
            QQC2.MenuItem {
                text: i18n("Copy Link to Page"); icon.source: Icons.get("insert-link"); icon.color: "transparent"
                enabled: !!canvas.app
                onTriggered: canvas.app.copyItemLink(canvas.document.path)
            }
        }
        QQC2.Menu {
            id: inkMenu
            QQC2.MenuItem { text: i18n("Cut"); icon.source: Icons.get("edit-cut"); icon.color: "transparent"; onTriggered: ink.cutSelection() }
            QQC2.MenuItem { text: i18n("Copy"); icon.source: Icons.get("edit-copy"); icon.color: "transparent"; onTriggered: ink.copySelection() }
            QQC2.MenuItem { text: i18n("Duplicate"); icon.source: Icons.get("edit-duplicate"); icon.color: "transparent"; onTriggered: ink.duplicateSelection() }
            QQC2.MenuItem { text: i18n("Rotate Left"); icon.source: Icons.get("object-rotate-left"); icon.color: "transparent"; onTriggered: ink.rotateSelection(-90) }
            QQC2.MenuItem { text: i18n("Rotate Right"); icon.source: Icons.get("object-rotate-right"); icon.color: "transparent"; onTriggered: ink.rotateSelection(90) }
            QQC2.MenuItem { text: i18n("Delete"); icon.source: Icons.get("edit-delete"); icon.color: "transparent"; onTriggered: ink.deleteSelection() }
            QQC2.MenuSeparator {}
            QQC2.MenuItem { text: i18n("Select All"); icon.source: Icons.get("edit-select-all"); icon.color: "transparent"; onTriggered: ink.selectAll() }
        }

        // where the pen hovers decides the "auto" ink colour (dark over printouts)
        HoverHandler {
            enabled: ["pen", "pencil", "fountain", "brush"].indexOf(ink.tool) >= 0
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
        property string penId
        title: i18nc("@title:window", "Pen Colour")
        onAccepted: canvas.updatePen(penId, { color: selectedColor.toString(), effect: "" })
    }

    EraserEditor {
        id: eraserEditor
        canvas: canvas
    }
    PenEditor {
        id: penEditor
        canvas: canvas
        onMoreColorsRequested: (id) => {
            const p = canvas.penById(id)
            inkColorDialog.penId = id
            inkColorDialog.selectedColor = canvas.penColor(p, false)
            inkColorDialog.open()
        }
    }

    // Panning Hand and Insert Space: over everything on the page (boxes and ink) while one of them is the tool
    MouseArea {
        id: pageTool
        objectName: "pageToolArea"
        anchors.fill: ink
        visible: (canvas.tool === "pan" || canvas.tool === "space") && !canvas.readOnly && canvas.document.loaded
        hoverEnabled: true
        cursorShape: canvas.tool === "pan" ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.SizeVerCursor
        property point start
        property point startContent
        property real lineY: -1     // page y of the insert-space line
        property real dragY: -1     // page y the drag has reached
        readonly property real pageY: (flick.contentY + mouseY) / canvas.zoom
        onPressed: (mouse) => {
            start = Qt.point(mouse.x, mouse.y)
            startContent = Qt.point(flick.contentX, flick.contentY)
            if (canvas.tool === "space") {
                lineY = (flick.contentY + mouse.y) / canvas.zoom
                dragY = lineY
            }
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            if (canvas.tool === "pan") {
                flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, startContent.x - (mouse.x - start.x)))
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, startContent.y - (mouse.y - start.y)))
            } else {
                // up takes space away, but never past what's above the line
                const limit = canvas.document.spaceLimit(lineY)
                dragY = Math.max(lineY - limit, (flick.contentY + mouse.y) / canvas.zoom)
            }
        }
        onReleased: {
            if (canvas.tool === "space" && Math.abs(dragY - lineY) > 2)
                canvas.document.insertSpace(lineY, dragY - lineY)
            lineY = -1
            dragY = -1
        }
        onWheel: (wheel) => wheel.accepted = false
        // where the space goes: a line across the page, and the band being added (or taken away)
        Rectangle {
            visible: canvas.tool === "space" && (pageTool.containsMouse || pageTool.pressed)
            width: parent.width
            height: 2
            y: (pageTool.pressed ? pageTool.lineY * canvas.zoom - flick.contentY : pageTool.mouseY) - 1
            color: Kirigami.Theme.highlightColor
        }
        Rectangle {
            visible: canvas.tool === "space" && pageTool.pressed && Math.abs(pageTool.dragY - pageTool.lineY) > 0
            width: parent.width
            y: Math.min(pageTool.lineY, pageTool.dragY) * canvas.zoom - flick.contentY
            height: Math.abs(pageTool.dragY - pageTool.lineY) * canvas.zoom
            color: Qt.alpha(Kirigami.Theme.highlightColor, pageTool.dragY > pageTool.lineY ? 0.15 : 0.3)
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.highlightColor, 0.6)
            Kirigami.Icon {
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.medium
                height: width
                visible: parent.height > height
                source: Icons.get("insert-space")
            }
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: canvas.tool === "pan" || canvas.tool === "space" || ink.replaying
        onActivated: {
            if (ink.replaying)
                ink.stopReplay()
            else
                canvas.pickTool("none")
        }
    }

    // recording audio or video into the page (Insert ▸ Record Audio / Record Video)
    RecorderBar {
        id: recorderBar
        objectName: "recorderBar"
        visible: false
        z: 6
        anchors.horizontalCenter: flick.horizontalCenter
        anchors.top: flick.top
        anchors.topMargin: Kirigami.Units.largeSpacing
        onStopped: (path) => { visible = false; canvas.attachRecording(path) }
        onCancelled: visible = false
        onFailed: (message) => { visible = false; if (canvas.app) canvas.app.showPassiveNotification(message) }
    }
    // Transcribe ▸ Start Transcribing: recording, then turning it into text
    Rectangle {
        objectName: "transcribeBar"
        visible: Transcriber.recording || Transcriber.busy
        z: 6
        anchors.horizontalCenter: flick.horizontalCenter
        anchors.top: flick.top
        anchors.topMargin: Kirigami.Units.largeSpacing
        width: transRow.implicitWidth + Kirigami.Units.largeSpacing * 2
        height: transRow.implicitHeight + Kirigami.Units.smallSpacing * 2
        radius: Kirigami.Units.cornerRadius + 2
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
        Kirigami.Theme.inherit: false
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
        RowLayout {
            id: transRow
            anchors.centerIn: parent
            Rectangle { width: 10; height: 10; radius: 5; color: "#e0383e"; visible: Transcriber.recording }
            QQC2.BusyIndicator { running: Transcriber.busy; visible: Transcriber.busy; implicitWidth: Kirigami.Units.iconSizes.small * 1.5; implicitHeight: implicitWidth }
            QQC2.Label {
                text: Transcriber.busy ? i18n("Transcribing…")
                      : i18n("Listening %1", Math.floor(Transcriber.duration / 60000) + ":" + String(Math.floor(Transcriber.duration / 1000) % 60).padStart(2, "0"))
            }
            QQC2.Button {
                visible: Transcriber.recording
                text: i18n("Stop and Transcribe")
                icon.source: Icons.get("media-playback-stop"); icon.color: "transparent"
                onClicked: Transcriber.stopAndTranscribe()
            }
            QQC2.ToolButton {
                icon.source: Icons.get("dialog-close"); icon.color: "transparent"
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Cancel")
                onClicked: Transcriber.cancel()
            }
        }
    }
    // Ink Replay running: a bar to stop it
    Rectangle {
        visible: ink.replaying
        z: 6
        anchors.horizontalCenter: flick.horizontalCenter
        anchors.bottom: flick.bottom
        anchors.bottomMargin: Kirigami.Units.largeSpacing
        width: replayRow.implicitWidth + Kirigami.Units.largeSpacing * 2
        height: replayRow.implicitHeight + Kirigami.Units.smallSpacing * 2
        radius: Kirigami.Units.cornerRadius + 2
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
        Kirigami.Theme.inherit: false
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
        RowLayout {
            id: replayRow
            anchors.centerIn: parent
            QQC2.Label { text: i18n("Ink Replay") }
            QQC2.ProgressBar { from: 0; to: 1; value: ink.replayProgress; Layout.preferredWidth: Kirigami.Units.gridUnit * 8 }
            QQC2.Button { text: i18n("Stop"); onClicked: ink.stopReplay() }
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
        // a mouse thing only: on a touchscreen it would take over a finger drawing on the page
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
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
        // with a pen, eraser or lasso in hand the ink layer handles two fingers itself (pan + zoom, InkCanvas)
        enabled: canvas.tool === "none" || canvas.readOnly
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
        icon.source: Icons.get("note"); icon.color: "transparent"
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
            Kirigami.Icon { source: Icons.get("application-pdf"); implicitWidth: Kirigami.Units.iconSizes.medium; implicitHeight: implicitWidth }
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