// SPDX-License-Identifier: GPL-3.0-or-later
// Notebooks with their section groups and sections folding out underneath (two-pane layout).
// Pages live in the pane to the right. Sections and groups can be dragged anywhere in the tree, pages can be
// dropped onto a section (see the drag controller `dnd` in Main.qml).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Control {
    id: tree

    required property Library library
    required property var dnd
    property string currentNotebookPath: ""
    property string currentSectionPath: ""
    // Which notebooks and groups are unfolded: a JSON list of paths, so it can live in Settings.
    property string expandedJson: "[]"
    property string collapseText: ""
    // the phone layout names the pane in the window header instead
    property bool showHeading: true
    signal sectionActivated(string path)
    signal contextRequested(string path)
    signal addNotebookRequested()
    signal addSectionRequested(string containerPath)
    signal addGroupRequested(string containerPath)
    signal collapseRequested()

    readonly property var expanded: { try { return JSON.parse(expandedJson) } catch (e) { return [] } }
    function isExpanded(path) { return expanded.indexOf(path) >= 0 }
    function setExpanded(path, on) {
        if (on === isExpanded(path))
            return
        let e = expanded.filter(p => p !== path)
        if (on)
            e.push(path)
        expandedJson = JSON.stringify(e)
    }
    // the section you're working in is always visible: unfold its notebook and groups
    function revealCurrent() {
        let idx = library.indexForPath(currentSectionPath)
        for (idx = idx.parent; idx.valid; idx = idx.parent)
            setExpanded(library.pathAt(idx), true)
        if (currentNotebookPath.length > 0)
            setExpanded(currentNotebookPath, true)
    }
    onCurrentSectionPathChanged: revealCurrent()
    onCurrentNotebookPathChanged: revealCurrent()

    // ---- drop target (asked by dnd while something is dragged) ----
    // Returns {owner, path, where, y, h} or null. where: Library.Before / After / Into.
    function dropInfo(scenePos, kind, dragPath) {
        if (!visible)
            return null
        const local = list.mapFromItem(null, scenePos.x, scenePos.y)
        if (local.x < 0 || local.x > list.width || local.y < 0 || local.y > list.height)
            return null
        const p = list.contentItem.mapFromItem(null, scenePos.x, scenePos.y)
        const idx = list.indexAt(Kirigami.Units.gridUnit, p.y)
        const it = idx >= 0 ? list.itemAtIndex(idx) : null
        if (!it) {
            hoverExpand.arm("")
            return null
        }
        const frac = (p.y - it.y) / it.height
        let where = -1
        if (kind === "notebook") {
            // notebooks are only reordered among themselves
            if (it.kind !== Library.Notebook)
                return null
            where = frac < 0.5 ? Library.Before : Library.After
            if (!library.canMoveContainerItem(dragPath, it.path, where))
                return null
            hoverExpand.arm("")
            return { owner: tree, path: it.path, where: where, y: it.y, h: it.height, label: it.name }
        }
        if (kind === "page") {
            if (it.kind !== Library.Section) {
                hoverExpand.arm(it.expandable && !it.open ? it.path : "")
                return null
            }
            where = Library.Into
        } else {
            if (it.kind === Library.Notebook)
                where = Library.Into
            else if (it.kind === Library.Group)
                where = frac < 0.25 ? Library.Before : frac > 0.75 ? Library.After : Library.Into
            else
                where = frac < 0.5 ? Library.Before : Library.After
            if (!library.canMoveContainerItem(dragPath, it.path, where)) {
                hoverExpand.arm("")
                return null
            }
        }
        hoverExpand.arm(it.expandable && !it.open && (where === Library.Into || kind === "page") ? it.path : "")
        return { owner: tree, path: it.path, where: where, y: it.y, h: it.height, label: it.name }
    }
    Component.onCompleted: dnd.register(tree)
    Component.onDestruction: dnd.unregister(tree)
    readonly property var hover: dnd.hover && dnd.hover.owner === tree ? dnd.hover : null

    // hovering a folded notebook/group while dragging unfolds it
    Timer {
        id: hoverExpand
        property string path: ""
        interval: 700
        function arm(p) {
            if (p === path)
                return
            path = p
            if (p.length > 0)
                restart()
            else
                stop()
        }
        onTriggered: if (tree.dnd.active && path.length > 0) tree.setExpanded(path, true)
    }

    padding: 0
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    background: Rectangle { color: Kirigami.Theme.backgroundColor }

    NodeListModel {
        id: model
        library: tree.library
        structure: true
        expandedPaths: tree.expanded
    }

    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            visible: tree.showHeading || tree.collapseText.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            Kirigami.Heading { Layout.fillWidth: true; level: 5; text: i18n("Notebooks"); opacity: 0.7 }
            QQC2.ToolButton {
                visible: tree.collapseText.length > 0
                icon.source: Icons.get("sidebar-collapse-left"); icon.color: "transparent"
                display: QQC2.AbstractButton.IconOnly
                text: tree.collapseText
                onClicked: tree.collapseRequested()
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            ListView {
                id: list
                objectName: "notebookTree"
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: model

                // drop marker: a line between rows (before/after)
                Rectangle {
                    parent: list.contentItem
                    z: 10
                    visible: tree.hover !== null && tree.hover.where !== Library.Into
                    x: Kirigami.Units.largeSpacing
                    width: list.width - x
                    height: 2
                    y: !tree.hover ? 0 : (tree.hover.where === Library.Before ? tree.hover.y : tree.hover.y + tree.hover.h) - 1
                    color: Kirigami.Theme.highlightColor
                }

                delegate: QQC2.ItemDelegate {
                    id: row
                    required property string name
                    required property string path
                    required property string color
                    required property string iconName
                    required property bool coverOnly
                    required property int kind
                    required property int depth
                    required property bool expandable
                    readonly property bool open: expandable && tree.isExpanded(path)
                    readonly property bool dropInto: tree.hover !== null && tree.hover.path === path && tree.hover.where === Library.Into
                    width: ListView.view.width
                    leftPadding: Kirigami.Units.smallSpacing + depth * Kirigami.Units.gridUnit
                    // finger-sized rows on phones and tablets
                    topPadding: Kirigami.Settings.tabletMode ? Kirigami.Units.largeSpacing * 1.5 : undefined
                    bottomPadding: Kirigami.Settings.tabletMode ? Kirigami.Units.largeSpacing * 1.5 : undefined
                    highlighted: kind === Library.Section && path === tree.currentSectionPath
                    opacity: tree.dnd.active && tree.dnd.path === path ? 0.45 : 1
                    background: Rectangle {
                        color: row.dropInto ? Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
                             : row.highlighted ? Kirigami.Theme.highlightColor
                             : row.hovered ? Qt.alpha(Kirigami.Theme.hoverColor, 0.25) : "transparent"
                        border.width: row.dropInto ? 1 : 0
                        border.color: Kirigami.Theme.highlightColor
                        radius: Kirigami.Units.cornerRadius
                    }

                    onClicked: {
                        if (expandable)
                            tree.setExpanded(path, !open)
                        else
                            tree.sectionActivated(path)
                    }
                    onPressAndHold: tree.contextRequested(path)
                    TapHandler { acceptedButtons: Qt.RightButton; acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus; onTapped: tree.contextRequested(row.path) }

                    // a model reset under an active drag would strand it: give up cleanly instead
                    Component.onDestruction: if (rowDrag.active) tree.dnd.cancel()
                    // notebooks, groups and sections can all be dragged
                    DragHandler {
                        id: rowDrag
                        target: null
                        // touch scrolls the list instead (reorder by touch: long-press → Move Up/Down)
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        grabPermissions: PointerHandler.CanTakeOverFromAnything
                        onActiveChanged: {
                            if (active)
                                tree.dnd.start(row.kind === Library.Notebook ? "notebook" : "section", row.path, row.name,
                                               row.kind === Library.Group ? "folder" : row.iconName, centroid.scenePosition)
                            else
                                tree.dnd.finish(centroid.scenePosition)
                        }
                        onCentroidChanged: if (active) tree.dnd.move(centroid.scenePosition)
                    }

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        Kirigami.Icon {
                            source: Icons.get(row.open ? "arrow-down" : "arrow-right")
                            visible: row.expandable
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            opacity: 0.7
                        }
                        Item {
                            visible: !row.expandable
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        }
                        Rectangle {
                            // sections always; section groups only once given a colour (right-click → Section Group Color…)
                            visible: row.kind === Library.Section || (row.kind === Library.Group && row.color.length > 0)
                            Layout.preferredWidth: Math.round(Kirigami.Units.smallSpacing * 1.75)
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            radius: width / 2
                            topRightRadius: Icons.oneNote ? 0 : radius
                            bottomRightRadius: Icons.oneNote ? 0 : radius
                            color: row.color.length > 0 ? row.color : Kirigami.Theme.highlightColor
                        }
                        Kirigami.Icon {
                            // section groups: no icon unless one was picked (right-click → Section Group Icon…)
                            visible: row.kind !== Library.Section && row.iconName.length > 0
                            readonly property string coverUrl: Icons.cover(row.iconName, row.color, row.coverOnly)
                            source: coverUrl || Icons.get(row.iconName)
                            readonly property bool notebook: row.kind === Library.Notebook
                            isMask: (notebook || row.kind === Library.Group) && row.color.length > 0 && !coverUrl
                            color: isMask ? row.color : "transparent"
                            Layout.preferredWidth: notebook ? Kirigami.Units.iconSizes.smallMedium : Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: row.name
                            elide: Text.ElideRight
                            font.bold: row.kind === Library.Notebook && row.path === tree.currentNotebookPath
                            color: row.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        // add a section or group inside this notebook/group
                        QQC2.ToolButton {
                            visible: row.expandable
                            opacity: row.hovered || addMenu.visible ? 1 : 0 // stays in the layout: no row height jump
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            Layout.preferredWidth: Layout.preferredHeight
                            padding: 0
                            icon.source: Icons.get("list-add"); icon.color: "transparent"
                            display: QQC2.AbstractButton.IconOnly
                            text: i18n("Add to %1", row.name)
                            onClicked: addMenu.popup()
                            QQC2.ToolTip.text: text
                            QQC2.ToolTip.visible: hovered
                            QQC2.Menu {
                                id: addMenu
                                QQC2.MenuItem {
                                    text: i18nc("@action:inmenu", "New Section…")
                                    icon.source: Icons.get("view-pim-notes"); icon.color: "transparent"
                                    onTriggered: { tree.setExpanded(row.path, true); tree.addSectionRequested(row.path) }
                                }
                                QQC2.MenuItem {
                                    text: i18nc("@action:inmenu", "New Section Group…")
                                    icon.source: Icons.get("folder-new"); icon.color: "transparent"
                                    onTriggered: { tree.setExpanded(row.path, true); tree.addGroupRequested(row.path) }
                                }
                            }
                        }
                    }
                }
            }
        }

        // pinned to the bottom of the pane, like "+ Page" in the pages list
        QQC2.ToolButton {
            objectName: "addNotebookButton"
            Layout.fillWidth: true
            icon.source: Icons.get("list-add"); icon.color: "transparent"
            text: i18n("Notebook")
            onClicked: tree.addNotebookRequested()
        }
    }
}