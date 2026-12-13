// SPDX-License-Identifier: GPL-3.0-or-later
// Tidy Notebook: pictures and files in the notebook's _assets that no page uses any more, shown as thumbnails.
// The ticked ones go to the notebook's trash as one item (Trash… can restore them or erase them for good).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Kirigami.Dialog {
    id: dlg
    required property var library
    property string notebookPath: ""
    property var alsoUsed: []          // the open page's pictures, undo steps included
    signal tidied(int count, real bytes)

    title: i18nc("@title:dialog", "Tidy “%1”", library.nameAt(library.indexForPath(notebookPath)))
    standardButtons: Kirigami.Dialog.NoButton
    preferredWidth: Kirigami.Units.gridUnit * 34
    preferredHeight: Kirigami.Units.gridUnit * 30
    padding: Kirigami.Units.largeSpacing

    property var scan: ({ files: [], size: 0, keptCount: 0, keptSize: 0 })
    property var unticked: ({})       // name -> true
    readonly property var chosen: (scan.files || []).filter(f => !unticked[f.name])
    readonly property real chosenSize: chosen.reduce((a, f) => a + f.size, 0)

    function refresh() {
        scan = library.unusedAssets(notebookPath, alsoUsed)
        unticked = {}
    }
    onOpened: refresh()

    function sizeText(bytes) {
        if (bytes < 1024) return i18nc("bytes", "%1 B", bytes)
        if (bytes < 1024 * 1024) return i18nc("kilobytes", "%1 KB", Math.round(bytes / 1024))
        return i18nc("megabytes", "%1 MB", (bytes / 1024 / 1024).toFixed(1))
    }

    customFooterActions: [
        Kirigami.Action {
            text: i18n("Cancel")
            icon.source: Icons.get("dialog-cancel"); icon.color: "transparent"
            onTriggered: dlg.close()
        },
        Kirigami.Action {
            text: dlg.chosen.length > 0 ? i18np("Move %1 File to Trash", "Move %1 Files to Trash", dlg.chosen.length)
                                       : i18n("Move to Trash")
            icon.source: Icons.get("user-trash"); icon.color: "transparent"
            enabled: dlg.chosen.length > 0
            onTriggered: {
                const n = dlg.chosen.length, bytes = dlg.chosenSize
                const item = dlg.library.tidyAssets(dlg.notebookPath, dlg.chosen.map(f => f.name), dlg.alsoUsed)
                dlg.close()
                if (item.length > 0)
                    dlg.tidied(n, bytes)
            }
        }
    ]

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: (dlg.scan.files || []).length === 0
                ? i18n("Nothing to tidy: every picture and file in this notebook is used on a page.")
                : i18np("%1 picture or file isn't used on any page any more (%2). Untick anything you want to keep.",
                        "%1 pictures and files aren't used on any page any more (%2). Untick anything you want to keep.",
                        dlg.scan.files.length, dlg.sizeText(dlg.scan.size))
        }

        GridView {
            id: grid
            objectName: "tidyGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: Kirigami.Units.gridUnit * 8
            visible: count > 0
            clip: true
            model: dlg.scan.files || []
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 7))))
            cellHeight: Kirigami.Units.gridUnit * 8
            QQC2.ScrollBar.vertical: QQC2.ScrollBar {}
            delegate: QQC2.ItemDelegate {
                id: cell
                required property var modelData
                readonly property bool ticked: !dlg.unticked[modelData.name]
                width: grid.cellWidth - Kirigami.Units.smallSpacing
                height: grid.cellHeight - Kirigami.Units.smallSpacing
                onClicked: {
                    const u = Object.assign({}, dlg.unticked)
                    if (ticked) u[modelData.name] = true
                    else delete u[modelData.name]
                    dlg.unticked = u
                }
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: modelData.name + "\n" + dlg.sizeText(modelData.size)
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Image {
                            anchors.fill: parent
                            visible: cell.modelData.image
                            source: cell.modelData.image ? "file://" + cell.modelData.path : ""
                            sourceSize.width: 256
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            opacity: cell.ticked ? 1 : 0.35
                        }
                        Kirigami.Icon {
                            anchors.centerIn: parent
                            visible: !cell.modelData.image
                            width: Kirigami.Units.iconSizes.huge
                            height: width
                            source: Icons.get(cell.modelData.name.toLowerCase().endsWith(".pdf") ? "application-pdf" : "text-x-generic")
                            opacity: cell.ticked ? 1 : 0.35
                        }
                        QQC2.CheckBox {
                            anchors { right: parent.right; top: parent.top }
                            checked: cell.ticked
                            focusPolicy: Qt.NoFocus
                            onClicked: cell.clicked()
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: dlg.sizeText(cell.modelData.size)
                        font: Kirigami.Theme.smallFont
                        opacity: 0.7
                    }
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            visible: dlg.scan.keptCount > 0
            wrapMode: Text.Wrap
            opacity: 0.7
            font: Kirigami.Theme.smallFont
            text: i18np("1 more (%2) stays: a deleted page in the trash or an older page version still uses it.",
                        "%1 more (%2) stay: deleted pages in the trash or older page versions still use them.",
                        dlg.scan.keptCount, dlg.sizeText(dlg.scan.keptSize))
        }
        QQC2.Label {
            Layout.fillWidth: true
            visible: (dlg.scan.files || []).length > 0
            wrapMode: Text.Wrap
            opacity: 0.7
            font: Kirigami.Theme.smallFont
            text: i18n("They go to this notebook's trash as one item. Trash… can put them back, or erase them for good.")
        }
    }
}