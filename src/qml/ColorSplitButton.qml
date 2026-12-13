// SPDX-License-Identifier: GPL-3.0-or-later
// Ribbon split button for font colour / highlight: the left part applies the last colour picked (shown as a bar
// under the icon), the arrow opens swatches. The swatch popup never takes focus, so the selection in the text box
// stays put while picking.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Dialogs
import org.kde.kirigami as Kirigami

RowLayout {
    id: split
    property string iconName
    property string text
    property string tip
    property string current: ""        // last picked colour, "" = none/automatic
    property var colors: []            // [{color, label}]
    property string noneLabel: ""      // the "no colour" entry: Automatic / No Highlight
    property string noneIcon: "edit-clear"
    property bool active: true         // a text box is being edited
    signal picked(string color)        // "" = none

    spacing: 0
    function choose(c) {
        popup.close()
        split.current = c
        split.picked(c)
    }

    QQC2.ToolButton {
        id: main
        objectName: split.objectName + "Apply"
        focusPolicy: Qt.NoFocus
        enabled: split.active
        icon.source: Icons.get(split.iconName); icon.color: "transparent"
        display: QQC2.AbstractButton.IconOnly
        text: split.text
        QQC2.ToolTip.text: split.current ? split.tip : split.tip
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        onClicked: split.picked(split.current)
        // the colour the button applies
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Math.round(Kirigami.Units.smallSpacing * 0.75)
            width: Kirigami.Units.iconSizes.small
            height: Math.max(3, Math.round(Kirigami.Units.smallSpacing * 0.8))
            radius: 1
            color: split.current || "transparent"
            border.width: split.current ? 0 : 1
            border.color: Kirigami.Theme.disabledTextColor
            opacity: main.enabled ? 1 : 0.4
        }
    }
    QQC2.ToolButton {
        id: arrow
        objectName: split.objectName + "Menu"
        focusPolicy: Qt.NoFocus
        enabled: split.active || popup.visible
        icon.source: Icons.get("arrow-down"); icon.color: "transparent"
        icon.width: Kirigami.Units.iconSizes.small / 2 + 2
        icon.height: Kirigami.Units.iconSizes.small / 2 + 2
        display: QQC2.AbstractButton.IconOnly
        text: i18n("More colours for %1", split.text)
        Layout.preferredWidth: Kirigami.Units.gridUnit * 0.9
        checkable: true
        checked: popup.visible
        onClicked: popup.visible ? popup.close() : popup.open()
        QQC2.ToolTip.text: split.tip
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }

    QQC2.Popup {
        id: popup
        parent: main
        y: main.height
        focus: false
        margins: Kirigami.Units.smallSpacing // stays inside the window
        padding: Kirigami.Units.smallSpacing
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent
        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.ToolButton {
                objectName: split.objectName + "None"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                icon.source: Icons.get(split.noneIcon); icon.color: "transparent"
                text: split.noneLabel
                display: QQC2.AbstractButton.TextBesideIcon
                onClicked: split.choose("")
            }
            GridLayout {
                columns: 5
                columnSpacing: Kirigami.Units.smallSpacing
                rowSpacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: split.colors
                    delegate: QQC2.ToolButton {
                        required property var modelData
                        objectName: "swatch:" + modelData.color
                        focusPolicy: Qt.NoFocus
                        contentItem: Item {}
                        implicitWidth: Kirigami.Units.gridUnit * 1.4
                        implicitHeight: implicitWidth
                        onClicked: split.choose(modelData.color)
                        QQC2.ToolTip.text: modelData.label
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        background: Rectangle {
                            radius: Kirigami.Units.cornerRadius
                            color: parent.modelData.color
                            border.width: parent.hovered || split.current.toLowerCase() === parent.modelData.color.toLowerCase() ? 2 : 1
                            border.color: parent.hovered ? Kirigami.Theme.highlightColor
                                        : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.35)
                        }
                    }
                }
            }
            QQC2.ToolButton {
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                icon.source: Icons.get("color-picker"); icon.color: "transparent"
                text: i18n("More Colours…")
                display: QQC2.AbstractButton.TextBesideIcon
                onClicked: {
                    popup.close()
                    customDialog.selectedColor = split.current || "#6a3fb5"
                    customDialog.open()
                }
            }
        }
    }
    ColorDialog {
        id: customDialog
        title: split.text
        // "#aarrggbb" when it carries alpha: text colours are opaque
        onAccepted: {
            const s = selectedColor.toString()
            split.choose(s.length === 9 ? "#" + s.substring(3) : s)
        }
    }
}