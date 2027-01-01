// SPDX-License-Identifier: GPL-3.0-or-later
// A movable text box on the page canvas. Content is Markdown in the page file.
import QtQml
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Item {
    id: box

    required property var page
    required property string objId
    required property string kind
    required property real posX
    required property real posY
    required property real boxWidth
    required property int zOrder
    required property string markdown

    readonly property alias editor: edit
    readonly property real pad: Kirigami.Units.smallSpacing
    readonly property real minWidth: Kirigami.Units.gridUnit * 6
    readonly property real maxAutoWidth: Kirigami.Units.gridUnit * 30
    readonly property bool dragActive: dragger.active
    // the grab bar sits above the box, outside its hover area: it needs its own hover
    // A box you just clicked into shows only the caret; the frame and grab bar appear once there's text (OneNote-like).
    readonly property bool chrome: (edit.length > 0 || box.activeFocus || dragger.active || resizing)
        && (hover.hovered || barHover.hovered || edit.activeFocus || box.activeFocus || dragger.active || resizing)
    property bool resizing: false
    property real resizeWidth: 0
    // true until the stored Markdown is in the editor: nothing may be written back before that
    // (anything that touches the document early, e.g. the find highlighter, fires textChanged on an empty editor).
    property bool loading: true

    objectName: "textBox:" + objId
    // written on a file printout: dark text, like on paper
    readonly property bool onPrintout: page.printoutAt ? page.printoutAt(x + 4, y + 12, page.printoutRevision) : false
    visible: kind === "text"
    x: posX + resizeShift.x
    y: posY + resizeShift.y
    // resizing a turned box: keep its turned top-left corner where it was
    property real resizeStartW: 0
    property real resizeStartH: 0
    readonly property point resizeShift: resizing && objRot !== 0
        ? page.turnShift(objRot, resizeStartW * scale, resizeStartH * scale, width * scale, height * scale) : Qt.point(0, 0)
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
            origin.x: box.width * box.scale / 2
            origin.y: box.height * box.scale / 2
            angle: box.objRot + (box.page.lassoRotation ? box.page.lassoRotation(box.objId) : 0)
        },
        Translate {
            readonly property point d: box.page.lassoOffset ? box.page.lassoOffset(box.objId, box.posX, box.posY) : Qt.point(0, 0)
            x: d.x
            y: d.y
        }
    ]
    z: zOrder + (edit.activeFocus ? 100000 : 0)
    width: resizing ? resizeWidth
         : boxWidth > 0 ? boxWidth
         : Math.min(Math.max(edit.implicitWidth + 2 * pad + Kirigami.Units.gridUnit, minWidth), maxAutoWidth)
    height: edit.height + 2 * pad

    // ---- API used by the format bar and shortcuts ----
    function startEditing() { edit.forceActiveFocus() }
    function sync() {
        if (loading)
            return
        lastSynced = TextBridge.markdown(edit.textDocument)
        page.document.setMarkdown(objId, lastSynced)
    }
    // What this editor last wrote (or was given). A different `markdown` came from elsewhere: another
    // device's edit merged in by file sync, so show it.
    property string lastSynced: ""
    onMarkdownChanged: {
        if (loading || markdown === lastSynced)
            return
        const pos = edit.cursorPosition
        loading = true
        TextBridge.setMarkdown(edit.textDocument, markdown)
        lastSynced = markdown
        loading = false
        edit.cursorPosition = Math.min(pos, edit.length)
    }
    // Toggled with no selection: applied to the next characters typed at pendingPos.
    property var pending: ({})
    property int pendingPos: -1
    property bool applying: false
    property int lengthAtPending: -1
    property int breakLinkAt: -1

    function charState() {
        const pos = edit.selectionStart !== edit.selectionEnd ? edit.selectionStart + 1 : edit.cursorPosition
        let st = TextFormatter.charStateAt(edit.textDocument, pos)
        if (pendingPos === edit.cursorPosition)
            for (const k in pending)
                st[k] = pending[k]
        return st
    }
    // OneNote-like: an empty box disappears when you click away, but not while you pick its font or size first
    // (the ribbon's font boxes take the focus; the ribbon calls this again when they let it go)
    function dropIfEmpty() {
        // decided a moment later: the font box getting the focus reports it only after this box lost it
        Qt.callLater(() => {
            if (loading || edit.length > 0 || edit.activeFocus || box.activeFocus || markdown.trim().length > 0)
                return
            if (page.ribbon && page.ribbon.fontBoxBusy)
                return
            page.document.removeObject(objId)
        })
    }
    // the font and size in use over the selection / at the caret (TextFormatter.fontState), with a pending pick
    function fontState() {
        const s = Math.min(edit.selectionStart, edit.selectionEnd), e = Math.max(edit.selectionStart, edit.selectionEnd)
        let st = TextFormatter.fontState(edit.textDocument, s, e)
        if (s === e && pendingPos === edit.cursorPosition) {
            if (pending.family !== undefined)
                st.family = pending.family || st.defaultFamily
            if (pending.size !== undefined)
                st.size = pending.size > 0 ? pending.size : st.defaultSize
        }
        return st
    }
    // Ctrl+Shift+> / Ctrl+Shift+<: every run one size up or down the list (or what's typed next)
    function stepFontSize(dir) {
        if (edit.selectionStart !== edit.selectionEnd) {
            TextFormatter.stepFontSizes(edit.textDocument, edit.selectionStart, edit.selectionEnd, dir)
            sync()
            return
        }
        const st = fontState()
        const next = TextFormatter.stepFontSize(st.size > 0 ? st.size : st.firstSize, dir)
        setStyle("size", Math.abs(next - st.defaultSize) < 0.01 ? 0 : next)
    }
    function toggleFont(prop) {
        setStyle(prop, !charState()[prop])
    }
    // bold/italic/strikeout/underline (bool), color/highlight ("#rrggbb", "" = none), family ("" = default),
    // size (pt, 0 = default): on the selection, or on what's typed next at the caret
    function setStyle(prop, value) {
        if (edit.selectionStart !== edit.selectionEnd) {
            TextFormatter.setCharProperty(edit.textDocument, edit.selectionStart, edit.selectionEnd, prop, value)
            sync()
            return
        }
        let p = pendingPos === edit.cursorPosition ? Object.assign({}, pending) : {}
        p[prop] = value
        pending = p
        pendingPos = edit.cursorPosition
        lengthAtPending = edit.length
    }
    // Paste as plain text (Ctrl+Shift+V): no fonts, colours or links from the other app
    function pastePlain() {
        if (page.readOnly)
            return
        const pos = TextFormatter.pastePlain(edit.textDocument, edit.selectionStart, edit.selectionEnd)
        if (pos >= 0) {
            edit.cursorPosition = pos
            sync()
        }
        edit.forceActiveFocus()
    }
    function setAlign(align) {
        TextFormatter.setAlignment(edit.textDocument, edit.selectionStart, edit.selectionEnd, align)
        sync()
    }
    // Home ribbon (OneNote): line spacing, indent, Clear Formatting
    function setLineSpacing(s) {
        TextFormatter.setLineSpacing(edit.textDocument, edit.selectionStart, edit.selectionEnd, s)
        sync()
    }
    function changeIndent(delta) {
        TextFormatter.changeIndent(edit.textDocument, edit.selectionStart, edit.selectionEnd, delta)
        sync()
    }
    function clearFormatting() {
        TextFormatter.clearFormatting(edit.textDocument, edit.selectionStart, edit.selectionEnd)
        pending = {}
        pendingPos = -1
        sync()
    }
    function applyPending() {
        if (pendingPos < 0 || applying)
            return
        // a textChanged with nothing typed (the editor gets the focus back from a ribbon font box): keep waiting
        if (edit.length === lengthAtPending)
            return
        if (edit.cursorPosition > pendingPos) {
            applying = true
            for (const k in pending)
                TextFormatter.setCharProperty(edit.textDocument, pendingPos, edit.cursorPosition, k, pending[k])
            applying = false
        }
        // the typed characters now carry the format; Qt continues it for further typing
        pending = {}
        pendingPos = -1
    }
    function setHeading(level) {
        TextFormatter.setHeading(edit.textDocument, edit.selectionStart, edit.selectionEnd, level)
        sync()
    }
    function toggleList(kind) {
        TextFormatter.toggleList(edit.textDocument, edit.selectionStart, edit.selectionEnd, kind)
        sync()
    }
    function checklistKey() {
        // OneNote-style: first press makes a to-do item, later presses tick/untick it
        if (!TextFormatter.toggleCheckAt(edit.textDocument, edit.cursorPosition))
            TextFormatter.toggleList(edit.textDocument, edit.selectionStart, edit.selectionEnd, TextFormatter.Checklist)
        sync()
    }
    // ---- tags ----
    function toggleTag(emoji) {
        TextFormatter.toggleTag(edit.textDocument, edit.selectionStart, edit.selectionEnd, emoji)
        sync()
    }
    function clearTags() {
        TextFormatter.clearTags(edit.textDocument, edit.selectionStart, edit.selectionEnd)
        sync()
    }
    // Ctrl+2 … Ctrl+9: the first eight tags of the tag list
    function tagKey(n) {
        const defs = page.app ? page.app.tagDefinitions : []
        if (n < defs.length)
            toggleTag(defs[n].emoji)
    }
    // jump here from the tags summary: put the caret on the paragraph containing `text`
    function reveal(text) {
        edit.forceActiveFocus()
        const plain = edit.getText(0, edit.length)
        const at = text ? plain.indexOf(text) : -1
        if (at >= 0)
            edit.select(at, at + text.length)
    }
    // narrows the current selection to the first (case-insensitive) occurrence of `text` inside it
    function selectWithin(text) {
        const s = Math.min(edit.selectionStart, edit.selectionEnd), e = Math.max(edit.selectionStart, edit.selectionEnd)
        const at = edit.getText(s, e).toLowerCase().indexOf(text.toLowerCase())
        if (at >= 0)
            edit.select(s + at, s + at + text.length)
    }
    // ---- links to this paragraph (see core/links.h) ----
    function copyParagraphLink(pos) {
        const a = LinkHelper.anchorAt(edit.textDocument, pos === undefined ? edit.cursorPosition : pos)
        const doc = page.document
        if (!a.hasOwnProperty("paragraph") || doc.pageId.length === 0)
            return
        let label = a.text || doc.title || i18n("Untitled")
        if (label.length > 60)
            label = label.substring(0, 59).trim() + "…"
        LinkHelper.copyLink(LinkHelper.paragraphUrl(doc.pageId, objId, a.paragraph, a.hash), label)
        if (page.app)
            page.app.showPassiveNotification(i18n("Link to paragraph copied. Paste it anywhere with Ctrl+V."))
    }
    // Followed a link here: select the paragraph and scroll to it. False if it's not in this box.
    function revealParagraph(paragraph, hash, anywhere) {
        const r = anywhere ? LinkHelper.findHash(edit.textDocument, hash)
                           : LinkHelper.findParagraph(edit.textDocument, paragraph, hash)
        if (r.start < 0)
            return false
        edit.forceActiveFocus()
        edit.select(r.start, r.end)
        const top = edit.positionToRectangle(r.start), bottom = edit.positionToRectangle(r.end)
        page.ensureRangeVisible(box.y + edit.y + top.y, box.y + edit.y + bottom.y + bottom.height)
        return true
    }
    // Ctrl+click on a link: links inside the library open here, everything else in its own app
    function openLink(link) {
        if (LinkHelper.isInternal(link) && page.app)
            page.app.followLink(link)
        else
            Qt.openUrlExternally(page.document.resolveLink(link))
    }
    function linkTip(link) {
        return LinkHelper.isInternal(link) && page.app ? page.app.describeLink(link) : link
    }
    function remove() { page.document.removeObject(objId) }
    function insertLink(url, text) {
        TextFormatter.setLink(edit.textDocument, edit.selectionStart, edit.selectionEnd, url, text)
        sync()
        edit.forceActiveFocus()
    }

    // ---- [[ page links: typing [[ lists pages; Enter/Tab/click links the pick, "]]" links an exact title ----
    property int wikiStart: -1      // where the "[[" being completed starts
    property int wikiDismissed: -1  // Escape: don't reopen for this "[["
    function updateWiki() {
        if (box.page.readOnly || !box.page.app || edit.selectionStart !== edit.selectionEnd) {
            wikiPopup.close()
            return
        }
        const pos = edit.cursorPosition
        const bs = TextFormatter.blockStart(edit.textDocument, pos)
        const before = edit.getText(Math.max(bs, pos - 100), pos)
        // "[[Title]]" just closed: link it if one page has exactly that title
        const closed = before.match(/\[\[([^\[\]\n]+)\]\]$/)
        if (closed) {
            wikiPopup.close()
            const t = closed[1].trim().toLowerCase()
            const hits = box.page.app.pageList().filter(p => p.title.toLowerCase() === t)
            if (hits.length > 0)
                Qt.callLater(() => finishWiki(pos - closed[0].length, pos, hits[0]))
            return
        }
        const m = before.match(/\[\[([^\[\]\n]{0,80})$/)
        if (!m) {
            wikiPopup.close()
            wikiDismissed = -1
            return
        }
        const start = pos - m[0].length
        if (start === wikiDismissed)
            return
        wikiStart = start
        wikiPopup.query = m[1]
        if (!wikiPopup.opened) {
            wikiPopup.pages = box.page.app.pageList()
            wikiPopup.currentIndex = 0
            wikiPopup.open()
        }
    }
    // replaces [start, end) with a link to page p ({id, title}); p.create: make the page first
    function finishWiki(start, end, p) {
        wikiPopup.close()
        let id = p.id, title = p.title
        if (p.create) {
            id = box.page.app.createLinkedPage(p.title)
            if (!id)
                return
        }
        edit.remove(start, end)
        edit.cursorPosition = start
        insertLink(LinkHelper.itemUrl("page", id), title || i18n("Untitled"))
    }
    function pickWiki(i) {
        const items = wikiPopup.items
        if (i >= 0 && i < items.length)
            finishWiki(wikiStart, edit.cursorPosition, items[i])
    }

    QQC2.Popup {
        id: wikiPopup
        objectName: "wikiPopup"
        property string query: ""
        property var pages: []
        property int currentIndex: 0
        // best first: title starts with the query, then contains it, then matches by section; a "create" row last
        readonly property var items: {
            const q = query.trim().toLowerCase()
            const words = q.split(/\s+/).filter(w => w.length > 0)
            const scored = []
            for (const p of pages) {
                if (p.id === box.page.document.pageId)
                    continue
                const t = p.title.toLowerCase()
                const hay = t + " " + p.where.toLowerCase()
                if (!words.every(w => hay.indexOf(w) >= 0))
                    continue
                scored.push({ p: p, s: t === q ? 0 : t.startsWith(q) ? 1 : t.indexOf(q) >= 0 ? 2 : 3 })
            }
            scored.sort((a, b) => a.s - b.s)
            const out = scored.slice(0, 8).map(x => x.p)
            if (q.length > 0 && !pages.some(p => p.title.toLowerCase() === q) && box.page.app && box.page.app.currentSectionPath)
                out.push({ create: true, title: query.trim(), where: i18n("New page in this section") })
            return out
        }
        parent: edit
        x: Math.min(edit.cursorRectangle.x, Math.max(0, edit.width - width))
        y: edit.cursorRectangle.y + edit.cursorRectangle.height + 2
        width: Kirigami.Units.gridUnit * 18
        padding: 1
        focus: false
        modal: false
        closePolicy: QQC2.Popup.CloseOnPressOutside
        onItemsChanged: currentIndex = Math.min(currentIndex, Math.max(0, items.length - 1))
        onClosed: box.wikiStart = -1
        contentItem: ColumnLayout {
            spacing: 0
            Repeater {
                model: wikiPopup.items
                delegate: QQC2.ItemDelegate {
                    id: wikiRow
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    highlighted: index === wikiPopup.currentIndex
                    icon.source: Icons.get(modelData.create ? "document-new" : "text-x-generic"); icon.color: "transparent"
                    onClicked: box.pickWiki(index)
                    contentItem: ColumnLayout {
                        spacing: 0
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: wikiRow.modelData.create ? i18n("Create page “%1”", wikiRow.modelData.title)
                                                           : (wikiRow.modelData.title || i18n("Untitled"))
                            elide: Text.ElideRight
                            font.italic: !!wikiRow.modelData.create
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: wikiRow.modelData.where
                            font: Kirigami.Theme.smallFont
                            opacity: 0.7
                            elide: Text.ElideRight
                        }
                    }
                }
            }
            QQC2.Label {
                visible: wikiPopup.items.length === 0
                Layout.margins: Kirigami.Units.smallSpacing
                text: i18n("Type a page title…")
                opacity: 0.7
            }
        }
    }

    HoverHandler { id: hover }

    // find on page: highlight + navigation targets
    FindHighlighter {
        id: finder
        textDocument: edit.textDocument
        term: box.page.findVisible ? box.page.findTerm : ""
        color: Qt.alpha("#ffd400", 0.55)
        spellCheck: !box.page.readOnly && Spelling.enabled
        cursorPosition: edit.cursorPosition
        typing: edit.activeFocus
    }
    function findTargets() { return [{ edit: edit, highlighter: finder }] }

    // Selected (not editing): Delete removes the box, Escape deselects.
    Keys.onDeletePressed: remove()
    Keys.onEscapePressed: page.forceActiveFocus()

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        radius: 2
        border.width: box.activeFocus ? 2 : 1
        border.color: box.activeFocus
            ? Kirigami.Theme.highlightColor
            : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.3)
        visible: box.chrome
    }

    // Grab bar above the box: drag to move, click to select, right-click for the menu.
    Rectangle {
        id: bar
        HoverHandler { id: barHover }
        objectName: "grabBar"
        anchors.bottom: parent.top
        width: parent.width
        height: Kirigami.Units.largeSpacing + 2
        radius: 2
        visible: box.chrome
        color: dragger.active || box.activeFocus
            ? Kirigami.Theme.highlightColor
            : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.18)

        Row {
            anchors.centerIn: parent
            spacing: 3
            Repeater {
                model: 3
                Rectangle {
                    width: 3; height: 3; radius: 1.5
                    color: Kirigami.Theme.textColor
                    opacity: 0.6
                }
            }
        }

        DragHandler {
            id: dragger
            target: box
            cursorShape: Qt.SizeAllCursor
            xAxis.minimum: 0
            yAxis.minimum: 0
            onActiveChanged: {
                if (active)
                    return
                box.page.document.moveObject(box.objId, box.x, box.y)
                // the handler wrote x/y directly; re-attach them to the model
                box.x = Qt.binding(() => box.posX + box.resizeShift.x)
                box.y = Qt.binding(() => box.posY + box.resizeShift.y)
            }
        }
        TapHandler {
            acceptedButtons: Qt.LeftButton
            onTapped: box.forceActiveFocus()
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            // touch taps ignore acceptedButtons, so without this every tap opened the menu
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onTapped: boxMenu.popup()
        }
        // touch: long-press the bar for the box menu
        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onLongPressed: boxMenu.popup()
        }
    }

    QQC2.Menu {
        id: boxMenu
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Copy Link to Paragraph")
            icon.source: Icons.get("insert-link"); icon.color: "transparent"
            onTriggered: box.copyParagraphLink()
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Duplicate")
            icon.source: Icons.get("edit-copy"); icon.color: "transparent"
            onTriggered: box.page.document.duplicateObject(box.objId)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Bring to Front")
            icon.source: Icons.get("go-top"); icon.color: "transparent"
            onTriggered: box.page.document.bringToFront(box.objId)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Send to Back")
            icon.source: Icons.get("go-bottom"); icon.color: "transparent"
            onTriggered: box.page.document.sendToBack(box.objId)
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Delete Box")
            icon.source: Icons.get("edit-delete"); icon.color: "transparent"
            onTriggered: box.remove()
        }
    }

    // Right edge: drag to set a fixed width.
    MouseArea {
        id: resizer
        objectName: "resizeEdge"
        anchors.left: parent.right
        anchors.leftMargin: -width / 2
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Kirigami.Units.smallSpacing * 2
        visible: box.chrome
        cursorShape: Qt.SizeHorCursor
        property point start
        property real startWidth: 0
        onPressed: (mouse) => {
            start = mapToItem(box.parent, mouse.x, mouse.y)
            startWidth = box.width
            box.resizeStartW = box.width
            box.resizeStartH = box.height
            box.resizeWidth = box.width
            box.resizing = true
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            // along the box's own width, whichever way it's turned or however large it's drawn
            const p = mapToItem(box.parent, mouse.x, mouse.y)
            const d = box.page.alongTurn(box.objRot, p.x - start.x, p.y - start.y)
            box.resizeWidth = Math.max(box.minWidth, startWidth + d.x / box.scale)
        }
        // a grab taken over mid-drag (another handler, a touch) never sends released: drop the resize
        onCanceled: box.resizing = false
        onReleased: {
            if (box.objRot !== 0)
                box.page.document.resizeObjectAt(box.objId, box.resizeWidth, -1, box.x, box.y)
            else
                box.page.document.resizeObject(box.objId, box.resizeWidth)
            box.resizing = false
        }
    }

    TextEdit {
        id: edit
        objectName: "boxText"
        renderType: box.page.pageTextRender !== undefined ? box.page.pageTextRender : Text.NativeRendering
        x: box.pad
        y: box.pad
        width: box.width - 2 * box.pad
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.RichText
        selectByMouse: true
        persistentSelection: true
        // Settings ▸ Text: the default font (stored text only names a font or size that differs from it)
        font.family: box.page.app ? box.page.app.noteFamily : Kirigami.Theme.defaultFont.family
        font.pointSize: box.page.app ? box.page.app.noteSize : Kirigami.Theme.defaultFont.pointSize
        color: box.onPrintout ? "#1f1f1f" : Kirigami.Theme.textColor
        selectionColor: Kirigami.Theme.highlightColor
        selectedTextColor: Kirigami.Theme.highlightedTextColor

        Keys.onEscapePressed: {
            if (box.page.ribbon && box.page.ribbon.closeLists())
                return
            if (wikiPopup.opened) {
                box.wikiDismissed = box.wikiStart
                wikiPopup.close()
            } else {
                box.forceActiveFocus()
            }
        }
        // Ctrl+Shift+< is also Settings (StandardKey.Preferences): while typing it shrinks the text, as in OneNote
        Keys.onShortcutOverride: (event) => {
            if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier) && !(event.modifiers & Qt.AltModifier)
                    && [Qt.Key_Less, Qt.Key_Greater, Qt.Key_Comma, Qt.Key_Period].indexOf(event.key) >= 0)
                event.accepted = true
        }
        Keys.onPressed: (event) => {
            const ctrl = event.modifiers & Qt.ControlModifier
            const alt = event.modifiers & Qt.AltModifier
            const shift = event.modifiers & Qt.ShiftModifier
            if (wikiPopup.opened && !ctrl && !alt) {
                const n = wikiPopup.items.length
                if (event.key === Qt.Key_Down && n > 0) { wikiPopup.currentIndex = (wikiPopup.currentIndex + 1) % n; event.accepted = true; return }
                if (event.key === Qt.Key_Up && n > 0) { wikiPopup.currentIndex = (wikiPopup.currentIndex + n - 1) % n; event.accepted = true; return }
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) && n > 0) {
                    box.pickWiki(wikiPopup.currentIndex)
                    event.accepted = true
                    return
                }
            }
            // Tab / Shift+Tab in a list item: one level in or out (OneNote)
            if (!ctrl && !alt && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)
                    && TextFormatter.listKindAt(edit.textDocument, edit.cursorPosition) !== TextFormatter.NoList) {
                box.changeIndent(event.key === Qt.Key_Backtab || shift ? -1 : 1)
                event.accepted = true
                return
            }
            // typing (or Enter) right after a link starts plain text, it doesn't make the link longer
            if (!ctrl && !alt && event.text.length > 0) {
                const s = Math.min(edit.selectionStart, edit.selectionEnd), e = Math.max(edit.selectionStart, edit.selectionEnd)
                if (s === e ? TextFormatter.atLinkEnd(edit.textDocument, s)
                            // replacing a selection that starts on a link but runs past it
                            : TextFormatter.linkAt(edit.textDocument, s) !== TextFormatter.linkAt(edit.textDocument, e - 1))
                    box.breakLinkAt = s
            }
            if (!ctrl)
                return
            if (!alt && shift && event.key === Qt.Key_V) {
                box.pastePlain()
                event.accepted = true
                return
            }
            if (!alt && !shift && event.key === Qt.Key_V && !edit.canPaste && box.page.document.clipboardHasImage()) {
                event.accepted = box.page.pasteImage()
                return
            }
            // a dormer:// address copied as plain text (from a chat, another app): paste it as a named link
            if (!alt && !shift && event.key === Qt.Key_V && !box.page.readOnly) {
                const url = LinkHelper.clipboardLink()
                if (url.length > 0 && box.page.app) {
                    const name = box.page.app.linkName(url)
                    box.insertLink(url, edit.selectionStart !== edit.selectionEnd ? "" : name)
                    event.accepted = true
                    return
                }
            }
            let handled = true
            if (!alt && shift && (event.key === Qt.Key_Greater || event.key === Qt.Key_Period)) box.stepFontSize(1)
            else if (!alt && shift && (event.key === Qt.Key_Less || event.key === Qt.Key_Comma)) box.stepFontSize(-1)
            else if (!alt && event.key === Qt.Key_B) box.toggleFont("bold")
            else if (!alt && event.key === Qt.Key_I) box.toggleFont("italic")
            else if (!alt && !shift && event.key === Qt.Key_U) box.toggleFont("underline")
            else if (!alt && !shift && event.key === Qt.Key_L) box.setAlign("left")
            else if (!alt && !shift && event.key === Qt.Key_R) box.setAlign("right")
            else if (!alt && shift && event.key === Qt.Key_X) box.toggleFont("strikeout")
            else if (!alt && event.key === Qt.Key_1) box.checklistKey()
            else if (!alt && !shift && event.key >= Qt.Key_2 && event.key <= Qt.Key_9) box.tagKey(event.key - Qt.Key_2)
            else if (!alt && event.key === Qt.Key_Period) box.toggleList(TextFormatter.Bullets)
            else if (!alt && event.key === Qt.Key_Slash) box.toggleList(TextFormatter.Numbers)
            else if (!alt && event.key === Qt.Key_K) box.page.askLink(box)
            else if (alt && event.key >= Qt.Key_0 && event.key <= Qt.Key_3) box.setHeading(event.key - Qt.Key_0)
            else handled = false
            event.accepted = handled
        }

        onTextChanged: {
            if (box.breakLinkAt >= 0 && !box.applying) {
                const from = box.breakLinkAt
                box.breakLinkAt = -1
                if (edit.cursorPosition > from) {
                    box.applying = true
                    TextFormatter.clearLink(edit.textDocument, from, edit.cursorPosition)
                    box.applying = false
                }
            }
            box.applyPending()
            box.sync()
            if (edit.activeFocus && !box.loading)
                box.updateWiki()
        }
        onCursorPositionChanged: {
            if (wikiPopup.opened && (cursorPosition < box.wikiStart + 2))
                wikiPopup.close()
            // caret moved away without typing: drop the pending format
            if (box.pendingPos >= 0 && !box.applying && cursorPosition !== box.pendingPos && length === box.lengthAtPending)
                box.pending = {}, box.pendingPos = -1
        }
        onActiveFocusChanged: {
            if (!activeFocus)
                wikiPopup.close()
            if (activeFocus) {
                box.page.activeBox = box
                box.page.activeTable = null
            } else {
                box.dropIfEmpty()
            }
        }
        // Links: Ctrl+click opens; the pointer shows a hand over links.
        HoverHandler {
            cursorShape: edit.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor
        }
        TapHandler {
            acceptedModifiers: Qt.ControlModifier
            onTapped: (point) => {
                const link = edit.linkAt(point.position.x, point.position.y)
                if (link.length > 0)
                    box.openLink(link)
            }
        }
        // Right-click: clipboard, links, and a link to this paragraph
        TapHandler {
            acceptedButtons: Qt.RightButton
            // touch taps ignore acceptedButtons, so without this every tap opened the menu
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onTapped: (point) => {
                const pos = edit.positionAt(point.position.x, point.position.y)
                const lo = Math.min(edit.selectionStart, edit.selectionEnd), hi = Math.max(edit.selectionStart, edit.selectionEnd)
                if (lo === hi || pos < lo || pos > hi)
                    edit.cursorPosition = pos
                textMenu.link = edit.linkAt(point.position.x, point.position.y)
                textMenu.clipboardText = TextFormatter.clipboardHasText()
                const bad = box.page.readOnly ? ({}) : finder.misspelledAt(pos)
                textMenu.misspelled = bad
                textMenu.suggestions = bad.word ? Spelling.suggest(bad.word, 6) : []
                // OneNote: the formatting mini toolbar floats above the menu (not on old, read-only versions)
                if (!box.page.readOnly)
                    miniBar.show(edit, point.position.x, point.position.y)
                textMenu.popup()
            }
        }
        // hover text for links: where a link inside the library goes (an attached ToolTip kept a stale size when
        // its text changed while shown, cutting off the start)
        property string tipText: ""
        onHoveredLinkChanged: {
            linkTipPopup.close()
            tipText = hoveredLink.length > 0 ? i18n("%1 — Ctrl+click to open", box.linkTip(hoveredLink)) : ""
        }
        QQC2.ToolTip {
            id: linkTipPopup
            text: edit.tipText
            visible: edit.tipText.length > 0
            delay: Kirigami.Units.toolTipDelay
        }

        // Clicking a checklist box ticks it: Qt's text control does this natively (and fires textChanged).
    }

    // (passed through `textBox`: `box: box` would bind the bar's own property to itself)
    readonly property var textBox: box
    MiniFormatBar {
        id: miniBar
        box: textBox
    }
    QQC2.Menu {
        id: textMenu
        property string link: ""
        property bool clipboardText: false
        property var misspelled: ({})     // {word, start, end} under the pointer
        property var suggestions: []
        function fix(word) {
            const end = TextFormatter.replaceText(edit.textDocument, misspelled.start, misspelled.end, word)
            if (end >= 0)
                edit.cursorPosition = end
            box.sync()
        }
        // spelling: suggestions first, then add / ignore
        Instantiator {
            model: textMenu.misspelled.word ? (textMenu.suggestions.length > 0 ? textMenu.suggestions : [""]) : []
            delegate: QQC2.MenuItem {
                required property string modelData
                text: modelData || i18nc("@item:inmenu spelling", "No suggestions")
                enabled: modelData.length > 0
                font.bold: modelData.length > 0
                onTriggered: textMenu.fix(modelData)
            }
            onObjectAdded: (index, object) => textMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => textMenu.removeItem(object)
        }
        QQC2.MenuItem {
            visible: !!textMenu.misspelled.word
            height: visible ? implicitHeight : 0
            text: i18nc("@action:inmenu", "Add “%1” to Dictionary", textMenu.misspelled.word || "")
            icon.source: Icons.get("list-add"); icon.color: "transparent"
            onTriggered: Spelling.addToDictionary(textMenu.misspelled.word)
        }
        QQC2.MenuItem {
            visible: !!textMenu.misspelled.word
            height: visible ? implicitHeight : 0
            text: i18nc("@action:inmenu", "Ignore")
            icon.source: Icons.get("tools-check-spelling"); icon.color: "transparent"
            onTriggered: Spelling.ignore(textMenu.misspelled.word)
        }
        QQC2.MenuSeparator { visible: !!textMenu.misspelled.word; height: visible ? implicitHeight : 0 }
        onClosed: edit.forceActiveFocus()
        QQC2.MenuItem {
            visible: textMenu.link.length > 0
            height: visible ? implicitHeight : 0
            text: LinkHelper.isInternal(textMenu.link) ? i18nc("@action:inmenu", "Go to Linked Page") : i18nc("@action:inmenu", "Open Link")
            icon.source: Icons.get(LinkHelper.isInternal(textMenu.link) ? "go-jump" : "document-open-remote"); icon.color: "transparent"
            onTriggered: box.openLink(textMenu.link)
        }
        QQC2.MenuItem {
            visible: textMenu.link.length > 0
            height: visible ? implicitHeight : 0
            text: i18nc("@action:inmenu", "Copy Link Address")
            icon.source: Icons.get("edit-copy"); icon.color: "transparent"
            onTriggered: LinkHelper.copyLink(textMenu.link, "")
        }
        QQC2.MenuSeparator { visible: textMenu.link.length > 0; height: visible ? implicitHeight : 0 }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Cut")
            icon.source: Icons.get("edit-cut"); icon.color: "transparent"
            enabled: !box.page.readOnly && edit.selectedText.length > 0
            onTriggered: edit.cut()
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Copy")
            icon.source: Icons.get("edit-copy"); icon.color: "transparent"
            enabled: edit.selectedText.length > 0
            onTriggered: edit.copy()
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Paste")
            icon.source: Icons.get("edit-paste"); icon.color: "transparent"
            enabled: !box.page.readOnly && edit.canPaste
            onTriggered: edit.paste()
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Paste as Plain Text")
            icon.source: Icons.get("edit-paste-style"); icon.color: "transparent"
            enabled: !box.page.readOnly && textMenu.clipboardText
            onTriggered: box.pastePlain()
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: textMenu.link.length > 0 ? i18nc("@action:inmenu", "Edit Link…") : i18nc("@action:inmenu", "Link…")
            icon.source: Icons.get("insert-link"); icon.color: "transparent"
            enabled: !box.page.readOnly
            onTriggered: Qt.callLater(() => box.page.askLink(box))
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Copy Link to Paragraph")
            icon.source: Icons.get("link"); icon.color: "transparent"
            onTriggered: box.copyParagraphLink()
        }
    }

    Component.onCompleted: {
        TextBridge.setMarkdown(edit.textDocument, markdown)
        lastSynced = markdown
        loading = false
    }
    Component.onDestruction: {
        if (page.activeBox === box)
            page.activeBox = null
    }
}