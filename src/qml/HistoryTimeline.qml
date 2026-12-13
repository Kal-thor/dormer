// SPDX-License-Identifier: GPL-3.0-or-later
// History style "timeline": a slider above the page, oldest on the left, now on the right.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.ToolBar {
    id: bar
    required property var controller
    position: QQC2.ToolBar.Header
    // oldest first, current page last
    readonly property var stops: panelStops()
    function panelStops() {
        let s = controller.versions.slice().reverse()
        s.push({ file: "", time: null })
        return s
    }
    readonly property int at: {
        for (let i = 0; i < stops.length; ++i)
            if (stops[i].file === controller.file)
                return i
        return stops.length - 1
    }
    function go(i) {
        i = Math.max(0, Math.min(stops.length - 1, i))
        controller.select(stops[i].file)
    }

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing
        Kirigami.Icon { source: Icons.get("view-history"); implicitWidth: Kirigami.Units.iconSizes.small; implicitHeight: implicitWidth }
        QQC2.ToolButton {
            icon.source: Icons.get("go-previous"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Older version")
            enabled: bar.at > 0
            onClicked: bar.go(bar.at - 1)
        }
        QQC2.Slider {
            id: slider
            objectName: "historySlider"
            Layout.fillWidth: true
            from: 0
            to: Math.max(1, bar.stops.length - 1)
            stepSize: 1
            snapMode: QQC2.Slider.SnapAlways
            enabled: bar.stops.length > 1
            value: bar.at
            onMoved: bar.go(Math.round(value))
        }
        QQC2.ToolButton {
            icon.source: Icons.get("go-next"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Newer version")
            enabled: bar.at < bar.stops.length - 1
            onClicked: bar.go(bar.at + 1)
        }
        QQC2.Label {
            Layout.minimumWidth: Kirigami.Units.gridUnit * 9
            text: bar.controller.file === "" ? (bar.stops.length > 1 ? i18n("Now") : i18n("No older versions yet"))
                                             : bar.controller.label(bar.stops[bar.at].time)
            font.weight: Font.DemiBold
        }
        QQC2.Button {
            icon.source: Icons.get("edit-undo-history"); icon.color: "transparent"
            text: i18n("Restore")
            enabled: bar.controller.file !== ""
            onClicked: bar.controller.restore()
        }
        QQC2.ToolButton {
            icon.source: Icons.get("dialog-close"); icon.color: "transparent"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Close history (Esc)")
            onClicked: bar.controller.close()
        }
    }
}