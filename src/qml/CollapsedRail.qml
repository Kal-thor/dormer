// SPDX-License-Identifier: GPL-3.0-or-later
// A collapsed sidebar pane: a thin strip with an expand button and the current item's name written sideways.
// Clicking anywhere on it brings the pane back.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Control {
    id: rail
    property string text: ""
    property bool showText: true
    property string toolTip: ""
    property color accent: "transparent"
    signal expandRequested()

    implicitWidth: Kirigami.Units.iconSizes.medium + Kirigami.Units.smallSpacing * 2
    padding: 0
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    background: Rectangle {
        color: hover.hovered ? Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.hoverColor, 0.15))
                             : Kirigami.Theme.backgroundColor
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: rail.expandRequested() }

    QQC2.ToolTip.visible: hover.hovered
    QQC2.ToolTip.text: rail.toolTip
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

    contentItem: Item {
        QQC2.ToolButton {
            id: btn
            anchors { top: parent.top; horizontalCenter: parent.horizontalCenter; topMargin: Kirigami.Units.smallSpacing }
            icon.source: Icons.get("sidebar-expand-left"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: rail.toolTip
            onClicked: rail.expandRequested()
        }
        Rectangle {
            anchors { top: btn.bottom; horizontalCenter: parent.horizontalCenter; topMargin: Kirigami.Units.smallSpacing }
            width: 4; height: Kirigami.Units.gridUnit
            radius: 2
            color: rail.accent
            visible: rail.accent.a > 0
        }
        QQC2.Label {
            // reads top to bottom, like a book spine
            anchors.centerIn: undefined
            x: (parent.width + height) / 2
            y: btn.y + btn.height + Kirigami.Units.gridUnit * 1.5
            width: Math.max(0, parent.height - y - Kirigami.Units.largeSpacing)
            rotation: 90
            transformOrigin: Item.TopLeft
            text: rail.text
            visible: rail.showText
            elide: Text.ElideRight
            opacity: 0.8
            font.weight: Font.DemiBold
        }
    }
}