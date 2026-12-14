// SPDX-License-Identifier: GPL-3.0-or-later
// The Draw ribbon's eraser: whole strokes or just the ink under it, and how big it is. Changes apply at once.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Popup {
    id: editor
    property var canvas: null // PageCanvas: eraserArea, eraserSize, setEraserArea(), setEraserSize(), eraserPresets
    readonly property bool area: canvas !== null && canvas.eraserArea

    // below the button, parented to the canvas (like the pen editor) so a ribbon rebuild doesn't close it
    function openFor(button) {
        const at = button.mapToItem(parent, 0, button.height)
        x = Math.max(0, Math.min(at.x, parent.width - implicitWidth - Kirigami.Units.smallSpacing))
        y = at.y
        open()
    }

    padding: Kirigami.Units.largeSpacing
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
    focus: false

    component Choice: QQC2.ToolButton {
        id: choice
        property bool current
        property string tip
        focusPolicy: Qt.NoFocus
        checkable: true
        checked: current
        onToggled: checked = Qt.binding(() => choice.current)
        QQC2.ToolTip.text: tip
        QQC2.ToolTip.visible: hovered && tip.length > 0
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
    component Heading: QQC2.Label {
        font.bold: true
        Layout.topMargin: Kirigami.Units.smallSpacing
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            spacing: 0
            Choice {
                objectName: "eraserStroke"
                current: !editor.area
                display: QQC2.AbstractButton.TextOnly
                text: i18n("Stroke Eraser")
                tip: i18n("Removes whole strokes")
                onClicked: editor.canvas.setEraserArea(false)
            }
            Choice {
                objectName: "eraserArea"
                current: editor.area
                display: QQC2.AbstractButton.TextOnly
                text: i18n("Area Eraser")
                tip: i18n("Erases only the ink it passes over")
                onClicked: editor.canvas.setEraserArea(true)
            }
        }

        Heading {
            text: i18nc("@label eraser", "Size")
            opacity: editor.area ? 1 : 0.5
        }
        RowLayout {
            enabled: editor.area
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: editor.canvas ? editor.canvas.eraserPresets : []
                Choice {
                    id: preset
                    required property var modelData
                    objectName: "eraserSize-" + modelData.key
                    current: editor.canvas.eraserSize === modelData.size
                    tip: modelData.label
                    implicitWidth: implicitHeight
                    contentItem: Item {
                        implicitWidth: Kirigami.Units.iconSizes.smallMedium
                        implicitHeight: Kirigami.Units.iconSizes.smallMedium
                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width, 4 + preset.modelData.size * 0.8)
                            height: width
                            radius: width / 2
                            color: "transparent"
                            border.color: Kirigami.Theme.textColor
                            border.width: 1.5
                        }
                    }
                    onClicked: editor.canvas.setEraserSize(modelData.size)
                }
            }
        }
        RowLayout {
            enabled: editor.area
            spacing: Kirigami.Units.smallSpacing
            QQC2.Slider {
                id: sizeSlider
                objectName: "eraserSizeSlider"
                Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                focusPolicy: Qt.NoFocus
                from: editor.canvas ? editor.canvas.eraserMinSize : 2
                to: editor.canvas ? editor.canvas.eraserMaxSize : 48
                stepSize: 1
                snapMode: QQC2.Slider.SnapAlways
                value: editor.canvas ? editor.canvas.eraserSize : 8
                onMoved: editor.canvas.setEraserSize(value)
            }
            QQC2.Label {
                text: i18nc("eraser size in pixels", "%1 px", Math.round(sizeSlider.value * 2))
                Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
            }
        }
        // what it will cover, at the page's zoom
        Item {
            visible: editor.area
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 5, Math.max(Kirigami.Units.gridUnit * 2, preview.width + 8))
            Rectangle {
                id: preview
                anchors.centerIn: parent
                readonly property real d: editor.canvas ? editor.canvas.eraserSize * 2 * editor.canvas.zoom : 16
                width: Math.min(Kirigami.Units.gridUnit * 5 - 8, d)
                height: width
                radius: width / 2
                color: Qt.alpha(Kirigami.Theme.textColor, 0.08)
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.6)
                border.width: 1.5
            }
        }
        Heading { text: i18nc("@label eraser", "Ribbon Picture") }
        RowLayout {
            spacing: 0
            Repeater {
                model: [
                    { key: "pencil", kind: "pencil-eraser", label: i18n("Pencil Eraser") },
                    { key: "block", kind: "eraser", label: i18n("Block Eraser") }
                ]
                Choice {
                    id: look
                    required property var modelData
                    objectName: "eraserLook-" + modelData.key
                    current: editor.canvas !== null && editor.canvas.eraserLook === modelData.key
                    tip: modelData.label
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        PenIcon {
                            Layout.preferredWidth: look.modelData.key === "block" ? Kirigami.Units.iconSizes.medium : Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                            kind: look.modelData.kind
                            color: "#e8728c"
                            outline: Qt.alpha(Kirigami.Theme.textColor, 0.45)
                        }
                        QQC2.Label { text: look.modelData.label }
                    }
                    onClicked: editor.canvas.setEraserLook(modelData.key)
                }
            }
        }
        QQC2.Label {
            text: editor.area ? i18n("[ and ] change the size while erasing") : i18n("Touch a stroke to remove all of it")
            font: Kirigami.Theme.smallFont
            opacity: 0.7
        }
    }
}
