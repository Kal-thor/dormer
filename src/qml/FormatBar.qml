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
    }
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
    onToolChanged: if (tool !== "none" && currentTab !== "draw") currentTab = "draw"
    onCurrentTabChanged: if (currentTab !== "draw" && tool !== "none") toolPicked("none")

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
    // one tab's tools; scrolls sideways (wheel or drag) when the window is narrower than the row
    component RibbonRow: Flickable {
        id: ribbonFlick
        default property alias tools: row.data
        clip: true
        contentWidth: row.implicitWidth
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        RowLayout {
            id: row
            height: parent.height
            spacing: 0
        }
        // more tools past the edge: fade it out, so it reads as "swipe for more"
        Rectangle {
            parent: ribbonFlick
            visible: ribbonFlick.contentX + ribbonFlick.width < ribbonFlick.contentWidth - 1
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
            visible: ribbonFlick.contentX > 1
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: Kirigami.Units.gridUnit * 1.5
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Kirigami.Theme.backgroundColor }
                GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.backgroundColor, 0) }
            }
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                // (a handler's parent is the Flickable's contentItem, so name the Flickable itself)
                const d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                ribbonFlick.contentX = Math.max(0, Math.min(ribbonFlick.contentWidth - ribbonFlick.width, ribbonFlick.contentX - d / 2))
            }
        }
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
                tip: i18n("Redo (Ctrl+Shift+Z)")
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

            // Home: clipboard, character and paragraph formatting
            RibbonRow {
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
                    icon.source: Icons.get("edit-paste"); icon.color: "transparent"; text: i18n("Paste"); tip: i18n("Paste text or a picture (Ctrl+V)")
                    enabled: bar.document && bar.document.loaded
                    onClicked: bar.editing ? bar.edit.paste() : bar.canvas.pasteImage()
                }
                FmtButton {
                    objectName: "ribbonPastePlain"
                    icon.source: Icons.get("edit-paste-style"); icon.color: "transparent"; text: i18n("Paste as Plain Text")
                    tip: i18n("Paste only the text, taking on the formatting where it lands (Ctrl+Shift+V)")
                    onClicked: bar.box.pastePlain()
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
                    icon.source: Icons.get("format-text-strikethrough"); icon.color: "transparent"; text: i18n("Strikethrough"); tip: i18n("Strikethrough (Ctrl+Shift+X)")
                    checkable: true; checked: bar.selFont ? bar.selFont.strikeout : false
                    onClicked: bar.box.toggleFont("strikeout")
                }
                FmtButton {
                    icon.source: Icons.get("format-text-underline"); icon.color: "transparent"; text: i18n("Underline"); tip: i18n("Underline (Ctrl+U)")
                    checkable: true; checked: bar.selFont ? bar.selFont.underline : false
                    onClicked: bar.box.toggleFont("underline")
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
                Sep {}
                Repeater {
                    model: [
                        { level: 0, label: i18nc("normal paragraph", "Text"), tip: i18n("Normal text (Ctrl+Alt+0)") },
                        { level: 1, label: "H1", tip: i18n("Heading 1 (Ctrl+Alt+1)") },
                        { level: 2, label: "H2", tip: i18n("Heading 2 (Ctrl+Alt+2)") },
                        { level: 3, label: "H3", tip: i18n("Heading 3 (Ctrl+Alt+3)") }
                    ]
                    FmtButton {
                        required property var modelData
                        text: modelData.label
                        tip: modelData.tip
                        display: QQC2.AbstractButton.TextOnly
                        checkable: true
                        checked: bar.editing && bar.heading === modelData.level
                        font.weight: modelData.level > 0 ? Font.DemiBold : Font.Normal
                        onClicked: bar.box.setHeading(modelData.level)
                    }
                }
                Sep {}
                FmtButton {
                    icon.source: Icons.get("format-list-unordered"); icon.color: "transparent"; text: i18n("Bullets"); tip: i18n("Bulleted list (Ctrl+.)")
                    checkable: true; checked: bar.listKind === TextFormatter.Bullets
                    onClicked: bar.box.toggleList(TextFormatter.Bullets)
                }
                FmtButton {
                    icon.source: Icons.get("format-list-ordered"); icon.color: "transparent"; text: i18n("Numbering"); tip: i18n("Numbered list (Ctrl+/)")
                    checkable: true; checked: bar.listKind === TextFormatter.Numbers
                    onClicked: bar.box.toggleList(TextFormatter.Numbers)
                }
                FmtButton {
                    icon.source: Icons.get("checkbox"); icon.color: "transparent"; text: i18n("To Do"); tip: i18n("To-do item (Ctrl+1; press again to tick)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true; checked: bar.listKind === TextFormatter.Checklist
                    onClicked: bar.box.checklistKey()
                }
                Sep {}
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
                Btn {
                    id: tagButton
                    objectName: "ribbonTagMenu"
                    icon.source: Icons.get("tag"); icon.color: "transparent"; text: i18n("Tag"); tip: i18n("Tag the line (Ctrl+2 … Ctrl+9)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.editing || tagMenu.visible
                    checkable: true
                    checked: tagMenu.visible || bar.paraTags.length > 0
                    onClicked: {
                        if (tagMenu.visible) {
                            tagMenu.close()
                            return
                        }
                        // the menu takes focus from the text box: remember which box and line it's for
                        tagMenu.target = bar.box
                        tagMenu.tags = bar.paraTags
                        tagMenu.popup(tagButton, 0, tagButton.height)
                    }
                    QQC2.Menu {
                        id: tagMenu
                        property var target: null
                        property var tags: []
                        implicitWidth: Kirigami.Units.gridUnit * 17
                        function apply(f) {
                            if (!target)
                                return
                            const ed = target.editor
                            f(target)
                            ed.forceActiveFocus()
                        }
                        Repeater {
                            model: bar.app ? bar.app.tagDefinitions : []
                            QQC2.MenuItem {
                                required property var modelData
                                required property int index
                                text: modelData.emoji + "   " + (modelData.label || modelData.emoji) + (index < 8 ? "   (Ctrl+" + (index + 2) + ")" : "")
                                checkable: true
                                checked: tagMenu.tags.indexOf(modelData.emoji) >= 0
                                onTriggered: tagMenu.apply(b => b.toggleTag(modelData.emoji))
                            }
                        }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem {
                            text: i18n("Remove Tags")
                            icon.source: Icons.get("edit-clear"); icon.color: "transparent"
                            enabled: tagMenu.tags.length > 0
                            onTriggered: tagMenu.apply(b => b.clearTags())
                        }
                        QQC2.MenuItem {
                            text: i18n("Customize Tags…")
                            icon.source: Icons.get("configure"); icon.color: "transparent"
                            onTriggered: bar.app.customizeTags()
                        }
                    }
                }
                Btn {
                    objectName: "ribbonFindTags"
                    icon.source: Icons.get("tag-folder"); icon.color: "transparent"; text: i18n("Find Tags"); tip: i18n("Tags summary: every tagged line, in one list (Ctrl+Shift+T)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.tagsOpen : false
                    onClicked: bar.app.toggleTags()
                }
                Btn {
                    objectName: "ribbonLinkedFrom"
                    icon.source: Icons.get("insert-link"); icon.color: "transparent"; text: i18n("Linked From"); tip: i18n("Pages that link here, and pages that mention this one without a link (Ctrl+Shift+B)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.linksOpen : false
                    onClicked: bar.app.toggleLinks()
                }
                Sep {}
                FmtButton {
                    icon.source: Icons.get("insert-link"); icon.color: "transparent"; text: i18n("Link"); tip: i18n("Link (Ctrl+K)")
                    onClicked: bar.box.page.askLink(bar.box)
                }
            }

            // Insert
            RibbonRow {
                Btn {
                    id: tableButton
                    icon.source: Icons.get("insert-table"); icon.color: "transparent"; text: i18n("Table"); tip: i18n("Insert table… (Tab moves between cells)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.insertTableRequested(tableButton)
                }
                Btn {
                    icon.source: Icons.get("insert-image"); icon.color: "transparent"; text: i18n("Picture"); tip: i18n("Insert picture… (or paste with Ctrl+V, or drop files on the page)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.insertImageRequested()
                }
                Btn {
                    icon.source: Icons.get("mail-attachment"); icon.color: "transparent"; text: i18n("File"); tip: i18n("Attach a file: a copy is kept in the notebook, Ctrl+click the link to open it")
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
                Btn {
                    icon.source: Icons.get("insert-link"); icon.color: "transparent"; text: i18n("Link"); tip: i18n("Link (Ctrl+K)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.editing
                    onClicked: bar.box.page.askLink(bar.box)
                }
                Sep {}
                Btn {
                    icon.source: Icons.get("view-calendar-day"); icon.color: "transparent"; text: i18n("Date"); tip: i18n("Insert today's date")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertText(new Date().toLocaleDateString(Qt.locale(), Locale.LongFormat))
                }
                Btn {
                    icon.source: Icons.get("clock"); icon.color: "transparent"; text: i18n("Time"); tip: i18n("Insert the current time")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertText(new Date().toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
                }
                Btn {
                    icon.source: Icons.get("view-calendar-time-spent"); icon.color: "transparent"; text: i18n("Date & Time"); tip: i18n("Insert the date and time")
                    enabled: bar.pageOpen
                    onClicked: bar.canvas.insertText(new Date().toLocaleString(Qt.locale(), Locale.ShortFormat))
                }
                Sep {}
                Btn {
                    objectName: "ribbonTemplate"
                    icon.source: Icons.get("document-new-from-template"); icon.color: "transparent"; text: i18n("Template")
                    tip: i18n("New page from a template (Ctrl+Alt+N); save any page as one by right-clicking it ▸ Save as Template…")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.app.newPageFromTemplate(false)
                }
                Sep {}
                Btn {
                    objectName: "ribbonDaily"
                    icon.source: Icons.get("view-calendar-day"); icon.color: "transparent"; text: i18n("Daily Note")
                    tip: i18n("Open today's daily note, made if needed (Ctrl+Shift+D)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.app.openDaily("")
                }
                Btn {
                    id: dailyCalBtn
                    objectName: "ribbonDailyCalendar"
                    icon.source: Icons.get("view-calendar"); icon.color: "transparent"; text: i18n("Pick a day")
                    tip: i18n("Open the daily note for any day")
                    onClicked: bar.app.showDailyCalendar(dailyCalBtn)
                }
            }

            // Draw: Type, Lasso, then the pen gallery led by the eraser (click the pen in hand to change it) and Add Pen
            RibbonRow {
                ToolChoice {
                    key: "none"
                    objectName: "ribbonSelectType"
                    icon.source: Icons.get("edit-select-text"); icon.color: "transparent"
                    text: i18n("Select or Type")
                    tip: i18n("Select objects or type text (Esc): click to type, drag on the page to select ink and boxes, drag ink to move it")
                }
                ToolChoice { key: "lasso"; icon.source: Icons.get("edit-select-lasso"); icon.color: "transparent"; text: i18n("Lasso"); tip: i18n("Lasso select (Ctrl+Alt+S): draw around ink, text or pictures (or click one), then drag, resize from the corner, or click a pen to restyle the ink") }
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
                    }
                }
                Btn {
                    id: shapesButton
                    objectName: "ribbonShapes"
                    readonly property var current: bar.canvas ? bar.canvas.shapes.find(s => s.key === bar.canvas.shape) || null : null
                    icon.source: Icons.get(current ? current.icon : "draw-shapes"); icon.color: "transparent"
                    text: current ? current.label : i18n("Shapes")
                    tip: i18n("Shapes: lines, arrows, rectangles, ellipses… drawn with the pen in hand (Shift keeps them square, lines at 15° steps)")
                    checkable: true
                    checked: current !== null
                    onClicked: {
                        checked = Qt.binding(() => shapesButton.current !== null)
                        shapesMenu.popup(shapesButton, 0, shapesButton.height)
                    }
                    QQC2.Menu {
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
                QQC2.Label {
                    leftPadding: Kirigami.Units.largeSpacing
                    text: bar.tool === "eraser" ? (bar.canvas && bar.canvas.eraserArea
                                                   ? i18n("Drag over ink to erase just that part · [ ] change the size")
                                                   : i18n("Drag over strokes to remove them"))
                        : bar.restyling ? i18n("Click a pen to give the selected ink its look · drag to move · knob rotates")
                        : shapesButton.current ? i18n("Drag to draw · Shift: square, round, or lines at 15°")
                        : bar.tool === "none" ? i18n("Click to type · drag on the page to select · drag ink to move it")
                        : bar.tool === "lasso" ? (bar.inkSel ? i18n("Drag to move · corner resizes · knob rotates · arrows nudge")
                                                             : i18n("Draw around ink, text or pictures to select them"))
                        : bar.inkTool ? i18n("Click the pen again to change it · hold still at the end of a line to straighten it, or hold Shift")
                        : i18n("Pick a pen to draw")
                    opacity: 0.7
                }
            }

            // History
            RibbonRow {
                Btn {
                    icon.source: Icons.get("view-history"); icon.color: "transparent"; text: i18n("Page Versions"); tip: i18n("Older versions of this page (Ctrl+Shift+H)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    checkable: true
                    checked: bar.app ? bar.app.historyOpen : false
                    enabled: bar.document && bar.document.loaded
                    onClicked: bar.app.toggleHistory()
                }
                Btn {
                    icon.source: Icons.get("user-trash"); icon.color: "transparent"; text: i18n("Trash"); tip: i18n("Deleted pages, sections and notebooks")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.app.openTrash()
                }
                Btn {
                    objectName: "ribbonTidy"
                    icon.source: Icons.get("edit-clear-all"); icon.color: "transparent"; text: i18n("Tidy Notebook")
                    tip: i18n("Find pictures and files no page uses any more, and move them to the trash")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.app.askTidy(bar.app.currentNotebookPath)
                }
                Sep {}
                QQC2.Label {
                    leftPadding: Kirigami.Units.smallSpacing
                    opacity: 0.7
                    text: !bar.app ? "" : bar.app.historyMinutes > 0
                        ? i18np("Versions kept every %1 minute", "Versions kept every %1 minutes", bar.app.historyMinutes)
                        : i18n("Page history is turned off.")
                }
                Btn {
                    icon.source: Icons.get("configure"); icon.color: "transparent"; text: i18n("History settings…")
                    onClicked: bar.app.openSettings()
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
                    icon.source: Icons.get("edit-find"); icon.color: "transparent"; text: i18n("Find on Page"); tip: i18n("Find on this page (Ctrl+F)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.document && bar.document.loaded
                    onClicked: bar.canvas.showFind()
                }
                Btn {
                    icon.source: Icons.get("search"); icon.color: "transparent"; text: i18n("Search All Notebooks"); tip: i18n("Search all notebooks (Ctrl+E)")
                    display: QQC2.AbstractButton.TextBesideIcon
                    onClicked: bar.app.openSearch()
                }
                Sep {}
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
                    id: languageButton
                    objectName: "ribbonSpellingLanguage"
                    icon.source: Icons.get("languages"); icon.color: "transparent"
                    text: {
                        const l = Spelling.languages.find(x => x.code === Spelling.language)
                        return l ? l.name : Spelling.language
                    }
                    tip: i18n("Spelling language")
                    display: QQC2.AbstractButton.TextBesideIcon
                    visible: Spelling.available
                    enabled: Spelling.enabled
                    onClicked: languageMenu.popup(languageButton, 0, languageButton.height)
                    QQC2.Menu {
                        id: languageMenu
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
                Kirigami.Icon {
                    source: Icons.get("accessories-text-editor")
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    opacity: 0.7
                }
                QQC2.Label {
                    objectName: "wordCount"
                    leftPadding: Kirigami.Units.smallSpacing
                    text: review.stats.words === undefined ? "" :
                        i18np("%1 word", "%1 words", review.stats.words) + "  ·  "
                        + i18np("%1 character", "%1 characters", review.stats.characters)
                        + (review.stats.pictures > 0 ? "  ·  " + i18np("%1 picture", "%1 pictures", review.stats.pictures) : "")
                        + (review.stats.tables > 0 ? "  ·  " + i18np("%1 table", "%1 tables", review.stats.tables) : "")
                        + (review.stats.strokes > 0 ? "  ·  " + i18np("%1 ink stroke", "%1 ink strokes", review.stats.strokes) : "")
                }
            }

            // View
            RibbonRow {
                Btn {
                    icon.source: Icons.get("zoom-out"); icon.color: "transparent"; text: i18n("Zoom Out"); tip: i18n("Zoom out (Ctrl+−, or Ctrl+wheel)")
                    enabled: bar.canvas && bar.canvas.zoom > bar.canvas.zoomSteps[0] + 0.001
                    onClicked: bar.canvas.zoomStep(-1)
                }
                QQC2.ToolButton {
                    objectName: "zoomLabel"
                    focusPolicy: Qt.NoFocus
                    text: bar.canvas ? Math.round(bar.canvas.zoom * 100) + " %" : ""
                    onClicked: bar.canvas.setZoom(1)
                    QQC2.ToolTip.text: i18n("Back to 100 % (Ctrl+0)")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                Btn {
                    icon.source: Icons.get("zoom-in"); icon.color: "transparent"; text: i18n("Zoom In"); tip: i18n("Zoom in (Ctrl++, or Ctrl+wheel)")
                    enabled: bar.canvas && bar.canvas.zoom < bar.canvas.zoomSteps[bar.canvas.zoomSteps.length - 1] - 0.001
                    onClicked: bar.canvas.zoomStep(1)
                }
                Sep {}
                Btn {
                    id: pageButton
                    icon.source: Icons.get("games-config-background"); icon.color: "transparent"
                    text: i18nc("@action:button page look", "Page Look")
                    tip: i18n("Page background: lines, grid, paper colour")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: bar.document && bar.document.loaded
                    onClicked: bar.pageMenuRequested(pageButton)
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