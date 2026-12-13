// SPDX-License-Identifier: GPL-3.0-or-later
// History style "panel": a list of versions beside the page; click one to see it, Restore to bring it back.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Pane {
    id: panel
    required property var controller
    implicitWidth: Kirigami.Units.gridUnit * 17
    padding: 0
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false

    Kirigami.Separator { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        QQC2.ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                Kirigami.Heading { level: 4; text: i18n("Page history"); Layout.fillWidth: true; leftPadding: Kirigami.Units.smallSpacing }
                QQC2.ToolButton {
                    icon.source: Icons.get("dialog-close"); icon.color: "transparent"
                    display: QQC2.AbstractButton.IconOnly
                    text: i18n("Close history (Esc)")
                    onClicked: panel.controller.close()
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "historyList"
                clip: true
                // first row = the page as it is now
                model: [{ file: "", time: null }].concat(panel.controller.versions)
                currentIndex: {
                    const m = model
                    for (let i = 0; i < m.length; ++i)
                        if (m[i].file === panel.controller.file)
                            return i
                    return 0
                }
                section.property: "day"
                delegate: QQC2.ItemDelegate {
                    id: row
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    onClicked: panel.controller.select(modelData.file)
                    contentItem: ColumnLayout {
                        spacing: 0
                        QQC2.Label {
                            Layout.fillWidth: true
                            font.weight: Font.DemiBold
                            text: row.modelData.file === "" ? i18n("Current version") : panel.controller.label(row.modelData.time)
                            color: row.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: row.modelData.file !== ""
                            text: row.modelData.file === "" ? "" : panel.controller.summary(row.modelData)
                            elide: Text.ElideRight
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            font: Kirigami.Theme.smallFont
                            opacity: 0.75
                            color: row.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: panel.controller.versions.length === 0
                    icon.source: Icons.get("view-history"); icon.color: "transparent"
                    text: i18n("No older versions yet")
                    explanation: i18n("Dormer keeps a version of this page when you come back to edit it after a while.")
                }
            }
        }

        Kirigami.Separator { Layout.fillWidth: true }
        QQC2.Button {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            icon.source: Icons.get("edit-undo-history"); icon.color: "transparent"
            text: i18n("Restore This Version")
            enabled: panel.controller.file !== ""
            onClicked: panel.controller.restore()
        }
    }
}