// SPDX-License-Identifier: GPL-3.0-or-later
// Notebook → section → page tree (the "Tree" sidebar layout).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQml.Models
import org.kde.kirigami as Kirigami
import Dormer

QQC2.ScrollView {
    id: sidebar

    required property Library library
    signal activated(var index)
    signal contextRequested(string path)

    function select(index) {
        if (!index.valid)
            return
        tree.expandToIndex(index)
        tree.selectionModel.setCurrentIndex(index, ItemSelectionModel.ClearAndSelect)
        Qt.callLater(() => {
            const row = tree.rowAtIndex(index)
            if (row >= 0)
                tree.positionViewAtRow(row, TableView.Contain)
        })
    }
    function expandAll() {
        tree.expandRecursively()
    }

    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

    background: Rectangle {
        color: Kirigami.Theme.backgroundColor
    }

    TreeView {
        id: tree
        model: sidebar.library
        clip: true
        columnWidthProvider: () => tree.width
        selectionModel: ItemSelectionModel {}
        selectionBehavior: TableView.SelectRows
        boundsBehavior: Flickable.StopAtBounds

        Connections {
            target: sidebar.library
            function onModelReset() { tree.expandRecursively() }
        }

        delegate: QQC2.TreeViewDelegate {
            // Not "row": an id named like a delegate property shadows it, and the expand arrow then
            // toggled the wrong row (always the top notebook).
            id: rowItem
            required property string name
            required property int kind
            required property string iconName
            required property bool coverOnly
            required property string color

            implicitWidth: tree.width
            leftMargin: Kirigami.Units.smallSpacing

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing
                Rectangle {
                    visible: rowItem.kind === Library.Section || (rowItem.kind === Library.Group && rowItem.color.length > 0)
                    Layout.preferredWidth: Math.round(Kirigami.Units.smallSpacing * 1.75)
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    radius: width / 2
                    topRightRadius: Icons.oneNote ? 0 : radius
                    bottomRightRadius: Icons.oneNote ? 0 : radius
                    color: rowItem.color.length > 0 ? rowItem.color : Kirigami.Theme.highlightColor
                }
                Kirigami.Icon {
                    visible: rowItem.iconName.length > 0 // section groups without a chosen icon
                    readonly property string coverUrl: Icons.cover(rowItem.iconName, rowItem.color, rowItem.coverOnly)
                    source: coverUrl || Icons.get(rowItem.iconName)
                    readonly property bool notebook: rowItem.kind === Library.Notebook
                    isMask: notebook && rowItem.color.length > 0 && !coverUrl
                    color: isMask ? rowItem.color : "transparent"
                    Layout.preferredWidth: notebook ? Kirigami.Units.iconSizes.smallMedium : Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Layout.preferredWidth
                }
                QQC2.Label {
                    text: rowItem.name
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    font.bold: rowItem.kind === Library.Notebook
                    color: rowItem.highlighted || rowItem.selected ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                }
            }

            onClicked: sidebar.activated(tree.index(rowItem.row, 0))
            TapHandler {
                acceptedButtons: Qt.RightButton
                // touch taps ignore acceptedButtons, so without this every tap opened the menu
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                onTapped: sidebar.contextRequested(sidebar.library.pathAt(tree.index(rowItem.row, 0)))
            }
        }
    }
}