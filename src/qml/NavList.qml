// SPDX-License-Identifier: GPL-3.0-or-later
// A titled vertical list of notebooks, sections or pages (tab and pane layouts).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Control {
    id: nav

    required property Library library
    property alias parentPath: listModel.parentPath
    property alias flatten: listModel.flatten
    // Pages with subpages get a fold arrow; these page ids are folded. Toggling asks the owner to update them.
    property alias collapsedIds: listModel.collapsedIds
    signal foldToggled(string nodeId)
    property string heading: ""
    property string currentPath: ""
    property string addText: ""
    property bool compact: false
    // A collapse button in the heading row (shown when collapseText is set).
    property string collapseText: ""
    property string collapseIcon: "sidebar-collapse-left"
    signal collapseRequested()
    // A sort button in the heading row (pages lists); `sortLabel` = the current sort ("" = manual order).
    property bool sortable: false
    property string sortLabel: ""
    signal sortRequested(var button)
    signal activated(string path)
    signal addRequested()
    signal contextRequested(string path)
    // Drag to reorder: `beforePath` is the item it was dropped above ("" = the end).
    property bool reorderable: false
    signal dropped(string path, string beforePath)

    property string dragPath: ""
    property string dropBefore: ""
    property real dropY: -1
    // Shared drag controller (Main.qml): drags leaving this list go to other panes, and this list can accept
    // sections/groups dropped onto a notebook row (acceptSections).
    property var dnd: null
    property string dragKind: "page"
    property bool acceptSections: false
    property bool pointerInside: true
    function contains_(scenePos) {
        const p = nav.mapFromItem(null, scenePos.x, scenePos.y)
        return p.x >= 0 && p.y >= 0 && p.x <= nav.width && p.y <= nav.height
    }
    function dropInfo(scenePos, kind, dragPath) {
        if (!visible || !acceptSections || kind !== "section" || !contains_(scenePos))
            return null
        const p = list.contentItem.mapFromItem(null, scenePos.x, scenePos.y)
        const idx = list.indexAt(Kirigami.Units.gridUnit, p.y)
        const it = idx >= 0 ? list.itemAtIndex(idx) : null
        if (!it || it.kind !== Library.Notebook || !nav.library.canMoveContainerItem(dragPath, it.path, Library.Into))
            return null
        return { owner: nav, path: it.path, where: Library.Into, label: it.name }
    }
    Component.onCompleted: if (dnd && acceptSections) dnd.register(nav)
    Component.onDestruction: if (dnd && acceptSections) dnd.unregister(nav)
    readonly property var dndHover: dnd && dnd.hover && dnd.hover.owner === nav ? dnd.hover : null

    function updateDrop(scenePos) {
        const p = list.contentItem.mapFromItem(null, scenePos.x, scenePos.y)
        let idx = list.indexAt(Kirigami.Units.gridUnit, p.y)
        if (idx < 0) {
            idx = p.y < 0 ? 0 : listModel.count
        } else {
            const it = list.itemAtIndex(idx)
            if (it && p.y > it.y + it.height / 2)
                idx += 1
        }
        nav.dropBefore = idx < listModel.count ? listModel.pathAt(idx) : ""
        const ref = list.itemAtIndex(Math.min(idx, listModel.count - 1))
        nav.dropY = !ref ? 0 : (idx < listModel.count ? ref.y : ref.y + ref.height)
    }

    padding: 0
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    background: Rectangle { color: Kirigami.Theme.backgroundColor }

    NodeListModel {
        id: listModel
        library: nav.library
    }

    contentItem: ColumnLayout {
        spacing: 0

        RowLayout {
            visible: nav.heading.length > 0 || nav.collapseText.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            Layout.topMargin: nav.collapseText.length > 0 ? Kirigami.Units.smallSpacing : Kirigami.Units.largeSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            spacing: 0
            Kirigami.Heading {
                Layout.fillWidth: true
                level: 5
                text: nav.heading
                opacity: 0.7
                elide: Text.ElideRight
            }
            QQC2.ToolButton {
                id: sortButton
                objectName: "sortPagesButton"
                visible: nav.sortable
                icon.source: Icons.get("view-sort-ascending"); icon.color: "transparent"
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Sort pages")
                checkable: true
                checked: nav.sortLabel.length > 0
                onClicked: { checked = Qt.binding(() => nav.sortLabel.length > 0); nav.sortRequested(sortButton) }
                QQC2.ToolTip.text: nav.sortLabel.length > 0 ? i18n("Sorted: %1", nav.sortLabel) : i18n("Sort pages")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
            QQC2.ToolButton {
                visible: nav.collapseText.length > 0
                icon.source: Icons.get(nav.collapseIcon); icon.color: "transparent"
                display: QQC2.AbstractButton.IconOnly
                text: nav.collapseText
                onClicked: nav.collapseRequested()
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
                model: listModel
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                currentIndex: listModel.indexOfPath(nav.currentPath)

                // drop position marker while dragging
                Rectangle {
                    parent: list.contentItem
                    visible: nav.dragPath.length > 0 && nav.dropY >= 0 && nav.pointerInside
                    y: nav.dropY - height / 2
                    z: 10
                    width: list.width
                    height: 2
                    color: Kirigami.Theme.highlightColor
                }

                delegate: QQC2.ItemDelegate {
                    id: item
                    required property string name
                    required property string path
                    required property string color
                    required property string iconName
                    required property bool coverOnly
                    required property int kind
                    required property int depth
                    required property int index
                    required property string nodeId
                    required property bool expandable
                    required property bool collapsed

                    width: ListView.view.width
                    highlighted: path === nav.currentPath || (nav.dndHover !== null && nav.dndHover.path === path)
                    leftPadding: Kirigami.Units.largeSpacing + depth * Kirigami.Units.gridUnit
                    // finger-sized rows on phones and tablets
                    topPadding: Kirigami.Settings.tabletMode ? Kirigami.Units.largeSpacing * 1.5 : undefined
                    bottomPadding: Kirigami.Settings.tabletMode ? Kirigami.Units.largeSpacing * 1.5 : undefined
                    text: name

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        // fold arrow for pages with subpages; the other pages keep the room so titles line up
                        QQC2.ToolButton {
                            id: foldButton
                            objectName: "foldButton"
                            visible: item.kind === Library.Page && listModel.nested
                            enabled: item.expandable
                            opacity: item.expandable ? 1 : 0
                            flat: true
                            padding: 0
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small + Kirigami.Units.smallSpacing * 2
                            Layout.preferredHeight: Layout.preferredWidth
                            icon.source: Icons.get(item.collapsed ? "arrow-right" : "arrow-down"); icon.color: "transparent"
                            icon.width: Kirigami.Units.iconSizes.small
                            icon.height: Kirigami.Units.iconSizes.small
                            display: QQC2.AbstractButton.IconOnly
                            text: item.collapsed ? i18n("Show subpages") : i18n("Hide subpages")
                            onClicked: nav.foldToggled(item.nodeId)
                            QQC2.ToolTip.text: text
                            QQC2.ToolTip.visible: hovered && item.expandable
                            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        }
                        Rectangle {
                            visible: item.kind === Library.Section
                            Layout.preferredWidth: Math.round(Kirigami.Units.smallSpacing * 1.75)
                            Layout.fillHeight: true
                            radius: width / 2
                            topRightRadius: Icons.oneNote ? 0 : radius
                            bottomRightRadius: Icons.oneNote ? 0 : radius
                            color: item.color.length > 0 ? item.color : Kirigami.Theme.highlightColor
                        }
                        Kirigami.Icon {
                            visible: item.kind !== Library.Page && !nav.compact
                            readonly property string coverUrl: Icons.cover(item.iconName, item.color, item.coverOnly)
                            source: coverUrl || Icons.get(item.iconName)
                            readonly property bool notebook: item.kind === Library.Notebook
                            isMask: notebook && item.color.length > 0 && !coverUrl
                            color: isMask ? item.color : "transparent"
                            Layout.preferredWidth: notebook ? Kirigami.Units.iconSizes.smallMedium : Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                        QQC2.Label {
                            text: item.name
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            font.bold: item.kind === Library.Notebook && item.highlighted
                            opacity: item.depth > 0 ? 0.85 : 1
                            color: item.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                    }
                    onClicked: nav.activated(path)
                    opacity: nav.dragPath === path ? 0.5 : 1
                    DragHandler {
                        id: dragger
                        enabled: nav.reorderable
                        target: null
                        // touch scrolls the list instead (reorder by touch: long-press → Move Up/Down)
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        grabPermissions: PointerHandler.CanTakeOverFromAnything
                        onActiveChanged: {
                            const pos = centroid.scenePosition
                            if (active) {
                                nav.dragPath = item.path
                                nav.pointerInside = true
                                nav.updateDrop(pos)
                                if (nav.dnd)
                                    nav.dnd.start(nav.dragKind, item.path, item.name, item.iconName, pos, nav)
                                return
                            }
                            const before = nav.dropBefore
                            const inside = nav.contains_(pos)
                            nav.dragPath = ""
                            nav.dropY = -1
                            if (!inside && nav.dnd) {
                                nav.dnd.finish(pos) // dropped on another pane (or nowhere)
                                return
                            }
                            if (nav.dnd)
                                nav.dnd.cancel()
                            if (before !== item.path)
                                nav.dropped(item.path, before)
                        }
                        onCentroidChanged: {
                            if (!active)
                                return
                            const pos = centroid.scenePosition
                            nav.pointerInside = nav.contains_(pos)
                            if (nav.pointerInside)
                                nav.updateDrop(pos)
                            if (nav.dnd)
                                nav.dnd.move(pos)
                        }
                    }
                    onPressAndHold: nav.contextRequested(path)
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        // touch taps ignore acceptedButtons, so without this every tap opened the menu
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                        onTapped: nav.contextRequested(item.path)
                    }
                }
            }
        }

        QQC2.ToolButton {
            visible: nav.addText.length > 0
            Layout.fillWidth: true
            icon.source: Icons.get("list-add"); icon.color: "transparent"
            text: nav.addText
            display: nav.compact ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
            onClicked: nav.addRequested()
        }
    }
}