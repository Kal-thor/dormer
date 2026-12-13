// SPDX-License-Identifier: GPL-3.0-or-later
// Coloured section tabs across the top of the page (tab layout).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Item {
    id: tabs

    required property Library library
    property alias notebookPath: tabModel.parentPath
    property string currentPath: ""
    readonly property color currentColor: {
        const i = tabModel.indexOfPath(currentPath)
        return i >= 0 && strip.itemAtIndex(i) ? strip.itemAtIndex(i).tabColor : Kirigami.Theme.highlightColor
    }
    signal activated(string path)
    signal addRequested()
    signal contextRequested(string path)
    // dragged within the strip: put `path` before/after `refPath` (Library.Before / After)
    signal movedNear(string path, string refPath, int where)
    property var dnd: null
    property bool pointerInside: true
    function contains_(scenePos) {
        const p = tabs.mapFromItem(null, scenePos.x, scenePos.y)
        return p.x >= 0 && p.y >= 0 && p.x <= tabs.width && p.y <= tabs.height
    }
    // drop target for pages: onto a tab = into that section
    function dropInfo(scenePos, kind, dragPath) {
        if (!visible || kind !== "page" || !contains_(scenePos))
            return null
        const p = strip.contentItem.mapFromItem(null, scenePos.x, scenePos.y)
        const idx = strip.indexAt(p.x, strip.height / 2)
        if (idx < 0)
            return null
        const path = tabModel.pathAt(idx)
        return { owner: tabs, path: path, where: Library.Into, label: "" }
    }
    Component.onCompleted: if (dnd) dnd.register(tabs)
    Component.onDestruction: if (dnd) dnd.unregister(tabs)
    readonly property var dndHover: dnd && dnd.hover && dnd.hover.owner === tabs ? dnd.hover : null
    property string dragPath: ""
    property int dropRow: -1
    property real dropX: -1

    function updateDrop(scenePos) {
        const p = strip.contentItem.mapFromItem(null, scenePos.x, scenePos.y)
        let idx = strip.indexAt(p.x, strip.height / 2)
        if (idx < 0)
            idx = p.x < 0 ? 0 : tabModel.count
        else {
            const it = strip.itemAtIndex(idx)
            if (it && p.x > it.x + it.width / 2)
                idx += 1
        }
        tabs.dropRow = idx
        const ref = strip.itemAtIndex(Math.min(idx, tabModel.count - 1))
        tabs.dropX = !ref ? 0 : (idx < tabModel.count ? ref.x - 1 : ref.x + ref.width + 1)
    }

    implicitHeight: Kirigami.Units.gridUnit * 2 + 3

    NodeListModel {
        sectionsOnly: true // sections inside groups show as "Group › Section" tabs
        id: tabModel
        library: tabs.library
    }

    RowLayout {
        anchors.fill: parent
        anchors.bottomMargin: 3
        spacing: 0

        ListView {
            id: strip
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumWidth: contentWidth
            orientation: ListView.Horizontal
            clip: true
            spacing: 2
            model: tabModel
            boundsBehavior: Flickable.StopAtBounds
            interactive: false

            Rectangle {
                parent: strip.contentItem
                visible: tabs.dragPath.length > 0 && tabs.dropX >= 0 && tabs.pointerInside
                x: tabs.dropX - width / 2
                z: 10
                width: 2
                height: strip.height
                color: Kirigami.Theme.highlightColor
            }

            delegate: QQC2.AbstractButton {
                id: tab
                required property string name
                required property string path
                required property string color
                required property int index
                readonly property color tabColor: color.length > 0 ? color : Kirigami.Theme.highlightColor
                readonly property bool current: path === tabs.currentPath

                height: ListView.view.height
                leftPadding: Kirigami.Units.largeSpacing * 1.5
                rightPadding: Kirigami.Units.largeSpacing * 1.5
                hoverEnabled: true
                text: name
                contentItem: QQC2.Label {
                    text: tab.text
                    font.bold: tab.current
                    verticalAlignment: Text.AlignVCenter
                    color: Kirigami.Theme.textColor
                }
                background: Rectangle {
                    radius: Kirigami.Units.cornerRadius
                    // square bottom corners: the tab joins the strip below
                    Rectangle {
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                        height: parent.radius
                        color: parent.color
                    }
                    color: Qt.alpha(tab.tabColor, tab.current || tab.dropTarget ? 0.55 : tab.hovered ? 0.35 : 0.2)
                    border.width: tab.dropTarget ? 1 : 0
                    border.color: Kirigami.Theme.highlightColor
                }
                readonly property bool dropTarget: tabs.dndHover !== null && tabs.dndHover.path === path
                onClicked: tabs.activated(path)
                opacity: tabs.dragPath === path ? 0.5 : 1
                DragHandler {
                    target: null
                    // touch scrolls the list instead (reorder by touch: long-press → Move Up/Down)
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                    grabPermissions: PointerHandler.CanTakeOverFromAnything
                    onActiveChanged: {
                        const pos = centroid.scenePosition
                        if (active) {
                            tabs.dragPath = tab.path
                            tabs.pointerInside = true
                            tabs.updateDrop(pos)
                            if (tabs.dnd)
                                tabs.dnd.start("section", tab.path, tab.name, "view-pim-notes", pos, tabs)
                            return
                        }
                        const to = tabs.dropRow
                        const inside = tabs.contains_(pos)
                        tabs.dragPath = ""
                        tabs.dropX = -1
                        if (!inside && tabs.dnd) {
                            tabs.dnd.finish(pos) // e.g. onto a notebook in the list
                            return
                        }
                        if (tabs.dnd)
                            tabs.dnd.cancel()
                        if (to < 0 || to === tab.index || to === tab.index + 1)
                            return
                        if (to < tabModel.count)
                            tabs.movedNear(tab.path, tabModel.pathAt(to), Library.Before)
                        else
                            tabs.movedNear(tab.path, tabModel.pathAt(tabModel.count - 1), Library.After)
                    }
                    onCentroidChanged: {
                        if (!active)
                            return
                        const pos = centroid.scenePosition
                        tabs.pointerInside = tabs.contains_(pos)
                        if (tabs.pointerInside)
                            tabs.updateDrop(pos)
                        if (tabs.dnd)
                            tabs.dnd.move(pos)
                    }
                }
                onPressAndHold: tabs.contextRequested(path)
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    // touch taps ignore acceptedButtons, so without this every tap opened the menu
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                    onTapped: tabs.contextRequested(tab.path)
                }
            }
        }

        QQC2.ToolButton {
            Layout.fillHeight: true
            icon.source: Icons.get("list-add"); icon.color: "transparent"
            onClicked: tabs.addRequested()
            QQC2.ToolTip.text: i18n("New section")
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        }
        Item { Layout.fillWidth: true }
    }

    // Strip in the current section's colour, joining the tabs to the page.
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 3
        color: tabs.currentColor
    }
}