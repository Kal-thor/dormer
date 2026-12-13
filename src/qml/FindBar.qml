// SPDX-License-Identifier: GPL-3.0-or-later
// Find on this page: highlights every match; Enter / F3 for the next one, Shift+Enter for the previous.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.ToolBar {
    id: bar
    property string term
    property int count: 0
    property int current: -1
    signal termEdited(string term)
    signal next()
    signal previous()
    signal closed()
    signal searchEverywhere(string term)
    function focusField() {
        field.forceActiveFocus()
        field.selectAll()
    }
    position: QQC2.ToolBar.Header

    RowLayout {
        anchors.fill: parent
        Kirigami.SearchField {
            id: field
            objectName: "findField"
            Layout.preferredWidth: Kirigami.Units.gridUnit * 16
            placeholderText: i18n("Find on this page…")
            text: bar.term
            autoAccept: false
            onTextEdited: bar.termEdited(text)
            onAccepted: bar.next()
            Keys.onEscapePressed: bar.closed()
            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ShiftModifier)) {
                    bar.previous()
                    event.accepted = true
                }
            }
        }
        QQC2.Label {
            objectName: "findCount"
            text: bar.term.length === 0 ? ""
                : bar.count === 0 ? i18n("No matches")
                : bar.current >= 0 ? i18nc("match %1 of %2", "%1 of %2", bar.current + 1, bar.count)
                : i18np("%1 match", "%1 matches", bar.count)
            opacity: 0.75
        }
        QQC2.ToolButton {
            icon.source: Icons.get("go-up"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Previous match (Shift+F3)")
            enabled: bar.count > 0
            focusPolicy: Qt.NoFocus
            onClicked: bar.previous()
            QQC2.ToolTip.text: text
            QQC2.ToolTip.visible: hovered
        }
        QQC2.ToolButton {
            icon.source: Icons.get("go-down"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Next match (F3)")
            enabled: bar.count > 0
            focusPolicy: Qt.NoFocus
            onClicked: bar.next()
            QQC2.ToolTip.text: text
            QQC2.ToolTip.visible: hovered
        }
        QQC2.ToolButton {
            icon.source: Icons.get("search"); icon.color: "transparent"
            text: i18n("All notebooks")
            enabled: bar.term.length > 0
            focusPolicy: Qt.NoFocus
            onClicked: bar.searchEverywhere(bar.term)
            QQC2.ToolTip.text: i18n("Search every notebook for this (Ctrl+E)")
            QQC2.ToolTip.visible: hovered
        }
        Item { Layout.fillWidth: true }
        QQC2.ToolButton {
            icon.source: Icons.get("dialog-close"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Close (Esc)")
            focusPolicy: Qt.NoFocus
            onClicked: bar.closed()
        }
    }
}