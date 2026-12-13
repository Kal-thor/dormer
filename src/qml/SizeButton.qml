// SPDX-License-Identifier: GPL-3.0-or-later
// Ribbon font size: shows the size at the caret; the list has Default and the usual sizes. Never takes focus.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.ToolButton {
    id: sizeButton
    property real size: 0              // at the caret, points; 0 = default
    property bool active: true
    signal picked(real size)           // 0 = default
    readonly property var sizes: [8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72]

    focusPolicy: Qt.NoFocus
    enabled: active || popup.visible
    checkable: true
    checked: popup.visible
    Layout.preferredWidth: Kirigami.Units.gridUnit * 3.2
    // not `text`: the desktop style's ToolButton background paints `text` itself, under our own label (a ghost copy)
    readonly property string label: size > 0 ? String(Math.round(size * 10) / 10) : i18nc("@item default font size, short", "Auto")
    Accessible.name: label
    readonly property string tip: i18n("Font size")   // the command palette's name for it
    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            Layout.fillWidth: true
            text: sizeButton.label
            horizontalAlignment: Text.AlignHCenter
            opacity: sizeButton.enabled ? 1 : 0.5
        }
        Kirigami.Icon {
            source: Icons.get("arrow-down")
            implicitWidth: Kirigami.Units.iconSizes.small / 2 + 2
            implicitHeight: implicitWidth
        }
    }
    onClicked: popup.visible ? popup.close() : popup.open()
    QQC2.ToolTip.text: i18n("Font size")
    QQC2.ToolTip.visible: hovered
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

    QQC2.Popup {
        id: popup
        y: sizeButton.height
        focus: false
        margins: Kirigami.Units.smallSpacing // stays inside the window
        padding: Kirigami.Units.smallSpacing
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent
        contentItem: ColumnLayout {
            spacing: 0
            QQC2.ItemDelegate {
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                text: i18n("Default size")
                highlighted: sizeButton.size === 0
                onClicked: { popup.close(); sizeButton.picked(0) }
            }
            GridLayout {
                columns: 5
                columnSpacing: 0
                rowSpacing: 0
                Repeater {
                    model: sizeButton.sizes
                    QQC2.ItemDelegate {
                        required property int modelData
                        focusPolicy: Qt.NoFocus
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.4
                        text: modelData
                        highlighted: Math.round(sizeButton.size) === modelData
                        onClicked: { popup.close(); sizeButton.picked(modelData) }
                    }
                }
            }
        }
    }
}