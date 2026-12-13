// SPDX-License-Identifier: GPL-3.0-or-later
// Changing one pen of the Draw ribbon's gallery (OneNote-style): kind, thickness, colour or effect, plus moving and
// removing it. Changes apply at once; the sample at the top shows the ink.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Popup {
    id: editor
    property var canvas: null         // PageCanvas: pens, updatePen(), removePen(), movePen(), palettes
    property string penId: ""
    readonly property var pen: canvas && penId !== "" ? (canvas.pens, canvas.penById(penId)) : null
    readonly property bool highlighter: pen !== null && pen.type === "highlighter"
    readonly property int index: pen ? canvas.pens.findIndex(p => p.id === penId) : -1
    signal moreColorsRequested(string id)

    // below the button, but parented to the canvas: a change rebuilds the ribbon's pen buttons, and a popup
    // parented to one of them would close with it
    function openFor(button, id) {
        penId = id
        const at = button.mapToItem(parent, 0, button.height)
        x = Math.max(0, Math.min(at.x, parent.width - implicitWidth - Kirigami.Units.smallSpacing))
        y = at.y
        open()
    }
    function change(changes) { canvas.updatePen(penId, changes) }
    function setKind(kind) {
        if (!pen || kind === pen.type)
            return
        let changes = { type: kind }
        // between pens and highlighters the colours and widths differ a lot: start from that kind's usual look
        if (kind === "highlighter")
            changes = Object.assign(changes, { width: 18, color: pen.effect ? pen.color : "#ffe14d" })
        else if (pen.type === "highlighter")
            changes = Object.assign(changes, { width: 2.5, color: pen.effect ? pen.color : "auto" })
        change(changes)
    }

    padding: Kirigami.Units.largeSpacing
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
    // the ribbon keeps the page's caret: nothing here takes focus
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
        enabled: editor.pen !== null

        RowLayout {
            spacing: 0
            Repeater {
                model: editor.canvas ? editor.canvas.penKinds : []
                Choice {
                    required property var modelData
                    objectName: "penKind-" + modelData.key
                    current: editor.pen !== null && editor.pen.type === modelData.key
                    display: QQC2.AbstractButton.TextBesideIcon
                    text: modelData.label
                    icon.name: modelData.key === "highlighter" ? "draw-highlight" : modelData.key === "pencil" ? "draw-brush" : "draw-freehand"
                    onClicked: editor.setKind(modelData.key)
                }
            }
        }

        // the ink as it will look
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
            radius: Kirigami.Units.cornerRadius
            color: !editor.canvas ? Kirigami.Theme.backgroundColor
                 : editor.canvas.ownPaper ? editor.canvas.paperColor : editor.canvas.Kirigami.Theme.backgroundColor
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            PenIcon {
                anchors.fill: parent
                anchors.margins: 2
                mode: "sample"
                kind: editor.pen ? editor.pen.type : "pen"
                color: editor.pen ? editor.canvas.penColor(editor.pen, false) : "black"
                effect: editor.pen ? editor.pen.effect || "" : ""
                strokeWidth: editor.pen ? editor.pen.width : 2.5
            }
        }

        Heading { text: i18nc("@label pen", "Thickness") }
        RowLayout {
            spacing: 0
            Repeater {
                model: editor.highlighter ? editor.canvas.highlighterSizes : editor.canvas ? editor.canvas.penSizes : []
                Choice {
                    id: sizeChoice
                    required property var modelData
                    objectName: "penSize-" + modelData
                    current: editor.pen !== null && editor.pen.width === modelData
                    tip: i18nc("pen thickness", "%1 px", modelData)
                    implicitWidth: implicitHeight
                    contentItem: Item {
                        implicitWidth: Kirigami.Units.iconSizes.smallMedium
                        implicitHeight: Kirigami.Units.iconSizes.smallMedium
                        Rectangle {
                            anchors.centerIn: parent
                            readonly property real d: editor.highlighter ? 4 + sizeChoice.modelData * 0.4 : 2 + sizeChoice.modelData * 1.6
                            width: Math.min(parent.width, d)
                            height: width
                            radius: editor.highlighter ? 2 : width / 2
                            color: Kirigami.Theme.textColor
                        }
                    }
                    onClicked: editor.change({ width: modelData })
                }
            }
        }

        Heading { text: i18nc("@label pen", "Colour") }
        GridLayout {
            columns: 8
            rowSpacing: 0
            columnSpacing: 0
            Repeater {
                model: editor.highlighter ? editor.canvas.highlighterPalette : editor.canvas ? editor.canvas.penPalette : []
                Choice {
                    id: colourChoice
                    required property var modelData
                    objectName: "penColor-" + modelData.color
                    current: editor.pen !== null && !editor.pen.effect && editor.pen.color === modelData.color
                    tip: modelData.label
                    implicitWidth: implicitHeight
                    contentItem: Item {
                        implicitWidth: Kirigami.Units.iconSizes.smallMedium
                        implicitHeight: Kirigami.Units.iconSizes.smallMedium
                        Rectangle {
                            anchors.centerIn: parent
                            width: Kirigami.Units.iconSizes.small + 2
                            height: width
                            radius: width / 2
                            color: colourChoice.modelData.color === "auto" ? Kirigami.Theme.textColor : colourChoice.modelData.color
                            border.width: 1
                            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
                            // "auto" is half page colour, half ink
                            Rectangle {
                                visible: colourChoice.modelData.color === "auto"
                                width: parent.width / 2
                                height: parent.height
                                anchors.right: parent.right
                                color: Kirigami.Theme.backgroundColor
                                radius: width
                                opacity: 0.9
                            }
                        }
                    }
                    onClicked: editor.change({ color: modelData.color, effect: "" })
                }
            }
            Choice {
                tip: i18n("More colours…")
                icon.name: "color-picker"
                implicitWidth: implicitHeight
                current: editor.pen !== null && !editor.pen.effect
                         && !(editor.highlighter ? editor.canvas.highlighterPalette : editor.canvas.penPalette).some(c => c.color === editor.pen.color)
                onClicked: editor.moreColorsRequested(editor.penId)
            }
        }

        Heading { text: i18nc("@label pen", "Effects") }
        GridLayout {
            columns: 8
            rowSpacing: 0
            columnSpacing: 0
            Repeater {
                model: editor.canvas ? editor.canvas.penEffects : []
                Choice {
                    id: fxChoice
                    required property var modelData
                    objectName: "penEffect-" + modelData.key
                    current: editor.pen !== null && editor.pen.effect === modelData.key
                    tip: modelData.label
                    implicitWidth: implicitHeight
                    contentItem: Item {
                        implicitWidth: Kirigami.Units.iconSizes.smallMedium
                        implicitHeight: Kirigami.Units.iconSizes.smallMedium
                        PenIcon {
                            anchors.centerIn: parent
                            width: Kirigami.Units.iconSizes.small + 4
                            height: width
                            mode: "dot"
                            effect: fxChoice.modelData.key
                            color: InkLook.baseColor(fxChoice.modelData.key)
                            outline: Qt.alpha(Kirigami.Theme.textColor, 0.35)
                        }
                    }
                    onClicked: editor.change({ effect: modelData.key })
                }
            }
        }

        Kirigami.Separator { Layout.fillWidth: true; Layout.topMargin: Kirigami.Units.smallSpacing }
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            QQC2.ToolButton {
                focusPolicy: Qt.NoFocus
                icon.name: "go-previous"
                enabled: editor.index > 0
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Move Left")
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: editor.canvas.movePen(editor.penId, -1)
            }
            QQC2.ToolButton {
                focusPolicy: Qt.NoFocus
                icon.name: "go-next"
                enabled: editor.canvas !== null && editor.index >= 0 && editor.index < editor.canvas.pens.length - 1
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Move Right")
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: editor.canvas.movePen(editor.penId, 1)
            }
            Item { Layout.fillWidth: true }
            QQC2.ToolButton {
                objectName: "penDelete"
                focusPolicy: Qt.NoFocus
                icon.name: "edit-delete"
                text: i18n("Remove Pen")
                enabled: editor.canvas !== null && editor.canvas.pens.length > 1
                onClicked: {
                    const id = editor.penId
                    editor.close()
                    editor.canvas.removePen(id)
                }
            }
        }
    }
}
