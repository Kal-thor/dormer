// SPDX-License-Identifier: GPL-3.0-or-later
// The ribbon: Home · Insert · Draw · History · Review · View tabs over one row of tools.
// Buttons never take focus, so the caret in the text box stays put.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtCore
import org.kde.kirigami as Kirigami
import Dormer

QQC2.ToolBar {
    id: bar

    property var box: null
    readonly property var edit: box ? box.editor : null
    readonly property bool editing: edit !== null && edit.activeFocus
    readonly property var selFont: editing ? (edit.cursorPosition, edit.text, edit.selectionEnd, box.pending, box.charState()) : null
    // the font and size in use (for the font boxes); kept while the boxes themselves have the focus
    readonly property var fontNow: editing ? (edit.cursorPosition, edit.text, edit.selectionStart, edit.selectionEnd, box.pending, box.fontState()) : null
    property var lastFont: null
    onFontNowChanged: if (fontNow) lastFont = fontNow
    // the page title takes the font boxes too (its own font and size, stored with the page)
    readonly property var titleField: canvas ? canvas.titleField : null
    readonly property bool titleEditing: titleField !== null && titleField !== undefined && titleField.activeFocus
    // what the font boxes style: "box" (a text box) or "title"; kept while the boxes have the focus
    property string fontTarget: "box"
    onEditingChanged: if (editing) fontTarget = "box"
    onTitleEditingChanged: if (titleEditing) fontTarget = "title"
    readonly property bool fontForTitle: fontTarget === "title" && canvas !== null && (titleEditing || fontBoxBusy)
    readonly property var fontShown: fontForTitle
        ? { family: canvas.titleFamily, size: canvas.titleSize, defaultFamily: canvas.defaultTitleFamily, defaultSize: canvas.defaultTitleSize }
        : box && lastFont ? lastFont : null
    function styleFont(prop, value) {
        if (fontForTitle) {
            canvas.setTitleStyle(prop, value)
            backToText() // (text boxes take the focus back in styleText)
        } else
            styleText(prop, value)
    }
    // a font box has (or is about to take) the focus: the text box it styles stays, even while empty
    readonly property bool fontBoxBusy: fontCombo.typing || fontCombo.armed || sizeCombo.typing || sizeCombo.armed
    onFontBoxBusyChanged: if (!fontBoxBusy && box && box.dropIfEmpty) box.dropIfEmpty()
    // Esc in the text box closes an open font / size list first (the lists never take the focus)
    function closeLists() {
        for (const c of [fontCombo, sizeCombo]) {
            if (c.listOpen) {
                c.closeList()
                return true
            }
        }
        return false
    }
    function backToText() {
        if (fontTarget === "title" && titleField)
            titleField.forceActiveFocus()
        else if (box)
            box.editor.forceActiveFocus()
    }
    readonly property int heading: editing ? (edit.cursorPosition, TextFormatter.headingAt(edit.textDocument, edit.cursorPosition)) : 0
    readonly property var paraTags: editing ? (edit.cursorPosition, edit.text, TextFormatter.tagsAt(edit.textDocument, edit.cursorPosition)) : []
    readonly property int listKind: editing ? (edit.cursorPosition, edit.text, TextFormatter.listKindAt(edit.textDocument, edit.cursorPosition)) : -1
    property PageDocument document
    // the page canvas (zoom, find, inserting) and the app window (history, trash, search, layouts)
    property var canvas: null
    property var app: null

    // phone layout (app.compact): the ribbon is one row at the bottom of the page, above the keyboard,
    // with a tab picker instead of the tab row and finger-sized buttons
    readonly property bool compact: app ? app.compact : false
    readonly property real touchSize: Math.round(Kirigami.Units.gridUnit * 2.5)
    // (0 = the desktop style's own size; Breeze, the mobile style, sizes icons to the label font)
    readonly property int btnIcon: compact ? Kirigami.Units.iconSizes.smallMedium
                                           : Kirigami.Settings.isMobile ? Kirigami.Units.iconSizes.sizeForLabels : 0
    position: compact ? QQC2.ToolBar.Footer : QQC2.ToolBar.Header
    signal pageMenuRequested(Item button)

    // ---- ink ----
    property string tool: "none"         // none (type) | pen | pencil | highlighter | eraser | lasso
    property var pens: []                // the pen gallery (PageCanvas.pens)
    property string currentPenId: ""
    signal toolPicked(string tool)
    signal penPicked(string id)
    signal penEditRequested(string id, Item button)
    signal penRestyleRequested(string id)
    signal penAddRequested(string type, Item button)
    signal insertImageRequested()
    signal insertTableRequested(Item button)
    signal insertFileRequested()
    signal insertPrintoutRequested()
    readonly property bool inkTool: ["pen", "pencil", "fountain", "brush", "highlighter", "laser"].indexOf(tool) >= 0
    readonly property bool inkSel: canvas && canvas.inkLayer ? canvas.inkLayer.hasSelection : false
    // lasso holding strokes: a click on a pen gives them its look
    readonly property bool restyling: (tool === "lasso" || tool === "none") && inkSel && canvas.inkLayer.selection.length > 0
    // the selection's buttons (cut, copy, rotate…): with the lasso, or once Select or Type has picked something
    readonly property bool selTools: tool === "lasso" || (tool === "none" && inkSel)
    // a click on a pen: take it up; on the pen in hand: edit it (OneNote-like); with a lasso of ink: restyle it
    function penClicked(id, button) {
        if (restyling)
            penRestyleRequested(id)
        else if (inkTool && currentPenId === id)
            penEditRequested(id, button)
        else
            penPicked(id)
    }

    // ---- text styling (core/styledtext.h): presets; the colour buttons remember the last pick ----
    readonly property var fontColors: [
        { color: "#d93b3b", label: i18nc("text colour", "Red") },
        { color: "#e8730c", label: i18nc("text colour", "Orange") },
        { color: "#b8860b", label: i18nc("text colour", "Gold") },
        { color: "#2e9e5b", label: i18nc("text colour", "Green") },
        { color: "#14a3a3", label: i18nc("text colour", "Teal") },
        { color: "#2e6fd8", label: i18nc("text colour", "Blue") },
        { color: "#6a3fb5", label: i18nc("text colour", "Purple") },
        { color: "#c2408f", label: i18nc("text colour", "Pink") },
        { color: "#7f8c8d", label: i18nc("text colour", "Grey") },
        { color: "#000000", label: i18nc("text colour", "Black") }
    ]
    readonly property var highlightColors: [
        { color: "#ffe14d", label: i18nc("highlight colour", "Yellow") },
        { color: "#7ce38b", label: i18nc("highlight colour", "Green") },
        { color: "#7cc8ff", label: i18nc("highlight colour", "Blue") },
        { color: "#ff8ad8", label: i18nc("highlight colour", "Pink") },
        { color: "#ffb366", label: i18nc("highlight colour", "Orange") },
        { color: "#c9a7ff", label: i18nc("highlight colour", "Purple") },
        { color: "#d9d9d9", label: i18nc("highlight colour", "Grey") }
    ]
    Settings {
        id: styleSettings
        category: "TextStyle"
        property string fontColor: "#d93b3b"
        property string highlight: "#ffe14d"
        property string script: "sub" // the Subscript button's last pick: sub | super
    }

    // ---- ribbon menus: they take the focus, so the text box they act on is remembered when one opens ----
    property var menuBox: null
    property real menuSpacing: 1
    property int menuHeading: -1
    function captureBox() {
        menuBox = editing ? box : null
        menuSpacing = menuBox ? TextFormatter.lineSpacingAt(edit.textDocument, edit.cursorPosition) : 1
        menuHeading = menuBox ? heading : -1
    }
    function withBox(f) {
        const b = menuBox
        if (!b)
            return
        f(b)
        b.editor.forceActiveFocus()
    }
    function listKindOf(b) { return TextFormatter.listKindAt(b.editor.textDocument, b.editor.cursorPosition) }
    function toggleScript(kind, b) {
        b = b || box
        if (!b)
            return
        b.setStyle("valign", b.charState().valign === kind ? "" : kind)
        b.editor.forceActiveFocus()
    }
    // Format Painter: copies the character formatting at the caret, then gives it to the next text selected
    property var painter: null
    function startPainter() {
        if (painter) {
            painter = null
            return
        }
        if (!editing)
            return
        const st = box.charState()
        painter = { bold: !!st.bold, italic: !!st.italic, strikeout: !!st.strikeout, underline: !!st.underline,
                    color: st.color || "", highlight: st.highlight || "", family: st.family || "", size: st.size || 0,
                    valign: st.valign || "" }
        painterFrom = edit.selectionStart + ":" + edit.selectionEnd
    }
    property string painterFrom: ""
    readonly property string selKey: editing ? edit.selectionStart + ":" + edit.selectionEnd : ""
    onSelKeyChanged: if (painter && editing && edit.selectionStart !== edit.selectionEnd && selKey !== painterFrom) painterTimer.restart()
    Timer {
        id: painterTimer
        interval: 450
        onTriggered: {
            if (!bar.painter || !bar.editing || bar.edit.selectionStart === bar.edit.selectionEnd)
                return
            const p = bar.painter
            bar.painter = null
            for (const k in p)
                bar.box.setStyle(k, p[k])
        }
    }
    readonly property var equations: [
        { label: i18n("Area of a circle"), eq: "A = πr²" },
        { label: i18n("Pythagorean theorem"), eq: "a² + b² = c²" },
        { label: i18n("Quadratic formula"), eq: "x = (−b ± √(b² − 4ac)) / 2a" },
        { label: i18n("Binomial theorem"), eq: "(x + a)ⁿ = Σₖ₌₀ⁿ (ⁿₖ) xᵏ aⁿ⁻ᵏ" },
        { label: i18n("Expansion of a sum"), eq: "(1 + x)ⁿ = 1 + nx/1! + n(n − 1)x²/2! + …" },
        { label: i18n("Trig identity"), eq: "sin²α + cos²α = 1" },
        { label: i18n("Euler's identity"), eq: "e^(iπ) + 1 = 0" }
    ]
    readonly property var symbols: ["€", "£", "¥", "©", "®", "™", "±", "≠", "≤", "≥", "÷", "×", "∞", "µ", "α", "β",
                                    "π", "Ω", "∑", "√", "∫", "∆", "°", "‰", "←", "→", "↑", "↓", "↔", "⇒", "✓", "✗",
                                    "•", "…", "—", "–", "§", "¶", "½", "¼", "¾", "²", "³", "♥", "★", "☺", "♪", "☐"]
    // the Draw tab's pen pictures: Dormer's (ink over most of the pen) or OneNote's (open barrel with a contrasting outline)
    readonly property var penLooks: [
        { key: "dormer", label: i18n("Dormer (Coloured Pens)") },
        { key: "onenote", label: i18n("OneNote (Outlined Pens, Coloured Tips)") }
    ]
    readonly property string penLook: app ? app.penLook : "dormer"
    // style the selection (or what's typed next) in the box being edited, and give it the focus back
    function styleText(prop, value) {
        if (!box)
            return
        box.setStyle(prop, value)
        box.editor.forceActiveFocus()
    }

    // ---- tabs (presets: add one with an entry here and a page in the StackLayout below) ----
    readonly property var tabs: [
        { key: "home", label: i18nc("@title:tab ribbon", "Home") },
        { key: "insert", label: i18nc("@title:tab ribbon", "Insert") },
        { key: "draw", label: i18nc("@title:tab ribbon", "Draw") },
        { key: "history", label: i18nc("@title:tab ribbon", "History") },
        { key: "review", label: i18nc("@title:tab ribbon", "Review") },
        { key: "view", label: i18nc("@title:tab ribbon", "View") },
        // contextual (OneNote's Table Layout): shown while a table is being worked on; keep it last
        { key: "table", label: i18nc("@title:tab ribbon", "Table"), contextual: true }
    ]
    readonly property var tbl: canvas ? canvas.activeTable : null
    readonly property bool tableOn: tbl !== null && tbl !== undefined
    readonly property bool inCell: tableOn && tbl.focusedCell >= 0
    function tabShown(t) { return !t.contextual || (t.key === "table" && tableOn) }
    // (later: a page undo rebuilds the table and the caret goes straight back into it)
    onTableOnChanged: if (!tableOn) tableTabGone.restart()
    Timer {
        id: tableTabGone
        interval: 200
        onTriggered: if (!bar.tableOn && bar.currentTab === "table") bar.currentTab = "home"
    }
    Component.onCompleted: if (currentTab === "table" && !tableOn) currentTab = "home"
    Settings {
        id: ribbonSettings
        category: "Ribbon"
        property string tab: "home"
        // tools row folded away (click the open tab again); the tab names stay
        property bool collapsed: false
        // the whole ribbon (tab names too) hidden by its arrow; the header's ribbon button or Ctrl+Shift+R brings it back
        property bool hidden: false
    }
    property alias collapsed: ribbonSettings.collapsed
    property alias hidden: ribbonSettings.hidden
    function showRibbon() { hidden = false; collapsed = false }
    // clicking the open tab folds the tools away (Settings ▸ Layout can turn this off)
    readonly property bool foldOnClick: app ? app.ribbonFoldOnClick : true
    function tabClicked(key) {
        if (key === currentTab && foldOnClick && !collapsed)
            collapsed = true
        else {
            collapsed = false
            currentTab = key
        }
    }
    property alias currentTab: ribbonSettings.tab
    readonly property int tabIndex: Math.max(0, tabs.findIndex(t => t.key === currentTab))
    function showTab(key) { currentTab = key }

    // Command palette: every button on every tab, as [{name, group, shortcut, icon, enabled, run}].
    // Read from the buttons themselves, so new ribbon buttons show up without a list to keep in step.
    // A button's shortcut comes from its tooltip, e.g. "Bold (Ctrl+B)".
    function commands() {
        const out = []
        const seen = {}
        const scName = /\(([^()]*?(?:Ctrl|Alt|Shift|F\d+|Esc)[^()]*)\)/
        const visit = (item, tab) => {
            for (const c of item.children) {
                const isButton = c.hasOwnProperty("checkable") && typeof c.clicked === "function" && c.icon !== undefined
                if (isButton) {
                    const tip = c.tip !== undefined ? String(c.tip) : ""
                    const tipName = tip.replace(/\s*\([^)]*\)\s*$/, "").replace(/\s*;.*$/, "")
                    const text = String(c.text || "")
                    const name = text.length > 3 ? text : (tipName || text)
                    if (name.length > 0) {
                        const m = tip.match(scName)
                        const shortcut = m ? m[1].split(/[;,]/)[0].trim() : ""
                        const key = tab.key + "\u0001" + name
                        if (!seen[key]) {
                            seen[key] = true
                            const button = c
                            out.push({ name: name, group: tab.label, shortcut: shortcut, icon: c.icon.source.toString() || "",
                                       enabled: c.enabled,
                                       run: () => {
                                           if (bar.currentTab !== tab.key && !bar.collapsed)
                                               bar.showTab(tab.key)
                                           button.clicked()
                                       } })
                        }
                    }
                }
                visit(c, tab)
            }
        }
        for (let t = 0; t < ribbonStack.children.length && t < tabs.length; ++t)
            visit(ribbonStack.children[t], tabs[t])
        return out
    }
    // picking a pen (shortcut or tablet) brings up Draw; leaving Draw goes back to typing
    onToolChanged: if (tool !== "none" && tool !== "space" && currentTab !== "draw") currentTab = "draw"
    onCurrentTabChanged: if (currentTab !== "draw" && tool !== "none" && !(tool === "space" && currentTab === "insert")) toolPicked("none")

    // keep the normal theme even when the page below uses its own paper colours
    Kirigami.Theme.inherit: false
    Kirigami.Theme.colorSet: Kirigami.Theme.Header

    component Tip: QQC2.ToolTip {}
    component ToolChoice: QQC2.ToolButton {
        property string key
        property string tip
        focusPolicy: Qt.NoFocus
        // phones: icon only (the names are in the tab picker's room otherwise)
        display: bar.compact ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
        Layout.preferredWidth: bar.compact ? bar.touchSize : -1
        Layout.preferredHeight: bar.compact ? bar.touchSize : -1
        icon.width: bar.btnIcon
        icon.height: bar.btnIcon
        checkable: true
        checked: bar.tool === key
        onClicked: bar.toolPicked(key)
        QQC2.ToolTip.text: tip
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    component Swatch: QQC2.ToolButton {
        id: sw
        property color swatch
        property bool current
        property string tip
        focusPolicy: Qt.NoFocus
        checkable: true
        checked: current
        // clicking a checkable button breaks the binding; put it back (restyling a lasso selection checks nothing)
        onToggled: checked = Qt.binding(() => sw.current)
        implicitWidth: implicitHeight
        contentItem: Item {
            Rectangle {
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.small + 2
                height: width
                radius: width / 2
                color: sw.swatch
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
            }
        }
        QQC2.ToolTip.text: tip
        QQC2.ToolTip.visible: hovered && tip.length > 0
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    // a pen in the gallery: drawn in its own ink; a small arrow marks the pen in hand (click it again to edit)
    component PenButton: QQC2.ToolButton {
        id: pb
        required property var modelData
        readonly property bool current: bar.inkTool && bar.currentPenId === modelData.id
        objectName: "pen-" + modelData.id
        focusPolicy: Qt.NoFocus
        checkable: true
        checked: current
        onToggled: checked = Qt.binding(() => pb.current)
        // not `text`: the desktop style's background would paint it under the picture
        readonly property string label: bar.canvas ? bar.canvas.penName(modelData) : ""
        Accessible.name: label
        readonly property string tip: label // the command palette lists pens by this
        contentItem: Item {
            implicitWidth: Math.round(Kirigami.Units.gridUnit * 1.3) + (pb.current ? Kirigami.Units.smallSpacing * 2 + 2 : 0)
            implicitHeight: Math.round(Kirigami.Units.gridUnit * 1.75)
            PenIcon {
                width: Math.round(Kirigami.Units.gridUnit * 1.3)
                height: parent.height
                anchors.verticalCenter: parent.verticalCenter
                kind: pb.modelData.type
                look: bar.penLook
                color: bar.canvas ? bar.canvas.penColor(pb.modelData, false) : "black"
                effect: pb.modelData.effect || ""
                outline: Qt.alpha(Kirigami.Theme.textColor, 0.45)
            }
            Kirigami.Icon {
                visible: pb.current
                source: Icons.get("arrow-down")
                width: Kirigami.Units.iconSizes.small / 2 + 2
                height: width
                anchors { right: parent.right; bottom: parent.bottom }
            }
        }
        onClicked: {
            checked = Qt.binding(() => pb.current)
            bar.penClicked(modelData.id, pb)
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onTapped: bar.penEditRequested(pb.modelData.id, pb)
        }
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onLongPressed: bar.penEditRequested(pb.modelData.id, pb)
        }
        QQC2.ToolTip.text: label + (pb.current ? "\n" + i18n("Click again to change it (or right-click any pen)")
                                   : bar.restyling ? "\n" + i18n("Click to give the selected ink this look") : "")
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    // the eraser, drawn like the pens; clicking it again (or right-clicking) picks stroke or area erasing and the size
    component EraserButton: QQC2.ToolButton {
        id: eb
        readonly property bool current: bar.tool === "eraser"
        readonly property bool area: bar.canvas !== null && bar.canvas.eraserArea
        readonly property bool block: bar.canvas !== null && bar.canvas.eraserLook === "block"
        readonly property real iconWidth: Math.round(Kirigami.Units.gridUnit * (block ? 1.75 : 1.3))
        objectName: "ribbonEraser"
        focusPolicy: Qt.NoFocus
        checkable: true
        checked: current
        onToggled: checked = Qt.binding(() => eb.current)
        readonly property string label: bar.canvas ? bar.canvas.eraserLabel : i18n("Eraser")
        Accessible.name: label
        readonly property string tip: label
        contentItem: Item {
            implicitWidth: eb.iconWidth + (eb.current ? Kirigami.Units.smallSpacing * 2 + 2 : 0)
            implicitHeight: Math.round(Kirigami.Units.gridUnit * 1.75)
            PenIcon {
                id: eraserIcon
                width: eb.iconWidth
                height: parent.height
                anchors.verticalCenter: parent.verticalCenter
                kind: eb.block ? "eraser" : "pencil-eraser"
                look: bar.penLook
                color: "#e8728c"
                outline: Qt.alpha(Kirigami.Theme.textColor, 0.45)
            }
            Kirigami.Icon {
                visible: eb.current
                source: Icons.get("arrow-down")
                width: Kirigami.Units.iconSizes.small / 2 + 2
                height: width
                anchors { right: parent.right; bottom: parent.bottom }
            }
        }
        onClicked: {
            checked = Qt.binding(() => eb.current)
            if (eb.current)
                bar.canvas.editEraser(eb)
            else
                bar.toolPicked("eraser")
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onTapped: bar.canvas.editEraser(eb)
        }
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onLongPressed: bar.canvas.editEraser(eb)
        }
        QQC2.ToolTip.text: label + (bar.canvas ? " · " + bar.canvas.eraserHint : "") + " (Ctrl+Alt+E)"
                           + (eb.current ? "\n" + i18n("Click again to change the eraser or its size") : "")
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    // a ribbon button: icon only by default, with a tooltip
    component Btn: QQC2.ToolButton {
        property string tip: text
        focusPolicy: Qt.NoFocus
        display: QQC2.AbstractButton.IconOnly
        // finger-sized on phones
        Layout.preferredWidth: bar.compact ? bar.touchSize : -1
        Layout.preferredHeight: bar.compact ? bar.touchSize : -1
        icon.width: bar.btnIcon
        icon.height: bar.btnIcon
        QQC2.ToolTip.text: tip
        QQC2.ToolTip.visible: hovered && tip.length > 0
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    // text formatting: only while a text box is being edited
    component FmtButton: Btn {
        enabled: bar.editing
    }
    readonly property bool pageOpen: document !== null && document.loaded
    // One tab's tools. When the window is narrower than the row it scrolls sideways (wheel or drag), and, as set
    // in Settings ▸ Layout (`app.ribbonOverflow`): ‹ › arrows at the edges page through it (hold to glide), and a
    // ⋯ button at the right lists the tools that are out of sight (picking one scrolls to it and uses it).
    // Phones keep the plain swipe with faded edges.
    component RibbonRow: Flickable {
        id: ribbonFlick
        default property alias tools: row.data
        clip: true
        readonly property string overflowMode: bar.compact ? "scroll" : (bar.app && bar.app.ribbonOverflow ? bar.app.ribbonOverflow : "both")
        readonly property bool overflowing: row.implicitWidth > width + 1
        readonly property bool arrows: overflowing && (overflowMode === "both" || overflowMode === "arrows")
        readonly property bool moreMenu: overflowing && (overflowMode === "both" || overflowMode === "menu")
        // with the ⋯ button the row can scroll a little further, so its last tool comes out from under it
        contentWidth: row.implicitWidth + (moreMenu ? moreBox.width : 0)
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        readonly property real maxX: Math.max(0, contentWidth - width)
        readonly property bool moreLeft: contentX > 1
        readonly property bool moreRight: contentX < maxX - 1
        // what the edge controls cover: tools under them count as out of sight
        readonly property real leftCover: leftBox.visible ? leftBox.width : 0
        readonly property real rightCover: (rightBox.visible ? rightBox.width : 0) + (moreBox.visible ? moreBox.width : 0)
        onMaxXChanged: if (contentX > maxX) contentX = maxX
        function scrollTo(x, animate) {
            x = Math.max(0, Math.min(maxX, x))
            glide.stop()
            if (animate) {
                glide.to = x
                glide.start()
            } else
                contentX = x
        }
        // one click on an arrow: most of a screenful, keeping a tool's width of overlap
        function pageBy(dir) {
            const step = Math.max(Kirigami.Units.gridUnit * 4, width - leftCover - rightCover - Kirigami.Units.gridUnit * 3)
            scrollTo((glide.running ? glide.to : contentX) + dir * step, true)
        }
        // bring a tool fully into the part of the row the edge controls don't cover
        function reveal(item) {
            const x = item.mapToItem(row, 0, 0).x
            const pad = Kirigami.Units.smallSpacing
            // where the edge controls will be once scrolled there
            const lc = Kirigami.Units.gridUnit * 1.6 * (arrows ? 1 : 0)
            const rc = (arrows ? Kirigami.Units.gridUnit * 1.6 : 0) + (moreMenu ? moreBox.width : 0)
            if (x - pad < contentX + leftCover)
                scrollTo(x - pad - (x - pad - lc > 0 ? lc : 0), false)
            else if (x + item.width + pad > contentX + width - rightCover)
                scrollTo(x + item.width + pad - width + rc, false)
        }
        // the tools now out of sight, in row order: [{name, icon, item, sep}]
        function hiddenTools() {
            const out = []
            const lo = contentX + leftCover - 1, hi = contentX + width - rightCover + 1
            const visit = (item) => {
                for (const c of item.children) {
                    if (!c.visible || c.width <= 0)
                        continue
                    const x = c.mapToItem(row, 0, 0).x
                    if (x >= lo && x + c.width <= hi)
                        continue // in full view
                    if (c.weight !== undefined && c.icon === undefined && typeof c.openList !== "function") { // a Sep between groups
                        if (out.length > 0 && !out[out.length - 1].sep)
                            out.push({ sep: true })
                        continue
                    }
                    const isButton = c.hasOwnProperty("checkable") && typeof c.clicked === "function" && c.icon !== undefined
                    const isCombo = typeof c.openList === "function"
                    if (isButton || isCombo) {
                        const tip = c.tip !== undefined ? String(c.tip) : ""
                        // the tooltip's name, without its shortcut "(Ctrl+B)" or explanation "…: copies …"
                        let name = typeof c.label === "string" && c.label.length > 0 ? c.label
                                 : tip.split("\n")[0].replace(/\s*\([^)]*\)\s*$/, "").replace(/\s*;.*$/, "").replace(/:\s.*$/, "")
                        if (name.length === 0)
                            name = String(c.text || "")
                        if (name.length > 0)
                            out.push({ name: name, item: c, enabled: c.enabled,
                                       icon: isButton && c.icon.source.toString().length > 0 ? c.icon.source.toString()
                                           : (typeof c.iconName === "string" && c.iconName.length > 0 ? Icons.get(c.iconName).toString() : "") })
                    } else
                        visit(c) // a group of tools
                }
            }
            visit(row)
            while (out.length > 0 && out[out.length - 1].sep)
                out.pop()
            return out
        }
        function useTool(e) {
            const it = e.item
            const b = bar.menuBox
            if (b)
                b.editor.forceActiveFocus() // the ⋯ menu took the focus; formatting needs the text box back
            reveal(it)
            Qt.callLater(() => {
                if (typeof it.openList === "function")
                    it.openList()
                else
                    it.clicked()
            })
        }
        NumberAnimation {
            id: glide
            target: ribbonFlick
            property: "contentX"
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
        RowLayout {
            id: row
            height: parent.height
            spacing: 0
        }
        // ---- edge controls (outside the scrolled content) ----
        // phones: fade the edge, so it reads as "swipe for more"
        Rectangle {
            parent: ribbonFlick
            visible: !ribbonFlick.arrows && !ribbonFlick.moreMenu && ribbonFlick.moreRight
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: Kirigami.Units.gridUnit * 1.5
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.alpha(Kirigami.Theme.backgroundColor, 0) }
                GradientStop { position: 1; color: Kirigami.Theme.backgroundColor }
            }
        }
        Rectangle {
            parent: ribbonFlick
            visible: !ribbonFlick.arrows && ribbonFlick.moreLeft
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: Kirigami.Units.gridUnit * 1.5
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Kirigami.Theme.backgroundColor }
                GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.backgroundColor, 0) }
            }
        }
        EdgeArrow {
            id: leftBox
            parent: ribbonFlick
            flick: ribbonFlick
            dir: -1
            visible: ribbonFlick.arrows && ribbonFlick.moreLeft
            anchors.left: parent.left
        }
        EdgeArrow {
            id: rightBox
            parent: ribbonFlick
            flick: ribbonFlick
            dir: 1
            visible: ribbonFlick.arrows && ribbonFlick.moreRight
            anchors.right: moreBox.visible ? moreBox.left : parent.right
        }
        // ⋯: a menu of the tools out of sight
        Rectangle {
            id: moreBox
            parent: ribbonFlick
            visible: ribbonFlick.moreMenu
            color: Kirigami.Theme.backgroundColor
            width: Math.round(Kirigami.Units.gridUnit * 1.9)
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            Kirigami.Separator {
                anchors { left: parent.left; top: parent.top; bottom: parent.bottom
                          topMargin: Kirigami.Units.smallSpacing; bottomMargin: Kirigami.Units.smallSpacing }
            }
            QQC2.ToolButton {
                id: moreBtn
                objectName: "ribbonMore"
                anchors.fill: parent
                anchors.margins: Kirigami.Units.smallSpacing
                anchors.leftMargin: Kirigami.Units.smallSpacing + 1
                focusPolicy: Qt.NoFocus
                display: QQC2.AbstractButton.IconOnly
                icon.source: Icons.get("view-more-horizontal")
                icon.width: Kirigami.Units.iconSizes.small
                icon.height: Kirigami.Units.iconSizes.small
                checked: moreList.visible
                onClicked: {
                    if (moreList.visible) {
                        moreList.close()
                        return
                    }
                    bar.captureBox()
                    moreList.fill(ribbonFlick.hiddenTools())
                    moreList.popup(moreBtn, moreBtn.width - moreList.implicitWidth, moreBtn.height)
                }
                QQC2.ToolTip.text: i18n("Tools that don't fit")
                QQC2.ToolTip.visible: hovered && !moreList.visible
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
            QQC2.Menu {
                id: moreList
                objectName: "ribbonMoreMenu"
                function fill(entries) {
                    while (count > 0) {
                        const old = itemAt(0)
                        removeItem(old)
                        old.destroy()
                    }
                    for (const e of entries)
                        addItem(e.sep ? moreSep.createObject(null) : moreEntry.createObject(null, { entry: e }))
                }
                Component { id: moreSep; QQC2.MenuSeparator {} }
                Component {
                    id: moreEntry
                    QQC2.MenuItem {
                        property var entry
                        text: entry.name
                        icon.source: entry.icon
                        icon.color: "transparent"
                        enabled: entry.enabled
                        onTriggered: ribbonFlick.useTool(entry)
                    }
                }
            }
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                // (a handler's parent is the Flickable's contentItem, so name the Flickable itself)
                const d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                ribbonFlick.scrollTo(ribbonFlick.contentX - d / 2, false)
            }
        }
    }
    // ‹ and ›: click pages through the row, press and hold glides
    component EdgeArrow: Rectangle {
        id: ea
        required property Flickable flick // the RibbonRow
        property int dir: 1
        color: Kirigami.Theme.backgroundColor
        width: Math.round(Kirigami.Units.gridUnit * 1.6)
        anchors { top: parent.top; bottom: parent.bottom }
        // a short fade on the side facing the tools
        Rectangle {
            width: Kirigami.Units.smallSpacing * 2
            anchors { top: parent.top; bottom: parent.bottom
                      right: ea.dir > 0 ? parent.left : undefined; left: ea.dir < 0 ? parent.right : undefined }
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.alpha(Kirigami.Theme.backgroundColor, ea.dir > 0 ? 0 : 1) }
                GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.backgroundColor, ea.dir > 0 ? 1 : 0) }
            }
        }
        QQC2.ToolButton {
            id: arrowBtn
            objectName: ea.dir > 0 ? "ribbonScrollRight" : "ribbonScrollLeft"
            anchors.fill: parent
            anchors.topMargin: Kirigami.Units.smallSpacing
            anchors.bottomMargin: Kirigami.Units.smallSpacing
            focusPolicy: Qt.NoFocus
            display: QQC2.AbstractButton.IconOnly
            icon.source: Icons.get(ea.dir > 0 ? "go-next" : "go-previous")
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            property bool held: false
            onPressed: { held = false; holdStart.restart() }
            onReleased: { holdStart.stop(); holdGlide.stop() }
            onCanceled: { holdStart.stop(); holdGlide.stop() }
            onClicked: if (!held) ea.flick.pageBy(ea.dir)
            Timer { id: holdStart; interval: 350; onTriggered: { arrowBtn.held = true; holdGlide.start() } }
            Timer {
                id: holdGlide
                interval: 16; repeat: true
                onTriggered: ea.flick.scrollTo(ea.flick.contentX + ea.dir * Kirigami.Units.gridUnit * 0.6, false)
            }
            QQC2.ToolTip.text: ea.dir > 0 ? i18n("More tools") : i18n("Back to the first tools")
            QQC2.ToolTip.visible: hovered && !held
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        }
    }
    // a ribbon button with a drop-down arrow (OneNote's "Styles ▾"); with a menu it opens under the button
    component DropBtn: QQC2.ToolButton {
        id: db
        // not `text`: the desktop style's background would paint it (and the icon) a second time under ours
        property string label
        property string tip: label
        Accessible.name: label
        property var menu: null
        property string iconName
        property bool showText: true
        focusPolicy: Qt.NoFocus
        Layout.preferredHeight: bar.compact ? bar.touchSize : -1
        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing
            Kirigami.Icon {
                source: Icons.get(db.iconName)
                Layout.preferredWidth: bar.btnIcon > 0 ? bar.btnIcon : Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Layout.preferredWidth
                isMask: false
                opacity: db.enabled ? 1 : 0.4
            }
            QQC2.Label {
                visible: db.showText && !bar.compact
                text: db.label
                opacity: db.enabled ? 1 : 0.5
            }
            Kirigami.Icon {
                source: Icons.get("arrow-down")
                Layout.preferredWidth: Kirigami.Units.iconSizes.small / 2 + 2
                Layout.preferredHeight: Layout.preferredWidth
                opacity: db.enabled ? 0.8 : 0.3
            }
        }
        onClicked: {
            if (!menu)
                return
            bar.captureBox()
            menu.popup(db, 0, db.height)
        }
        QQC2.ToolTip.text: tip
        QQC2.ToolTip.visible: hovered && tip.length > 0 && !(menu && menu.visible)
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    // the small arrow beside a button (Paste ▾, Bullets ▾): opens its menu
    component SplitArrow: QQC2.ToolButton {
        id: sa
        property string tip: text
        property var menu: null
        signal opening()
        focusPolicy: Qt.NoFocus
        display: QQC2.AbstractButton.IconOnly
        icon.source: Icons.get("arrow-down"); icon.color: "transparent"
        icon.width: Kirigami.Units.iconSizes.small / 2 + 2
        icon.height: Kirigami.Units.iconSizes.small / 2 + 2
        Layout.preferredWidth: Kirigami.Units.gridUnit * 0.9
        Layout.preferredHeight: bar.compact ? bar.touchSize : -1
        onClicked: {
            if (!menu)
                return
            bar.captureBox()
            opening()
            menu.popup(sa, 0, sa.height)
        }
        QQC2.ToolTip.text: tip
        QQC2.ToolTip.visible: hovered && tip.length > 0
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    component Sep: Kirigami.Separator {
        Layout.fillHeight: true
        Layout.topMargin: Kirigami.Units.smallSpacing
        Layout.bottomMargin: Kirigami.Units.smallSpacing
        Layout.leftMargin: Kirigami.Units.smallSpacing
        Layout.rightMargin: Kirigami.Units.smallSpacing
    }

    // ---- Full Page's floating Draw toolbar (OneNote-like): undo, Select, Lasso, the eraser and pens, close ----
    // It lives on the page (floatingHost, given by the canvas), so it stays while the ribbon is tucked away.
    property Item floatingHost: null
    property bool floatingShown: false
    signal floatingCloseRequested()
    function undoAny() { editing ? edit.undo() : inCell ? tbl.undoStep(false) : document.undo() }
    function redoAny() { editing ? edit.redo() : inCell ? tbl.undoStep(true) : document.redo() }
    Rectangle {
        id: floatingDraw
        objectName: "floatingDraw"
        parent: bar.floatingHost
        visible: bar.floatingShown && parent !== null && !!bar.document && bar.document.loaded && !(bar.canvas && bar.canvas.readOnly)
        z: 1
        y: Kirigami.Units.smallSpacing
        readonly property real room: parent ? parent.width - 2 * parent.reserved : 0
        width: Math.max(Kirigami.Units.gridUnit * 8, Math.min(drawRow.implicitWidth + 2 * padding, room))
        // centred on the page, but pushed left rather than under the corner buttons when the page is narrow
        x: parent ? Math.max(Kirigami.Units.smallSpacing, Math.min((parent.width - width) / 2, parent.width - parent.reserved - width)) : 0
        height: drawRow.implicitHeight + 2 * padding
        readonly property real padding: 4
        radius: Kirigami.Units.cornerRadius + 2
        Kirigami.Theme.inherit: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
        // a press on the bar's padding must not reach the page under it
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = false }
        Flickable {
            anchors { fill: parent; margins: floatingDraw.padding }
            clip: true
            contentWidth: drawRow.implicitWidth
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            RowLayout {
                id: drawRow
                height: parent.height
                spacing: 0
                Btn {
                    objectName: "floatUndo"
                    icon.source: Icons.get("edit-undo"); icon.color: "transparent"
                    text: i18n("Undo"); tip: i18n("Undo (Ctrl+Z)")
                    enabled: bar.editing ? bar.edit.canUndo : (bar.document && bar.document.canUndo)
                    onClicked: bar.undoAny()
                }
                QQC2.ToolButton {
                    id: undoMore
                    focusPolicy: Qt.NoFocus
                    implicitWidth: Kirigami.Units.iconSizes.small + 6
                    contentItem: Item {
                        implicitWidth: Kirigami.Units.iconSizes.small - 4
                        implicitHeight: implicitWidth
                        Kirigami.Icon { anchors.centerIn: parent; width: parent.implicitWidth; height: width; source: Icons.get("arrow-down") }
                    }
                    onClicked: undoMenu.popup(undoMore, 0, undoMore.height)
                    QQC2.ToolTip.text: i18n("Redo")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    QQC2.Menu {
                        id: undoMenu
                        QQC2.MenuItem {
                            text: i18n("Redo")
                            icon.source: Icons.get("edit-redo"); icon.color: "transparent"
                            enabled: bar.editing ? bar.edit.canRedo : (bar.document && bar.document.canRedo)
                            onTriggered: bar.redoAny()
                        }
                    }
                }
                Sep {}
                ToolChoice {
                    key: "none"
                    objectName: "floatSelect"
                    display: QQC2.AbstractButton.IconOnly
                    icon.source: Icons.get("edit-select-text"); icon.color: "transparent"
                    text: i18n("Select or Type"); tip: i18n("Select objects or type text (Esc)")
                }
                ToolChoice {
                    key: "lasso"
                    display: QQC2.AbstractButton.IconOnly
                    icon.source: Icons.get("edit-select-lasso"); icon.color: "transparent"
                    text: i18n("Lasso"); tip: i18n("Lasso select (Ctrl+Alt+S)")
                }
                Item { implicitWidth: Kirigami.Units.smallSpacing }
                EraserButton { objectName: "floatEraser" }
                Repeater {
                    model: bar.pens
                    PenButton {}
                }
                Item { implicitWidth: Kirigami.Units.smallSpacing }
                Btn {
                    objectName: "floatClose"
                    icon.source: Icons.get("dialog-close"); icon.color: "transparent"
                    text: i18n("Close"); tip: i18n("Close the Draw toolbar and go back to typing")
                    onClicked: { bar.toolPicked("none"); bar.floatingCloseRequested() }
                }
            }
        }
    }

    // ---- Insert ▸ Symbol / Equation / Online Video, and Transcribe ----
    QQC2.Popup {
        id: symbolPopup
        parent: symbolButton
        y: symbolButton.height
        focus: false // the caret stays in the text box
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent
        contentItem: GridLayout {
            columns: 8
            columnSpacing: 0
            rowSpacing: 0
            Repeater {
                model: bar.symbols
                QQC2.ToolButton {
                    required property string modelData
                    focusPolicy: Qt.NoFocus
                    text: modelData
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.25
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 2
                    Layout.preferredHeight: Layout.preferredWidth
                    onClicked: bar.canvas.insertText(modelData)
                }
            }
        }
    }
    property var dialogBox: null
    function insertFromDialog(text) {
        if (dialogBox)
            dialogBox.editor.forceActiveFocus()
        canvas.insertText(text)
        dialogBox = null
    }
    // linear equation typing: x^2 → x², a_1 → a₁, sqrt → √, pi → π …
    function prettyEquation(s) {
        const sup = { "0": "⁰", "1": "¹", "2": "²", "3": "³", "4": "⁴", "5": "⁵", "6": "⁶", "7": "⁷", "8": "⁸", "9": "⁹",
                      "+": "⁺", "-": "⁻", "=": "⁼", "(": "⁽", ")": "⁾", "n": "ⁿ", "i": "ⁱ", "x": "ˣ", "k": "ᵏ" }
        const sub = { "0": "₀", "1": "₁", "2": "₂", "3": "₃", "4": "₄", "5": "₅", "6": "₆", "7": "₇", "8": "₈", "9": "₉",
                      "+": "₊", "-": "₋", "=": "₌", "(": "₍", ")": "₎", "a": "ₐ", "e": "ₑ", "i": "ᵢ", "k": "ₖ", "n": "ₙ", "x": "ₓ" }
        const words = [["sqrt", "√"], ["sum", "∑"], ["int", "∫"], ["inf", "∞"], ["pi", "π"], ["alpha", "α"], ["beta", "β"],
                       ["theta", "θ"], ["delta", "∆"], ["lambda", "λ"], ["sigma", "σ"], ["mu", "µ"], ["+-", "±"],
                       ["<=", "≤"], [">=", "≥"], ["!=", "≠"], ["*", "·"], ["->", "→"]]
        for (const [w, r] of words)
            s = s.split(w).join(r)
        const run = (map, mark) => s.replace(new RegExp("\\" + mark + "(\\{([^}]*)\\}|(\\S))", "g"), (m, a, braced, one) => {
            const t = braced !== undefined ? braced : one
            const out = t.split("").map(c => map[c])
            return out.every(c => c !== undefined) ? out.join("") : m
        })
        s = run(sup, "^")
        s = run(sub, "_")
        return s
    }
    Kirigami.PromptDialog {
        id: equationDialog
        parent: QQC2.Overlay.overlay
        title: i18n("Insert New Equation")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onOpened: { bar.dialogBox = bar.editing ? bar.box : bar.menuBox; eqField.text = ""; eqField.forceActiveFocus() }
        onAccepted: if (eqField.text.trim().length > 0) bar.insertFromDialog(bar.prettyEquation(eqField.text.trim()))
        ColumnLayout {
            QQC2.TextField {
                id: eqField
                objectName: "equationField"
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 22
                placeholderText: i18n("e.g. x^2 + y_1 = sqrt(a) * pi")
                onAccepted: equationDialog.accept()
            }
            QQC2.Label {
                Layout.fillWidth: true
                text: eqField.text.length > 0 ? bar.prettyEquation(eqField.text) : i18n("^ raises, _ lowers (use {} for more than one character); sqrt, pi, sum, int, <=, >=, != turn into symbols")
                wrapMode: Text.Wrap
                font.pointSize: eqField.text.length > 0 ? Kirigami.Theme.defaultFont.pointSize * 1.4 : Kirigami.Theme.smallFont.pointSize
                opacity: eqField.text.length > 0 ? 1 : 0.7
            }
        }
    }
    Kirigami.PromptDialog {
        id: onlineVideoDialog
        parent: QQC2.Overlay.overlay
        title: i18n("Online Video")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onOpened: { videoField.text = ""; videoField.forceActiveFocus() }
        onAccepted: if (videoField.text.trim().length > 0) bar.canvas.insertOnlineVideo(videoField.text.trim())
        QQC2.TextField {
            id: videoField
            objectName: "onlineVideoField"
            implicitWidth: Kirigami.Units.gridUnit * 24
            placeholderText: i18n("Video address, e.g. https://www.youtube.com/watch?v=…")
            onAccepted: onlineVideoDialog.accept()
        }
    }
    QQC2.Menu {
        id: transcribeMenu
        QQC2.MenuItem {
            text: i18n("Start Transcribing")
            icon.source: Icons.get("media-record-audio"); icon.color: "transparent"
            enabled: bar.canvas && bar.canvas.audioAvailable
            onTriggered: bar.canvas.transcribeLive()
        }
        QQC2.MenuItem {
            text: i18n("Upload Audio…")
            icon.source: Icons.get("document-open"); icon.color: "transparent"
            onTriggered: bar.canvas.transcribeFile()
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        // ---- tab row ----
        RowLayout {
            visible: !bar.compact
            Layout.fillWidth: true
            spacing: 0
            Repeater {
                model: bar.tabs
                QQC2.AbstractButton {
                    id: tabBtn
                    required property var modelData
                    required property int index
                    readonly property bool current: bar.tabIndex === index && !bar.collapsed
                    objectName: "ribbonTab_" + modelData.key
                    visible: bar.tabShown(modelData)
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: true
                    text: modelData.label
                    leftPadding: Kirigami.Units.largeSpacing
                    rightPadding: Kirigami.Units.largeSpacing
                    topPadding: Kirigami.Units.smallSpacing
                    bottomPadding: Kirigami.Units.smallSpacing + 3
                    contentItem: QQC2.Label {
                        text: tabBtn.text
                        font.weight: tabBtn.current ? Font.DemiBold : Font.Normal
                        color: tabBtn.modelData.contextual ? Kirigami.Theme.highlightColor
                             : tabBtn.current ? Kirigami.Theme.textColor : Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        horizontalAlignment: Text.AlignHCenter
                    }
                    background: Item {
                        Rectangle {
                            anchors.fill: parent
                            radius: Kirigami.Units.cornerRadius
                            color: tabBtn.hovered && !tabBtn.current ? Qt.alpha(Kirigami.Theme.hoverColor, 0.2) : "transparent"
                        }
                        Rectangle {
                            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
                            width: tabBtn.current ? parent.width - Kirigami.Units.largeSpacing * 2 : 0
                            height: 3
                            radius: 1.5
                            color: Kirigami.Theme.highlightColor
                            Behavior on width { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                        }
                    }
                    onClicked: bar.tabClicked(modelData.key)
                }
            }
            Item { Layout.fillWidth: true }
            Btn {
                icon.source: Icons.get("edit-undo"); icon.color: "transparent"
                text: i18n("Undo")
                tip: i18n("Undo (Ctrl+Z)")
                enabled: bar.editing ? bar.edit.canUndo : (bar.document && bar.document.canUndo)
                onClicked: bar.editing ? bar.edit.undo() : bar.inCell ? bar.tbl.undoStep(false) : bar.document.undo()
            }
            Btn {
                icon.source: Icons.get("edit-redo"); icon.color: "transparent"
                text: i18n("Redo")
                tip: Qt.platform.os === "windows" ? i18n("Redo (Ctrl+Y)") : i18n("Redo (Ctrl+Shift+Z)")
                enabled: bar.editing ? bar.edit.canRedo : (bar.document && bar.document.canRedo)
                onClicked: bar.editing ? bar.edit.redo() : bar.inCell ? bar.tbl.undoStep(true) : bar.document.redo()
            }
        }
        Kirigami.Separator { Layout.fillWidth: true; opacity: 0.5; visible: !bar.collapsed && !bar.compact }

        // ---- tool row ----
        // phone layout: one row at the bottom, [tab ▾] [tools, scrolling sideways] [undo redo]
        RowLayout {
            // Folded on desktop, the whole row goes, not just the tools inside it: the column only reliably drops
            // a hidden direct child, and a row of hidden children could keep its height (an empty band).
            visible: !bar.collapsed || bar.compact
            Layout.fillWidth: true
            spacing: 0
            QQC2.ToolButton {
                id: tabPicker
                objectName: "ribbonTabPicker"
                visible: bar.compact
                focusPolicy: Qt.NoFocus
                Layout.fillHeight: true
                text: bar.tabs[bar.tabIndex].label
                icon.source: Icons.get("arrow-up"); icon.color: "transparent"
                icon.width: Kirigami.Units.iconSizes.small; icon.height: Kirigami.Units.iconSizes.small
                display: QQC2.AbstractButton.TextBesideIcon
                LayoutMirroring.enabled: true // arrow after the name
                onClicked: tabMenu.open()
                QQC2.Menu {
                    id: tabMenu
                    y: -implicitHeight // opens upwards, over the page
                    Repeater {
                        model: bar.tabs
                        QQC2.MenuItem {
                            required property var modelData
                            visible: bar.tabShown(modelData)
                            height: visible ? implicitHeight : 0
                            text: modelData.label
                            checkable: true
                            autoExclusive: true // radio marks: one tab at a time
                            checked: bar.currentTab === modelData.key && !bar.collapsed
                            onTriggered: { bar.collapsed = false; bar.currentTab = modelData.key }
                        }
                    }
                    QQC2.MenuSeparator {}
                    QQC2.MenuItem {
                        text: bar.collapsed ? i18n("Show the Tools") : i18n("Hide the Tools")
                        onTriggered: bar.collapsed = !bar.collapsed
                    }
                }
            }
            Kirigami.Separator { visible: bar.compact; Layout.fillHeight: true; Layout.margins: Kirigami.Units.smallSpacing }
            Item { visible: bar.compact && bar.collapsed; Layout.fillWidth: true }
        StackLayout {
            id: ribbonStack
            visible: !bar.collapsed
            Layout.fillWidth: true
            Layout.preferredHeight: bar.compact ? bar.touchSize
                                                : Kirigami.Units.iconSizes.medium + Kirigami.Units.smallSpacing * 3
            currentIndex: bar.tabIndex

            // Home (OneNote's order): clipboard · font · character · paragraph · tags · styles · send, meeting, voice
            RibbonRow {
                Btn {
                    objectName: "ribbonPaste"
                    icon.source: Icons.get("edit-paste"); icon.color: "transparent"; text: i18n("Paste"); tip: i18n("Paste text or a picture (Ctrl+V)")
                    enabled: bar.pageOpen
                    onClicked: bar.editing ? bar.edit.paste() : bar.canvas.pasteImage()
                }
                SplitArrow {
                    objectName: "ribbonPasteMenu"
                    text: i18n("Paste Options"); enabled: bar.pageOpen
                    menu: QQC2.Menu {
                        QQC2.MenuItem {
                            text: i18n("Paste"); icon.source: Icons.get("edit-paste"); icon.color: "transparent"
                            onTriggered: bar.menuBox ? bar.withBox(b => b.editor.paste()) : bar.canvas.pasteImage()
                        }
                        QQC2.MenuItem {
                            objectName: "ribbonPastePlain"
                            text: i18n("Paste as Plain Text (Ctrl+Shift+V)"); icon.source: Icons.get("edit-paste-style"); icon.color: "transparent"
                            enabled: bar.menuBox !== null
                            onTriggered: bar.withBox(b => b.pastePlain())
                        }
                    }
                }
                Btn {
                    icon.source: Icons.get("edit-cut"); icon.color: "transparent"; text: i18n("Cut"); tip: i18n("Cut (Ctrl+X)")
                    enabled: bar.editing && bar.edit.selectedText.length > 0
                    onClicked: bar.edit.cut()
                }
                Btn {
                    icon.source: Icons.get("edit-copy"); icon.color: "transparent"; text: i18n("Copy"); tip: i18n("Copy (Ctrl+C)")
                    enabled: bar.editing && bar.edit.selectedText.length > 0
                    onClicked: bar.edit.copy()
                }
                Btn {
                    objectName: "ribbonFormatPainter"
                    icon.source: Icons.get("format-painter"); icon.color: "transparent"; text: i18n("Format Painter")
                    tip: i18n("Format Painter: copy the formatting here, then select the text to give it to")
                    enabled: bar.editing || bar.painter !== null
                    checkable: true
                    checked: bar.painter !== null
                    onClicked: bar.startPainter()
                }
                Sep {}
                FontButton {
                    id: fontCombo
                    objectName: "ribbonFont"
                    active: bar.editing || bar.titleEditing || bar.fontBoxBusy
                    family: bar.fontShown ? bar.fontShown.family : defaultFamily
                    defaultFamily: bar.fontShown ? bar.fontShown.defaultFamily
                                                 : bar.canvas && bar.canvas.app ? bar.canvas.app.noteFamily : Kirigami.Theme.defaultFont.family
                    showOther: bar.canvas && bar.canvas.app ? bar.canvas.app.appSettings.showOtherFonts : true
                    onPicked: (f) => bar.styleFont("family", f)
                    onDone: bar.backToText()
                }
                SizeButton {
                    id: sizeCombo
                    objectName: "ribbonFontSize"
                    active: bar.editing || bar.titleEditing || bar.fontBoxBusy
                    size: bar.fontShown ? bar.fontShown.size
                                        : bar.canvas && bar.canvas.app ? bar.canvas.app.noteSize : Kirigami.Theme.defaultFont.pointSize
                    // the size the text has anyway (body or heading) is cleared rather than stored
                    onPicked: (s) => bar.styleFont("size", bar.fontShown && Math.abs(s - bar.fontShown.defaultSize) < 0.01 ? 0 : s)
                    onDone: bar.backToText()
                }
                FmtButton {
                    icon.source: Icons.get("format-text-bold"); icon.color: "transparent"; text: i18n("Bold"); tip: i18n("Bold (Ctrl+B)")
                    checkable: true; checked: bar.selFont ? bar.selFont.bold : false
                    onClicked: bar.box.toggleFont("bold")
                }
                FmtButton {
                    icon.source: Icons.get("format-text-italic"); icon.color: "transparent"; text: i18n("Italic"); tip: i18n("Italic (Ctrl+I)")
                    checkable: true; checked: bar.selFont ? bar.selFont.italic : false
                    onClicked: bar.box.toggleFont("italic")
                }
                FmtButton {
                    icon.source: Icons.get("format-text-underline"); icon.color: "transparent"; text: i18n("Underline"); tip: i18n("Underline (Ctrl+U)")
                    checkable: true; checked: bar.selFont ? bar.selFont.underline : false
                    onClicked: bar.box.toggleFont("underline")
                }
                FmtButton {
                    icon.source: Icons.get("format-text-strikethrough"); icon.color: "transparent"; text: i18n("Strikethrough"); tip: i18n("Strikethrough (Ctrl+Shift+X)")
                    checkable: true; checked: bar.selFont ? bar.selFont.strikeout : false
                    onClicked: bar.box.toggleFont("strikeout")
                }
                ColorSplitButton {
                    objectName: "ribbonFontColor"
                    iconName: "format-text-color"
                    text: i18n("Font Colour")
                    tip: i18n("Colour the text (arrow: pick a colour)")
                    noneLabel: i18nc("font colour", "Automatic")
                    noneIcon: "format-text-color"
                    colors: bar.fontColors
                    current: styleSettings.fontColor
                    active: bar.editing
                    onPicked: (c) => {
                        if (c)
                            styleSettings.fontColor = c
                        bar.styleText("color", c && bar.selFont && bar.selFont.color === c ? "" : c)
                    }
                }
                ColorSplitButton {
                    objectName: "ribbonHighlight"
                    iconName: "format-fill-color"
                    text: i18n("Highlight")
                    tip: i18n("Highlight the text (arrow: pick a colour)")
                    noneLabel: i18n("No Highlight")
                    colors: bar.highlightColors
                    current: styleSettings.highlight
                    active: bar.editing
                    onPicked: (c) => {
                        if (c)
                            styleSettings.highlight = c
                        // the button toggles: applying the same highlight again removes it
                        bar.styleText("highlight", c && bar.selFont && bar.selFont.highlight === c ? "" : c)
                    }
                }
                FmtButton {
                    objectName: "ribbonScript"
                    readonly property bool sup: styleSettings.script === "super"
                    icon.source: Icons.get(sup ? "format-text-superscript" : "format-text-subscript"); icon.color: "transparent"
                    text: sup ? i18n("Superscript") : i18n("Subscript")
                    tip: sup ? i18n("Superscript (arrow: subscript)") : i18n("Subscript (arrow: superscript)")
                    checkable: true; checked: bar.selFont ? bar.selFont.valign === styleSettings.script : false
                    onClicked: bar.toggleScript(styleSettings.script)
                }
                SplitArrow {
                    text: i18n("Subscript or Superscript")
                    enabled: bar.editing || (menu && menu.visible)
                    menu: QQC2.Menu {
                        QQC2.MenuItem {
                            text: i18n("Subscript"); icon.source: Icons.get("format-text-subscript"); icon.color: "transparent"
                            onTriggered: { styleSettings.script = "sub"; bar.withBox(b => bar.toggleScript("sub", b)) }
                        }
                        QQC2.MenuItem {
                            text: i18n("Superscript"); icon.source: Icons.get("format-text-superscript"); icon.color: "transparent"
                            onTriggered: { styleSettings.script = "super"; bar.withBox(b => bar.toggleScript("super", b)) }
                        }
                    }
                }
                FmtButton {
                    objectName: "ribbonClearFormatting"
                    icon.source: Icons.get("format-clear"); icon.color: "transparent"; text: i18n("Clear All Formatting")
                    tip: i18n("Clear All Formatting: back to plain, normal text")
                    onClicked: bar.box.clearFormatting()
                }
                Sep {}
                FmtButton {
                    icon.source: Icons.get("format-list-unordered"); icon.color: "transparent"; text: i18n("Bullets"); tip: i18n("Bulleted list (Ctrl+.)")
                    checkable: true; checked: bar.listKind === TextFormatter.Bullets
                    onClicked: bar.box.toggleList(TextFormatter.Bullets)
                }
                SplitArrow {
                    text: i18n("Bullet Library")
                    enabled: bar.editing || (menu && menu.visible)
                    menu: QQC2.Menu {
                        QQC2.MenuItem { text: i18n("Bulleted List"); onTriggered: bar.withBox(b => { if (bar.listKindOf(b) !== TextFormatter.Bullets) b.toggleList(TextFormatter.Bullets) }) }
                        QQC2.MenuItem { text: i18n("To-Do List"); onTriggered: bar.withBox(b => { if (bar.listKindOf(b) !== TextFormatter.Checklist) b.toggleList(TextFormatter.Checklist) }) }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem { text: i18n("Indent One Level (Tab)"); onTriggered: bar.withBox(b => b.changeIndent(1)) }
                        QQC2.MenuItem { text: i18n("Outdent One Level (Shift+Tab)"); onTriggered: bar.withBox(b => b.changeIndent(-1)) }
                        QQC2.MenuItem { text: i18n("No List"); onTriggered: bar.withBox(b => { const k = bar.listKindOf(b); if (k !== TextFormatter.NoList) b.toggleList(k) }) }
                    }
                }
                FmtButton {
                    icon.source: Icons.get("format-list-ordered"); icon.color: "transparent"; text: i18n("Numbering"); tip: i18n("Numbered list (Ctrl+/)")
                    checkable: true; checked: bar.listKind === TextFormatter.Numbers
                    onClicked: bar.box.toggleList(TextFormatter.Numbers)
                }
                SplitArrow {
                    text: i18n("Numbering Library")
                    enabled: bar.editing || (menu && menu.visible)
                    menu: QQC2.Menu {
                        QQC2.MenuItem { text: i18n("Numbered List"); onTriggered: bar.withBox(b => { if (bar.listKindOf(b) !== TextFormatter.Numbers) b.toggleList(TextFormatter.Numbers) }) }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem { text: i18n("Indent One Level (Tab)"); onTriggered: bar.withBox(b => b.changeIndent(1)) }
                        QQC2.MenuItem { text: i18n("Outdent One Level (Shift+Tab)"); onTriggered: bar.withBox(b => b.changeIndent(-1)) }
                        QQC2.MenuItem { text: i18n("No List"); onTriggered: bar.withBox(b => { const k = bar.listKindOf(b); if (k !== TextFormatter.NoList) b.toggleList(k) }) }
                    }
                }
                FmtButton {
                    objectName: "ribbonOutdent"
                    icon.source: Icons.get("format-indent-less"); icon.color: "transparent"; text: i18n("Decrease Indent"); tip: i18n("Decrease Indent Position (Shift+Tab in a list)")
                    onClicked: bar.box.changeIndent(-1)
                }
                FmtButton {
                    objectName: "ribbonIndent"
                    icon.source: Icons.get("format-indent-more"); icon.color: "transparent"; text: i18n("Increase Indent"); tip: i18n("Increase Indent Position (Tab in a list)")
                    onClicked: bar.box.changeIndent(1)
                }
                Repeater {
                    model: [
                        { key: "left", icon: "format-justify-left", label: i18n("Align Left"), tip: i18n("Align left (Ctrl+L)") },
                        { key: "center", icon: "format-justify-center", label: i18n("Centre"), tip: i18n("Centre the paragraph") },
                        { key: "right", icon: "format-justify-right", label: i18n("Align Right"), tip: i18n("Align right (Ctrl+R)") }
                    ]
                    FmtButton {
                        required property var modelData
                        icon.source: Icons.get(modelData.icon); icon.color: "transparent"; text: modelData.label; tip: modelData.tip
                        checkable: true
                        checked: bar.selFont ? bar.selFont.align === modelData.key : false
                        onClicked: bar.box.setAlign(modelData.key)
                    }
                }
                DropBtn {
                    objectName: "ribbonLineSpacing"
                    iconName: "format-line-spacing"; showText: false
                    label: i18n("Paragraph Line Spacing"); tip: i18n("Paragraph line spacing")
                    enabled: bar.editing || (menu && menu.visible)
                    menu: QQC2.Menu {
                        Repeater {
                            model: [1.0, 1.15, 1.5, 2.0, 2.5, 3.0]
                            QQC2.MenuItem {
                                required property real modelData
                                text: modelData.toLocaleString(Qt.locale(), "f", modelData === 1.15 ? 2 : 1)
                                checkable: true
                                checked: bar.menuSpacing === modelData
                                onTriggered: bar.withBox(b => b.setLineSpacing(modelData))
                            }
                        }
                    }
                }
                Sep {}
                // OneNote's "To Do Tag": the button makes (and ticks) a to-do; the arrow has every tag
                Btn {
                    id: tagButton
                    objectName: "ribbonToDoTag"
                    icon.source: Icons.get("checkbox"); icon.color: "transparent"; text: i18n("To Do Tag"); tip: i18n("To Do Tag (Ctrl+1; press again to tick it)")
                    enabled: bar.editing
                    checkable: true
                    checked: bar.listKind === TextFormatter.Checklist
                    onClicked: bar.box.checklistKey()
                }
                SplitArrow {
                    id: tagArrow
                    objectName: "ribbonTagMenu"
                    text: i18n("Tags"); tip: i18n("Tag the line (Ctrl+2 … Ctrl+9)")
                    enabled: bar.editing || tagMenu.visible
                    menu: tagMenu
                    onOpening: tagMenu.tags = bar.paraTags
                }
                QQC2.Menu {
                    id: tagMenu
                    property var tags: []
                    implicitWidth: Kirigami.Units.gridUnit * 17
                    QQC2.MenuItem {
                        text: "☐   " + i18n("To Do") + "   (Ctrl+1)"
                        checkable: true
                        checked: bar.menuBox !== null && bar.listKindOf(bar.menuBox) === TextFormatter.Checklist
                        onTriggered: bar.withBox(b => b.checklistKey())
                    }
                    Repeater {
                        model: bar.app ? bar.app.tagDefinitions : []
                        QQC2.MenuItem {
                            required property var modelData
                            required property int index
                            text: modelData.emoji + "   " + (modelData.label || modelData.emoji) + (index < 8 ? "   (Ctrl+" + (index + 2) + ")" : "")
                            checkable: true
                            checked: tagMenu.tags.indexOf(modelData.emoji) >= 0
                            onTriggered: bar.withBox(b => b.toggleTag(modelData.emoji))
                        }
                    }
                    QQC2.MenuSeparator {}
                    QQC2.MenuItem {
                        text: i18n("Remove Tags")
                        icon.source: Icons.get("edit-clear"); icon.color: "transparent"
                        enabled: tagMenu.tags.length > 0
                        onTriggered: bar.withBox(b => b.clearTags())
                    }
                    QQC2.MenuItem {
                        text: i18n("Customize Tags…")
                        icon.source: Icons.get("configure"); icon.color: "transparent"
                        onTriggered: bar.app.customizeTags()
                    }
                }
                Btn {
                    objectName: "ribbonFindTags"
                    icon.source: Icons.get("tag-folder"); icon.color: "transparent"; text: i18n("Find Tags"); tip: i18n("Find Tags: every tagged line, in one list (Ctrl+Shift+T)")
                    checkable: true
                    checked: bar.app ? bar.app.tagsOpen : false
                    onClicked: bar.app.toggleTags()
                }
                Sep {}
                DropBtn {
                    objectName: "ribbonStyles"
                    iconName: "format-styles"
                    label: i18n("Styles"); tip: i18n("Paragraph styles: headings, normal text (Ctrl+Alt+0 … 3)")
                    enabled: bar.editing || (menu && menu.visible)
                    menu: QQC2.Menu {
                        Repeater {
                            model: [
                                { level: 1, label: i18n("Heading 1"), key: "Ctrl+Alt+1", size: 2.0 },
                                { level: 2, label: i18n("Heading 2"), key: "Ctrl+Alt+2", size: 1.5 },
                                { level: 3, label: i18n("Heading 3"), key: "Ctrl+Alt+3", size: 1.2 },
                                { level: 4, label: i18n("Heading 4"), key: "", size: 1.0 },
                                { level: 5, label: i18n("Heading 5"), key: "", size: 0.9 },
                                { level: 6, label: i18n("Heading 6"), key: "", size: 0.8 },
                                { level: 0, label: i18n("Normal"), key: "Ctrl+Alt+0", size: 1.0 }
                            ]
                            QQC2.MenuItem {
                                required property var modelData
                                objectName: "style-h" + modelData.level
                                text: modelData.label + (modelData.key ? "   (" + modelData.key + ")" : "")
                                font.weight: modelData.level > 0 ? Font.DemiBold : Font.Normal
                                font.pointSize: Kirigami.Theme.defaultFont.pointSize * Math.min(1.5, modelData.size)
                                checkable: true
                                checked: bar.menuHeading === modelData.level
                                onTriggered: bar.withBox(b => b.setHeading(modelData.level))
                            }
                        }
                    }
                }
                Sep {}
                Btn {
                    objectName: "ribbonSendPage"
                    icon.source: Icons.get("mail-send"); icon.color: "transparent"; text: i18n("Send Page")
                    tip: i18n("Send Page: e-mail this page's text with your mail app")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.sendPage()
                }
                Btn {
                    objectName: "ribbonMeetingDetails"
                    icon.source: Icons.get("meeting-details"); icon.color: "transparent"; text: i18n("Meeting Details")
                    tip: i18n("Meeting Details: add a block for the meeting's date, time, place, people and agenda")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertMeetingDetails()
                }
                Btn {
                    objectName: "ribbonDictate"
                    icon.source: Icons.get("dictate"); icon.color: "transparent"; text: i18n("Dictate")
                    tip: bar.canvas && bar.canvas.dictationAvailable ? i18n("Dictate: speak and the words are typed where the caret is (press again to stop)")
                                                                     : i18n("Dictate needs a dictation tool (voxtype) installed")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen && bar.canvas.dictationAvailable
                    checkable: true
                    checked: bar.canvas && bar.canvas.dictating
                    onClicked: bar.canvas.dictate()
                }
                DropBtn {
                    objectName: "ribbonTranscribe"
                    iconName: "transcribe"
                    label: i18n("Transcribe"); tip: i18n("Transcribe: turn a recording into text on the page")
                    enabled: bar.pageOpen && bar.canvas.transcribeAvailable
                    menu: transcribeMenu
                }
            }

            // Insert
            RibbonRow {
                DropBtn {
                    id: tableButton
                    objectName: "ribbonTable"
                    iconName: "insert-table"
                    label: i18n("Table"); tip: i18n("Insert table… (Tab moves between cells)")
                    enabled: bar.pageOpen
                    onClicked: bar.insertTableRequested(tableButton)
                }
                Sep {}
                Btn {
                    objectName: "ribbonInsertSpace"
                    icon.source: Icons.get("insert-space"); icon.color: "transparent"; text: i18n("Insert Space")
                    tip: i18n("Insert Space: drag down on the page to make room, up to take it away")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    checkable: true; checked: bar.tool === "space"
                    onClicked: bar.toolPicked(bar.tool === "space" ? "none" : "space")
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("mail-attachment"); icon.color: "transparent"; text: i18n("File Attachment"); tip: i18n("Attach a file: a copy is kept in the notebook, Ctrl+click it to open")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.insertFileRequested()
                }
                Btn {
                    objectName: "ribbonPrintout"
                    icon.source: Icons.get("document-print-preview"); icon.color: "transparent"; text: i18n("File Printout")
                    tip: bar.document && bar.document.printoutAvailable()
                         ? i18n("Put a PDF's pages on the page as pictures you can write and draw on; its text is searchable (or drop a PDF on the page)")
                         : i18n("This build of Dormer can't read PDFs")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen && bar.document.printoutAvailable()
                    onClicked: bar.insertPrintoutRequested()
                }
                Sep {}
                Btn {
                    objectName: "ribbonScreenClipping"
                    icon.source: Icons.get("screen-clipping"); icon.color: "transparent"; text: i18n("Screen Clipping")
                    tip: Platform.screenClipAvailable() ? i18n("Screen Clipping: drag over part of the screen to put a picture of it on the page")
                                                        : i18n("Screen Clipping needs Spectacle (KDE's screenshot tool)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen && Platform.screenClipAvailable()
                    onClicked: bar.canvas.screenClip()
                }
                DropBtn {
                    objectName: "ribbonPictures"
                    iconName: "insert-image"
                    label: i18n("Pictures"); tip: i18n("Insert pictures (or paste with Ctrl+V, or drop files on the page)")
                    enabled: bar.pageOpen
                    menu: QQC2.Menu {
                        QQC2.MenuItem { text: i18n("From File…"); icon.source: Icons.get("document-open"); icon.color: "transparent"; onTriggered: bar.insertImageRequested() }
                        QQC2.MenuItem { text: i18n("From the Clipboard"); icon.source: Icons.get("edit-paste"); icon.color: "transparent"; enabled: bar.document && bar.document.clipboardHasImage(); onTriggered: bar.canvas.pasteImage() }
                        QQC2.MenuItem { text: i18n("Screen Clipping"); icon.source: Icons.get("screen-clipping"); icon.color: "transparent"; enabled: Platform.screenClipAvailable(); onTriggered: bar.canvas.screenClip() }
                    }
                }
                Sep {}
                DropBtn {
                    objectName: "ribbonTemplate"
                    iconName: "page-templates"
                    label: i18n("Page Templates"); tip: i18n("New pages from templates, and daily notes")
                    menu: QQC2.Menu {
                        QQC2.MenuItem { text: i18n("Page Templates…   (Ctrl+Alt+N)"); icon.source: Icons.get("document-new-from-template"); icon.color: "transparent"; onTriggered: bar.app.newPageFromTemplate(false) }
                        QQC2.MenuItem { text: i18n("Save Current Page as a Template…"); icon.source: Icons.get("document-save-as-template"); icon.color: "transparent"; enabled: bar.pageOpen; onTriggered: bar.app.askSaveTemplate(bar.app.currentPath) }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem { objectName: "ribbonDaily"; text: i18n("Today's Daily Note   (Ctrl+Shift+D)"); icon.source: Icons.get("view-calendar-day"); icon.color: "transparent"; onTriggered: bar.app.openDaily("") }
                        QQC2.MenuItem { objectName: "ribbonDailyCalendar"; text: i18n("Daily Note for Another Day…"); icon.source: Icons.get("view-calendar"); icon.color: "transparent"; onTriggered: bar.app.showDailyCalendar(templatesAnchor) }
                    }
                    Item { id: templatesAnchor; anchors.fill: parent }
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("insert-link"); icon.color: "transparent"; text: i18n("Link"); tip: i18n("Link (Ctrl+K)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.editing
                    onClicked: bar.box.page.askLink(bar.box)
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("view-calendar-day"); icon.color: "transparent"; text: i18n("Date"); tip: i18n("Insert today's date (Alt+Shift+D)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertText(new Date().toLocaleDateString(Qt.locale(), Locale.LongFormat))
                }
                Btn {
                    icon.source: Icons.get("clock"); icon.color: "transparent"; text: i18n("Time"); tip: i18n("Insert the current time (Alt+Shift+T)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertText(new Date().toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
                }
                Btn {
                    icon.source: Icons.get("view-calendar-time-spent"); icon.color: "transparent"; text: i18n("Date && Time"); tip: i18n("Insert the date and time (Alt+Shift+F)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertText(new Date().toLocaleString(Qt.locale(), Locale.ShortFormat))
                }
                Sep {}
                DropBtn {
                    id: symbolButton
                    objectName: "ribbonSymbol"
                    iconName: "insert-symbol"
                    label: i18n("Symbol"); tip: i18n("Insert a symbol")
                    enabled: bar.pageOpen
                    onClicked: symbolPopup.open()
                }
                DropBtn {
                    objectName: "ribbonEquation"
                    iconName: "insert-equation"
                    label: i18n("Equation"); tip: i18n("Insert a common equation, or type one with ^ and _ for powers and indexes")
                    enabled: bar.pageOpen
                    menu: QQC2.Menu {
                        Repeater {
                            model: bar.equations
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label + "\n" + modelData.eq
                                onTriggered: bar.canvas.insertText(modelData.eq)
                            }
                        }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem {
                            text: i18n("Insert New Equation…")
                            icon.source: Icons.get("insert-equation"); icon.color: "transparent"
                            onTriggered: equationDialog.open()
                        }
                    }
                }
                Sep {}
                DropBtn {
                    iconName: "transcribe"
                    label: i18n("Transcribe"); tip: i18n("Transcribe: turn a recording into text on the page")
                    enabled: bar.pageOpen && bar.canvas.transcribeAvailable
                    menu: transcribeMenu
                }
                Btn {
                    objectName: "ribbonRecordAudio"
                    icon.source: Icons.get("media-record-audio"); icon.color: "transparent"; text: i18n("Record Audio")
                    tip: bar.canvas && bar.canvas.audioAvailable ? i18n("Record Audio: the recording is attached to the page") : i18n("No microphone, or this build can't record")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen && bar.canvas.audioAvailable
                    onClicked: bar.canvas.startRecording("audio")
                }
                Btn {
                    objectName: "ribbonRecordVideo"
                    icon.source: Icons.get("media-record-video"); icon.color: "transparent"; text: i18n("Record Video")
                    tip: bar.canvas && bar.canvas.videoAvailable ? i18n("Record Video from the camera: the recording is attached to the page") : i18n("No camera, or this build can't record")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen && bar.canvas.videoAvailable
                    onClicked: bar.canvas.startRecording("video")
                }
                Btn {
                    objectName: "ribbonOnlineVideo"
                    icon.source: Icons.get("online-video"); icon.color: "transparent"; text: i18n("Online Video")
                    tip: i18n("Online Video: put a link to a video (YouTube, Vimeo…) on the page")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: onlineVideoDialog.open()
                }
            }

            // Draw (OneNote's order): undo · select, lasso · eraser and pens · + · hand, ruler, space · background, shapes · ink conversions · replay · full page
            RibbonRow {
                Btn {
                    icon.source: Icons.get("edit-undo"); icon.color: "transparent"; text: i18n("Undo"); tip: i18n("Undo (Ctrl+Z)")
                    enabled: bar.editing ? bar.edit.canUndo : (bar.document && bar.document.canUndo)
                    onClicked: bar.undoAny()
                }
                SplitArrow {
                    text: i18n("Redo")
                    menu: QQC2.Menu {
                        QQC2.MenuItem {
                            text: Qt.platform.os === "windows" ? i18n("Redo (Ctrl+Y)") : i18n("Redo (Ctrl+Shift+Z)")
                            icon.source: Icons.get("edit-redo"); icon.color: "transparent"
                            enabled: bar.document && bar.document.canRedo
                            onTriggered: bar.redoAny()
                        }
                    }
                }
                Sep {}
                ToolChoice {
                    key: "none"
                    objectName: "ribbonSelectType"
                    display: QQC2.AbstractButton.IconOnly
                    icon.source: Icons.get("edit-select-text"); icon.color: "transparent"
                    text: i18n("Select Objects or Type Text")
                    tip: i18n("Select Objects or Type Text (Esc): click to type, drag on the page to select ink and boxes, drag ink to move it")
                }
                ToolChoice {
                    key: "lasso"
                    display: QQC2.AbstractButton.IconOnly
                    icon.source: Icons.get("edit-select-lasso"); icon.color: "transparent"
                    text: i18n("Lasso Select")
                    tip: i18n("Lasso Select (Ctrl+Alt+S): draw around ink, text or pictures (or click one), then drag, resize from the corner, or click a pen to restyle the ink")
                }
                Sep {}
                EraserButton {}
                Repeater {
                    model: bar.pens
                    PenButton {}
                }
                Btn {
                    id: addPenButton
                    objectName: "ribbonAddPen"
                    icon.source: Icons.get("list-add"); icon.color: "transparent"; text: i18n("Add Pen"); tip: i18n("Add a pen, pencil, fountain pen, brush pen, highlighter or laser pointer to the ribbon")
                    onClicked: addPenMenu.popup(addPenButton, 0, addPenButton.height)
                    QQC2.Menu {
                        id: addPenMenu
                        Repeater {
                            model: bar.canvas ? bar.canvas.penKinds : []
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label
                                onTriggered: bar.penAddRequested(modelData.key, addPenButton)
                            }
                        }
                        QQC2.MenuSeparator {}
                        QQC2.Menu {
                            title: i18n("Pen Icons")
                            Repeater {
                                model: bar.penLooks
                                QQC2.MenuItem {
                                    required property var modelData
                                    text: modelData.label
                                    checkable: true
                                    checked: bar.penLook === modelData.key
                                    onTriggered: bar.app.setPenLook(modelData.key)
                                }
                            }
                        }
                    }
                }
                SplitArrow {
                    text: i18n("Add Pen")
                    menu: addPenMenu
                }
                Sep {}
                ToolChoice {
                    key: "pan"
                    objectName: "ribbonPan"
                    display: QQC2.AbstractButton.IconOnly
                    icon.source: Icons.get("tool-pan"); icon.color: "transparent"
                    text: i18n("Panning Hand"); tip: i18n("Panning Hand: drag the page in any direction you want")
                }
                Btn {
                    objectName: "ribbonRuler"
                    icon.source: Icons.get("ruler"); icon.color: "transparent"; text: i18n("Ruler")
                    tip: i18n("Ruler: not built yet (a ruler on the page to draw straight lines along)")
                    enabled: false
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("insert-space"); icon.color: "transparent"; text: i18n("Insert Space")
                    tip: i18n("Insert Space: drag down on the page to make room, up to take it away")
                    enabled: bar.pageOpen
                    checkable: true; checked: bar.tool === "space"
                    onClicked: bar.toolPicked(bar.tool === "space" ? "none" : "space")
                }
                DropBtn {
                    id: fmtBgButton
                    objectName: "ribbonFormatBackground"
                    iconName: "format-background"
                    label: i18n("Format Background"); tip: i18n("Page background: rule lines, page colour")
                    enabled: bar.pageOpen
                    onClicked: bar.pageMenuRequested(fmtBgButton)
                }
                Sep {}
                DropBtn {
                    id: shapesButton
                    objectName: "ribbonShapes"
                    readonly property var current: bar.canvas ? bar.canvas.shapes.find(s => s.key === bar.canvas.shape) || null : null
                    iconName: current ? current.icon : "draw-shapes"; showText: false
                    label: current ? current.label : i18n("Shapes")
                    tip: i18n("Shapes: lines, arrows, rectangles, ellipses… drawn with the pen in hand (Shift keeps them square, lines at 15° steps)")
                    checkable: true
                    checked: current !== null
                    onClicked: checked = Qt.binding(() => shapesButton.current !== null)
                    menu: QQC2.Menu {
                        id: shapesMenu
                        Repeater {
                            model: bar.canvas ? bar.canvas.shapes : []
                            QQC2.MenuItem {
                                required property var modelData
                                objectName: "shape-" + modelData.key
                                text: modelData.label
                                icon.source: Icons.get(modelData.icon); icon.color: "transparent"
                                checkable: true
                                checked: bar.canvas.shape === modelData.key
                                onTriggered: bar.canvas.pickShape(modelData.key)
                            }
                        }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem {
                            text: i18n("Keep Drawing Shapes")
                            checkable: true
                            checked: bar.canvas && bar.canvas.keepShape
                            onTriggered: bar.canvas.setKeepShape(checked)
                        }
                        QQC2.MenuItem {
                            text: i18n("Straighten Lines When Held")
                            checkable: true
                            checked: bar.canvas && bar.canvas.holdToStraighten
                            onTriggered: bar.canvas.setHoldToStraighten(checked)
                        }
                    }
                }
                Sep {}
                Btn {
                    objectName: "ribbonInkToShape"
                    icon.source: Icons.get("ink-to-shape"); icon.color: "transparent"; text: i18n("Ink to Shape")
                    tip: i18n("Ink to Shape: rectangles, circles, triangles and lines you draw become neat shapes")
                    checkable: true
                    checked: bar.canvas && bar.canvas.inkToShape
                    onClicked: bar.canvas.setInkToShape(!bar.canvas.inkToShape)
                }
                Btn {
                    objectName: "ribbonInkToText"
                    icon.source: Icons.get("ink-to-text"); icon.color: "transparent"; text: i18n("Ink to Text")
                    tip: i18n("Ink to Text: not built yet (needs handwriting recognition)")
                    enabled: false
                }
                Btn {
                    objectName: "ribbonInkToMath"
                    icon.source: Icons.get("ink-to-math"); icon.color: "transparent"; text: i18n("Ink to Math")
                    tip: i18n("Ink to Math: not built yet (needs handwriting recognition)")
                    enabled: false
                }
                Sep {}
                Btn {
                    objectName: "ribbonInkReplay"
                    icon.source: Icons.get("ink-replay"); icon.color: "transparent"; text: i18n("Ink Replay")
                    tip: i18n("Ink Replay: watch the page's ink being drawn again, stroke by stroke (click again or Esc to stop)")
                    enabled: bar.pageOpen && bar.document.strokeCount() > 0 || (bar.canvas && bar.canvas.replaying)
                    checkable: true
                    checked: bar.canvas && bar.canvas.replaying
                    onClicked: bar.canvas.toggleReplay()
                }
                Sep {}
                Btn {
                    objectName: "ribbonDrawFullPage"
                    icon.source: Icons.get("view-fullscreen"); icon.color: "transparent"; text: i18n("Full Page View")
                    tip: i18n("Full Page View (F11)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.focusMode : false
                    onClicked: bar.app.focusMode = !bar.app.focusMode
                }
                Sep {}
                DropBtn {
                    objectName: "ribbonPenMode"
                    iconName: "pen-mode"; showText: false
                    label: i18n("Pen Mode"); tip: i18n("Pen Mode: what a pen or finger does on the page")
                    menu: QQC2.Menu {
                        QQC2.MenuItem {
                            text: i18n("Fingers Draw Too")
                            checkable: true
                            checked: !bar.canvas || !bar.canvas.touchPansOnly
                            onTriggered: bar.canvas.setTouchPansOnly(false)
                        }
                        QQC2.MenuItem {
                            text: i18n("Only the Pen Draws (Fingers Scroll)")
                            checkable: true
                            checked: bar.canvas && bar.canvas.touchPansOnly
                            onTriggered: bar.canvas.setTouchPansOnly(true)
                        }
                    }
                }
                Sep { visible: bar.selTools }
                Btn {
                    visible: bar.selTools
                    enabled: bar.inkSel
                    icon.source: Icons.get("edit-cut"); icon.color: "transparent"; text: i18n("Cut Selection"); tip: i18n("Cut what the lasso selected (Ctrl+X)")
                    onClicked: bar.canvas.inkLayer.cutSelection()
                }
                Btn {
                    visible: bar.selTools
                    enabled: bar.inkSel
                    icon.source: Icons.get("edit-copy"); icon.color: "transparent"; text: i18n("Copy Selection"); tip: i18n("Copy what the lasso selected (Ctrl+C)")
                    onClicked: bar.canvas.inkLayer.copySelection()
                }
                Btn {
                    visible: bar.selTools
                    enabled: bar.inkSel
                    icon.source: Icons.get("edit-duplicate"); icon.color: "transparent"; text: i18n("Duplicate Selection"); tip: i18n("Duplicate what the lasso selected (Ctrl+D)")
                    onClicked: bar.canvas.inkLayer.duplicateSelection()
                }
                Btn {
                    visible: bar.selTools
                    enabled: bar.inkSel
                    icon.source: Icons.get("object-rotate-left"); icon.color: "transparent"; text: i18n("Rotate Left"); tip: i18n("Turn the selection 90° to the left (drag the round handle to turn freely, Shift snaps to 15°)")
                    onClicked: bar.canvas.inkLayer.rotateSelection(-90)
                }
                Btn {
                    visible: bar.selTools
                    enabled: bar.inkSel
                    icon.source: Icons.get("object-rotate-right"); icon.color: "transparent"; text: i18n("Rotate Right"); tip: i18n("Turn the selection 90° to the right")
                    onClicked: bar.canvas.inkLayer.rotateSelection(90)
                }
                Btn {
                    visible: bar.selTools
                    enabled: bar.inkSel
                    icon.source: Icons.get("edit-delete"); icon.color: "transparent"; text: i18n("Delete Selection"); tip: i18n("Delete what the lasso selected (Delete)")
                    onClicked: bar.canvas.inkLayer.deleteSelection()
                }
                Btn {
                    visible: bar.selTools
                    icon.source: Icons.get("edit-select-all"); icon.color: "transparent"; text: i18n("Select Everything"); tip: i18n("Select all ink, text, pictures and tables on the page (Ctrl+A)")
                    onClicked: bar.canvas.inkLayer.selectAll()
                }
            }

            // History
            RibbonRow {
                DropBtn {
                    objectName: "ribbonPageVersions"
                    iconName: "page-versions"
                    label: i18n("Page Versions"); tip: i18n("Older versions of this page (Ctrl+Shift+H)")
                    enabled: bar.document && bar.document.loaded
                    checkable: true
                    checked: bar.app ? bar.app.historyOpen : false
                    menu: QQC2.Menu {
                        QQC2.MenuItem {
                            text: bar.app && bar.app.historyOpen ? i18n("Hide Page Versions") : i18n("Show Page Versions   (Ctrl+Shift+H)")
                            icon.source: Icons.get("view-history"); icon.color: "transparent"
                            onTriggered: bar.app.toggleHistory()
                        }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem {
                            enabled: false
                            text: !bar.app ? "" : bar.app.historyMinutes > 0
                                ? i18np("Versions kept every %1 minute", "Versions kept every %1 minutes", bar.app.historyMinutes)
                                : i18n("Page history is turned off.")
                        }
                        QQC2.MenuItem {
                            text: i18n("History Settings…")
                            icon.source: Icons.get("configure"); icon.color: "transparent"
                            onTriggered: bar.app.openSettings()
                        }
                    }
                    onClicked: checked = Qt.binding(() => bar.app ? bar.app.historyOpen : false)
                }
                DropBtn {
                    objectName: "ribbonRecycleBin"
                    iconName: "notebook-recycle-bin"
                    label: i18n("Notebook Recycle Bin"); tip: i18n("Deleted pages, sections and notebooks")
                    menu: QQC2.Menu {
                        QQC2.MenuItem { text: i18n("Notebook Recycle Bin…"); icon.source: Icons.get("user-trash"); icon.color: "transparent"; onTriggered: bar.app.openTrash() }
                        QQC2.MenuItem { objectName: "ribbonTidy"; text: i18n("Tidy Notebook…"); icon.source: Icons.get("edit-clear-all"); icon.color: "transparent"; onTriggered: bar.app.askTidy(bar.app.currentNotebookPath) }
                    }
                }
                Sep {}
                DropBtn {
                    id: recentButton
                    objectName: "ribbonRecentEdits"
                    iconName: "recent-edits"
                    label: i18n("Recent Edits"); tip: i18n("Pages changed recently")
                    menu: QQC2.Menu {
                        Repeater {
                            model: [
                                { days: 1, label: i18n("Today") },
                                { days: 2, label: i18n("Since Yesterday") },
                                { days: 7, label: i18n("Last 7 Days") },
                                { days: 14, label: i18n("Last 14 Days") },
                                { days: 30, label: i18n("Last 30 Days") },
                                { days: 90, label: i18n("Last 3 Months") },
                                { days: 182, label: i18n("Last 6 Months") },
                                { days: 0, label: i18n("All Pages") }
                            ]
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label
                                onTriggered: bar.app.showRecentEdits(modelData.days, modelData.label)
                            }
                        }
                    }
                }
                Btn {
                    icon.source: Icons.get("find-by-author"); icon.color: "transparent"; text: i18n("Find by Author")
                    tip: i18n("Find by Author: not built yet (needs notebooks shared between people)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Btn {
                    icon.source: Icons.get("hide-authors"); icon.color: "transparent"; text: i18n("Hide Authors")
                    tip: i18n("Hide Authors: not built yet (needs notebooks shared between people)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Sep {}
                DropBtn {
                    iconName: "mark-read"
                    label: i18n("Mark as Read"); tip: i18n("Mark as Read: not built yet (unread changes from other devices)")
                    enabled: false
                }
                Btn {
                    icon.source: Icons.get("next-unread"); icon.color: "transparent"; text: i18n("Next Unread")
                    tip: i18n("Next Unread: not built yet (unread changes from other devices)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
            }

            // Review
            RibbonRow {
                id: review
                property var stats: ({})
                function refresh() { stats = bar.document && bar.document.loaded ? bar.document.stats() : ({}) }
                Timer {
                    interval: 1000
                    repeat: true
                    triggeredOnStart: true
                    running: bar.currentTab === "review" && bar.visible
                    onTriggered: review.refresh()
                }
                Btn {
                    objectName: "ribbonSpelling"
                    icon.source: Icons.get("tools-check-spelling"); icon.color: "transparent"; text: i18n("Spelling")
                    tip: Spelling.available ? i18n("Underline misspelled words; right-click one for suggestions")
                                            : i18n("No spelling dictionary is installed (e.g. hunspell-en_us)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: Spelling.available
                    checkable: true
                    checked: Spelling.available && Spelling.enabled
                    onClicked: Spelling.enabled = !Spelling.enabled
                }
                Btn {
                    objectName: "ribbonThesaurus"
                    icon.source: Icons.get("thesaurus"); icon.color: "transparent"; text: i18n("Thesaurus")
                    tip: i18n("Thesaurus: words with the same meaning as the selected word (opens in your browser)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.editing
                    onClicked: bar.canvas.lookUp("thesaurus", bar.edit.selectedText || bar.canvas.wordAtCaret())
                }
                Sep {}
                Btn {
                    objectName: "ribbonAccessibility"
                    icon.source: Icons.get("check-accessibility"); icon.color: "transparent"; text: i18n("Check Accessibility")
                    tip: i18n("Check Accessibility: things on this page that are hard to read or follow")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.checkAccessibility()
                }
                Sep {}
                DropBtn {
                    objectName: "ribbonTranslate"
                    iconName: "translate"
                    label: i18n("Translate"); tip: i18n("Translate the selection or the page (opens in your browser)")
                    enabled: bar.pageOpen
                    menu: QQC2.Menu {
                        QQC2.MenuItem {
                            text: i18n("Translate Selection")
                            enabled: bar.menuBox !== null && bar.menuBox.editor.selectedText.length > 0
                            onTriggered: bar.canvas.lookUp("translate", bar.menuBox.editor.selectedText)
                        }
                        QQC2.MenuItem {
                            text: i18n("Translate Page")
                            onTriggered: bar.canvas.lookUp("translate", bar.canvas.pageText())
                        }
                    }
                }
                DropBtn {
                    id: languageButton
                    objectName: "ribbonSpellingLanguage"
                    iconName: "languages"
                    label: i18n("Language"); tip: {
                        const l = Spelling.languages.find(x => x.code === Spelling.language)
                        return i18n("Proofing language: %1", l ? l.name : Spelling.language)
                    }
                    enabled: Spelling.available
                    menu: QQC2.Menu {
                        Repeater {
                            model: Spelling.languages
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.name
                                checkable: true
                                checked: modelData.code === Spelling.language
                                onTriggered: Spelling.language = modelData.code
                            }
                        }
                    }
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("password"); icon.color: "transparent"; text: i18n("Password")
                    tip: i18n("Password-protect a section: not built yet")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Sep {}
                Btn {
                    objectName: "ribbonLinkedFrom"
                    icon.source: Icons.get("linked-notes"); icon.color: "transparent"; text: i18n("Linked Notes")
                    tip: i18n("Linked Notes: pages that link here, and pages that mention this one without a link (Ctrl+Shift+B)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.linksOpen : false
                    onClicked: bar.app.toggleLinks()
                }
                Sep {}
                QQC2.Label {
                    objectName: "wordCount"
                    leftPadding: Kirigami.Units.smallSpacing
                    opacity: 0.7
                    text: review.stats.words === undefined ? "" :
                        i18np("%1 word", "%1 words", review.stats.words) + "  ·  "
                        + i18np("%1 character", "%1 characters", review.stats.characters)
                }
            }

            // View
            RibbonRow {
                Btn {
                    icon.source: Icons.get("dock-desktop"); icon.color: "transparent"; text: i18n("Dock to Desktop")
                    tip: i18n("Dock to Desktop: not built yet")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Btn {
                    objectName: "ribbonFullPage"
                    icon.source: Icons.get("view-fullscreen"); icon.color: "transparent"; text: i18n("Full Page View"); tip: i18n("Full Page View: just the page (F11)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.focusMode : false
                    onClicked: bar.app.focusMode = true
                }
                Btn {
                    objectName: "ribbonNormalView"
                    icon.source: Icons.get("normal-view"); icon.color: "transparent"; text: i18n("Normal View"); tip: i18n("Normal View: notebooks, sections and pages beside the page")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? !bar.app.focusMode : true
                    onClicked: { bar.app.focusMode = false; checked = Qt.binding(() => bar.app ? !bar.app.focusMode : true) }
                }
                Sep {}
                DropBtn {
                    objectName: "ribbonTabsLayout"
                    iconName: "tabs-layout"
                    label: i18n("Tabs Layout"); tip: i18n("How notebooks, sections and pages are laid out")
                    menu: QQC2.Menu {
                        Repeater {
                            model: bar.app ? bar.app.layouts : []
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label
                                checkable: true
                                checked: bar.app.appSettings.layout === modelData.key
                                onTriggered: { bar.app.focusMode = false; bar.app.setLayout(modelData.key) }
                            }
                        }
                    }
                }
                Sep {}
                Btn {
                    objectName: "ribbonImmersiveReader"
                    icon.source: Icons.get("immersive-reader"); icon.color: "transparent"; text: i18n("Immersive Reader")
                    tip: i18n("Immersive Reader: the page's text, large and calm, read aloud if you like")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.app.openImmersiveReader()
                }
                Sep {}
                QQC2.Label {
                    leftPadding: Kirigami.Units.smallSpacing
                    rightPadding: Kirigami.Units.smallSpacing
                    text: i18n("Zoom:")
                }
                QQC2.ComboBox {
                    id: zoomBox
                    objectName: "zoomBox"
                    focusPolicy: Qt.ClickFocus
                    editable: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 5
                    model: bar.canvas ? bar.canvas.zoomSteps.map(z => Math.round(z * 100) + "%") : []
                    readonly property string shown: bar.canvas ? Math.round(bar.canvas.zoom * 100) + "%" : ""
                    onShownChanged: if (!activeFocus) editText = shown
                    Component.onCompleted: editText = shown
                    onActivated: (i) => { bar.canvas.setZoom(bar.canvas.zoomSteps[i]); bar.backToText() }
                    onAccepted: {
                        const v = parseFloat(editText)
                        if (v > 0)
                            bar.canvas.setZoom(v / 100)
                        editText = shown
                        bar.backToText()
                    }
                    onActiveFocusChanged: if (!activeFocus) editText = shown
                    QQC2.ToolTip.text: i18n("Zoom (Ctrl+wheel)")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                Btn {
                    icon.source: Icons.get("zoom-in"); icon.color: "transparent"; text: i18n("Zoom In"); tip: i18n("Zoom In (Ctrl++, or Ctrl+wheel)")
                    enabled: bar.canvas && bar.canvas.zoom < bar.canvas.zoomSteps[bar.canvas.zoomSteps.length - 1] - 0.001
                    onClicked: bar.canvas.zoomStep(1)
                }
                Btn {
                    icon.source: Icons.get("zoom-out"); icon.color: "transparent"; text: i18n("Zoom Out"); tip: i18n("Zoom Out (Ctrl+−, or Ctrl+wheel)")
                    enabled: bar.canvas && bar.canvas.zoom > bar.canvas.zoomSteps[0] + 0.001
                    onClicked: bar.canvas.zoomStep(-1)
                }
                Btn {
                    objectName: "zoomLabel"
                    icon.source: Icons.get("zoom-original"); icon.color: "transparent"; text: i18n("100%"); tip: i18n("Back to 100% (Ctrl+0)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.canvas.setZoom(1)
                }
                Btn {
                    objectName: "ribbonPageWidth"
                    icon.source: Icons.get("page-width"); icon.color: "transparent"; text: i18n("Page Width"); tip: i18n("Page Width: zoom so everything on the page fits across the window")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.fitPageWidth()
                }
                Sep {}
                DropBtn {
                    objectName: "ribbonRuleLines"
                    iconName: "rule-lines"
                    label: i18n("Rule Lines"); tip: i18n("Rule lines or grid on the page")
                    enabled: bar.pageOpen
                    menu: QQC2.Menu {
                        Repeater {
                            model: bar.canvas ? bar.canvas.patterns : []
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label
                                checkable: true
                                checked: bar.canvas.look.pattern === modelData.key
                                onTriggered: bar.canvas.setLook("pattern", modelData.key)
                            }
                        }
                        QQC2.MenuSeparator {}
                        Repeater {
                            model: bar.canvas ? bar.canvas.spacings : []
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label
                                enabled: bar.canvas.look.pattern !== "plain"
                                checkable: true
                                checked: bar.canvas.look.spacing === modelData.key
                                onTriggered: bar.canvas.setLook("spacing", modelData.key)
                            }
                        }
                    }
                }
                DropBtn {
                    objectName: "ribbonPageColor"
                    iconName: "page-color"
                    label: i18n("Page Color"); tip: i18n("The page's paper colour")
                    enabled: bar.pageOpen
                    menu: QQC2.Menu {
                        Repeater {
                            model: bar.canvas ? bar.canvas.papers : []
                            QQC2.MenuItem {
                                required property var modelData
                                text: modelData.label
                                checkable: true
                                checked: bar.canvas.look.paper === modelData.key
                                onTriggered: modelData.key === "custom" ? bar.canvas.pickPaperColor() : bar.canvas.setLook("paper", modelData.key)
                            }
                        }
                    }
                }
                Btn {
                    icon.source: Icons.get("paper-size"); icon.color: "transparent"; text: i18n("Paper Size")
                    tip: i18n("Paper Size: not built yet (pages grow to fit what's on them)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Btn {
                    objectName: "ribbonHideTitle"
                    icon.source: Icons.get("hide-page-title"); icon.color: "transparent"; text: i18n("Hide Page Title")
                    tip: i18n("Hide the page title and date")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.appSettings.hidePageTitle : false
                    onClicked: bar.app.appSettings.hidePageTitle = !bar.app.appSettings.hidePageTitle
                }
                Btn {
                    objectName: "ribbonSwitchBackground"
                    icon.source: Icons.get("switch-background"); icon.color: "transparent"; text: i18n("Switch Background")
                    tip: i18n("Switch Background: show pages that follow the colour scheme light in a dark scheme, or dark in a light one")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.appSettings.switchBackground : false
                    onClicked: bar.app.appSettings.switchBackground = !bar.app.appSettings.switchBackground
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("new-docked-window"); icon.color: "transparent"; text: i18n("New Docked Window")
                    tip: i18n("New Docked Window: not built yet")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Btn {
                    icon.source: Icons.get("new-window"); icon.color: "transparent"; text: i18n("New Window")
                    tip: i18n("New Window: not built yet")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: false
                }
                Btn {
                    objectName: "ribbonQuickNote"
                    icon.source: Icons.get("quick-note"); icon.color: "transparent"; text: i18n("New Quick Note")
                    tip: i18n("New Quick Note: a new page in the notebook's Quick Notes section")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.app.newQuickNote()
                }
                Btn {
                    objectName: "ribbonAlwaysOnTop"
                    icon.source: Icons.get("always-on-top"); icon.color: "transparent"; text: i18n("Always on Top")
                    tip: i18n("Keep Dormer above other windows")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.alwaysOnTop : false
                    onClicked: bar.app.setAlwaysOnTop(!bar.app.alwaysOnTop)
                }
            }

            // Table (contextual): rows, columns, selection, sort, look. Acts on the selected cells or the caret's cell.
            RibbonRow {
                Btn {
                    icon.source: Icons.get("edit-table-insert-row-above"); icon.color: "transparent"
                    text: i18n("Insert Row Above"); tip: i18n("Insert Row Above (Ctrl+Shift+Enter)")
                    enabled: bar.tableOn; onClicked: bar.tbl.insertRowAbove()
                }
                Btn {
                    icon.source: Icons.get("edit-table-insert-row-below"); icon.color: "transparent"
                    text: i18n("Insert Row Below"); tip: i18n("Insert Row Below (Ctrl+Enter)")
                    enabled: bar.tableOn; onClicked: bar.tbl.insertRowBelow()
                }
                Btn {
                    icon.source: Icons.get("edit-table-insert-column-left"); icon.color: "transparent"
                    text: i18n("Insert Column Left"); tip: i18n("Insert Column Left (Ctrl+Alt+E)")
                    enabled: bar.tableOn; onClicked: bar.tbl.insertColumnLeft()
                }
                Btn {
                    icon.source: Icons.get("edit-table-insert-column-right"); icon.color: "transparent"
                    text: i18n("Insert Column Right"); tip: i18n("Insert Column Right (Ctrl+Alt+R)")
                    enabled: bar.tableOn; onClicked: bar.tbl.insertColumnRight()
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("edit-table-delete-row"); icon.color: "transparent"
                    text: i18n("Delete Rows"); tip: i18n("Delete the selected rows")
                    enabled: bar.tableOn; onClicked: bar.tbl.deleteRows()
                }
                Btn {
                    icon.source: Icons.get("edit-table-delete-column"); icon.color: "transparent"
                    text: i18n("Delete Columns"); tip: i18n("Delete the selected columns")
                    enabled: bar.tableOn; onClicked: bar.tbl.deleteColumns()
                }
                Btn {
                    icon.source: Icons.get("edit-delete"); icon.color: "transparent"
                    text: i18n("Delete Table"); tip: i18n("Delete the table")
                    enabled: bar.tableOn; onClicked: bar.tbl.remove()
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("edit-table-select-row"); icon.color: "transparent"
                    text: i18n("Select Rows"); tip: i18n("Select the whole row")
                    enabled: bar.tableOn; onClicked: bar.tbl.selectRows()
                }
                Btn {
                    icon.source: Icons.get("edit-table-select-column"); icon.color: "transparent"
                    text: i18n("Select Columns"); tip: i18n("Select the whole column")
                    enabled: bar.tableOn; onClicked: bar.tbl.selectColumns()
                }
                Btn {
                    icon.source: Icons.get("edit-select-all"); icon.color: "transparent"
                    text: i18n("Select Table"); tip: i18n("Select every cell (Ctrl+A twice)")
                    enabled: bar.tableOn; onClicked: bar.tbl.selectAllCells()
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("view-sort-ascending"); icon.color: "transparent"
                    text: i18n("Sort A to Z"); tip: i18n("Sort the rows by this column, A to Z and 1 to 9 (the header row stays)")
                    enabled: bar.tableOn && bar.tbl.rowCount > 1; onClicked: bar.tbl.sortBy(false)
                }
                Btn {
                    icon.source: Icons.get("view-sort-descending"); icon.color: "transparent"
                    text: i18n("Sort Z to A"); tip: i18n("Sort the rows by this column, Z to A and 9 to 1 (the header row stays)")
                    enabled: bar.tableOn && bar.tbl.rowCount > 1; onClicked: bar.tbl.sortBy(true)
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("format-justify-left"); icon.color: "transparent"
                    text: i18n("Align Column Left"); tip: i18n("Align the column's text left")
                    checkable: true; checked: bar.tableOn && bar.tbl.currentAlign === ""
                    enabled: bar.tableOn; onClicked: { bar.tbl.setAlign(""); checked = Qt.binding(() => bar.tableOn && bar.tbl.currentAlign === "") }
                }
                Btn {
                    icon.source: Icons.get("format-justify-center"); icon.color: "transparent"
                    text: i18n("Centre Column"); tip: i18n("Centre the column's text")
                    checkable: true; checked: bar.tableOn && bar.tbl.currentAlign === "center"
                    enabled: bar.tableOn; onClicked: { bar.tbl.setAlign("center"); checked = Qt.binding(() => bar.tableOn && bar.tbl.currentAlign === "center") }
                }
                Btn {
                    icon.source: Icons.get("format-justify-right"); icon.color: "transparent"
                    text: i18n("Align Column Right"); tip: i18n("Align the column's text right (good for numbers)")
                    checkable: true; checked: bar.tableOn && bar.tbl.currentAlign === "right"
                    enabled: bar.tableOn; onClicked: { bar.tbl.setAlign("right"); checked = Qt.binding(() => bar.tableOn && bar.tbl.currentAlign === "right") }
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("edit-table-fit"); icon.color: "transparent"
                    text: i18n("Fit Columns"); tip: i18n("Fit every column to its text (double-click a column edge for one)")
                    enabled: bar.tableOn; onClicked: bar.tbl.fitColumns(true)
                }
                Btn {
                    icon.source: Icons.get("edit-table-distribute"); icon.color: "transparent"
                    text: i18n("Distribute Columns"); tip: i18n("Make the selected columns (or all of them) the same width")
                    enabled: bar.tableOn; onClicked: bar.tbl.distributeColumns()
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("edit-table-header"); icon.color: "transparent"
                    text: i18n("Header Row"); tip: i18n("Shade the first row and keep it on top when sorting")
                    display: bar.compact ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                    checkable: true; checked: bar.tableOn && bar.tbl.header
                    enabled: bar.tableOn; onClicked: { bar.tbl.setHeader(!bar.tbl.header); checked = Qt.binding(() => bar.tableOn && bar.tbl.header) }
                }
                Btn {
                    icon.source: Icons.get("edit-table-borders"); icon.color: "transparent"
                    text: i18n("Hide Borders"); tip: i18n("Hide the grid lines (they show faintly while you work in the table)")
                    display: bar.compact ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                    checkable: true; checked: bar.tableOn && !bar.tbl.borders
                    enabled: bar.tableOn; onClicked: { bar.tbl.setBorders(!bar.tbl.borders); checked = Qt.binding(() => bar.tableOn && !bar.tbl.borders) }
                }
            }
        }
            Kirigami.Separator { visible: bar.compact; Layout.fillHeight: true; Layout.margins: Kirigami.Units.smallSpacing }
            Btn {
                visible: bar.compact
                icon.source: Icons.get("edit-undo"); icon.color: "transparent"
                text: i18n("Undo")
                enabled: bar.editing ? bar.edit.canUndo : (bar.document && bar.document.canUndo)
                onClicked: bar.editing ? bar.edit.undo() : bar.inCell ? bar.tbl.undoStep(false) : bar.document.undo()
            }
            Btn {
                visible: bar.compact
                icon.source: Icons.get("edit-redo"); icon.color: "transparent"
                text: i18n("Redo")
                enabled: bar.editing ? bar.edit.canRedo : (bar.document && bar.document.canRedo)
                onClicked: bar.editing ? bar.edit.redo() : bar.inCell ? bar.tbl.undoStep(true) : bar.document.redo()
            }
        }
    }
}