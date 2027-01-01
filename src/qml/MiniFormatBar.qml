// SPDX-License-Identifier: GPL-3.0-or-later
// OneNote's "mini toolbar": the most used text formatting, floating just above the right-click menu of a text box.
// It acts on the box's selection (or on what's typed next at the caret), like the Home ribbon. Clicking it closes the
// menu but leaves the bar up; typing, Esc or a click elsewhere closes it.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import QtCore
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Popup {
    id: mini
    property var box: null                 // the TextBox it formats
    property var ribbon: box && box.page ? box.page.ribbon : null
    property var fontSt: ({})              // TextBox.fontState()
    property var chars: ({})               // TextBox.charState()
    padding: Kirigami.Units.smallSpacing
    margins: Kirigami.Units.smallSpacing   // stays inside the window
    focus: false
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    function refresh() {
        if (!box)
            return
        fontSt = box.fontState()
        chars = box.charState()
    }
    // x, y: where the menu opens, in `item`'s coordinates; the bar sits just above it
    function show(item, x, y) {
        parent = item
        refresh()
        mini.x = x
        mini.y = y - implicitHeight - Kirigami.Units.smallSpacing
        open()
    }
    // a style change re-syncs the box, and its length can blink: not "typing" for a moment after one
    property bool applying: false
    Timer { id: settle; interval: 400; onTriggered: mini.applying = false }
    function apply(f) {
        if (!box)
            return
        applying = true
        settle.restart()
        f(box)
        refresh()
        box.editor.forceActiveFocus()
    }
    Connections {
        target: mini.box ? mini.box.editor : null
        enabled: mini.opened
        function onCursorPositionChanged() { mini.refresh() }
        function onSelectionStartChanged() { mini.refresh() }
        function onSelectionEndChanged() { mini.refresh() }
        // typing puts it away (formatting doesn't change the length)
        function onLengthChanged() { if (!mini.applying && !fontBox.typing && !sizeBox.typing) mini.close() }
    }
    Settings {
        id: styleSettings
        category: "TextStyle"
        property string fontColor: "#d93b3b"
        property string highlight: "#ffe14d"
    }

    component MiniButton: QQC2.ToolButton {
        property string tip
        focusPolicy: Qt.NoFocus
        display: QQC2.AbstractButton.IconOnly
        icon.color: "transparent"
        icon.width: Kirigami.Units.iconSizes.small
        icon.height: Kirigami.Units.iconSizes.small
        QQC2.ToolTip.text: tip || text
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }

    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            spacing: 0
            FontButton {
                id: fontBox
                objectName: "miniFont"
                family: mini.fontSt.family !== undefined ? mini.fontSt.family : defaultFamily
                defaultFamily: mini.fontSt.defaultFamily || Kirigami.Theme.defaultFont.family
                implicitWidth: Kirigami.Units.gridUnit * 8
                onPicked: (f) => mini.apply(b => b.setStyle("family", f))
                onDone: if (mini.box) mini.box.editor.forceActiveFocus()
            }
            SizeButton {
                id: sizeBox
                objectName: "miniSize"
                size: mini.fontSt.size !== undefined ? mini.fontSt.size : Kirigami.Theme.defaultFont.pointSize
                onPicked: (s) => mini.apply(b => b.setStyle("size", Math.abs(s - (mini.fontSt.defaultSize || 0)) < 0.01 ? 0 : s))
                onDone: if (mini.box) mini.box.editor.forceActiveFocus()
            }
            MiniButton {
                text: i18n("Outdent"); tip: i18n("Decrease Indent")
                icon.source: Icons.get("format-indent-less")
                onClicked: mini.apply(b => b.changeIndent(-1))
            }
            MiniButton {
                text: i18n("Indent"); tip: i18n("Increase Indent")
                icon.source: Icons.get("format-indent-more")
                onClicked: mini.apply(b => b.changeIndent(1))
            }
            MiniButton {
                text: i18n("Clear Formatting")
                icon.source: Icons.get("format-clear")
                onClicked: mini.apply(b => b.clearFormatting())
            }
        }
        RowLayout {
            spacing: 0
            MiniButton {
                objectName: "miniBold"
                text: i18n("Bold"); tip: i18n("Bold (Ctrl+B)")
                icon.source: Icons.get("format-text-bold")
                checkable: true; checked: !!mini.chars.bold
                onClicked: mini.apply(b => b.toggleFont("bold"))
            }
            MiniButton {
                text: i18n("Italic"); tip: i18n("Italic (Ctrl+I)")
                icon.source: Icons.get("format-text-italic")
                checkable: true; checked: !!mini.chars.italic
                onClicked: mini.apply(b => b.toggleFont("italic"))
            }
            MiniButton {
                text: i18n("Underline"); tip: i18n("Underline (Ctrl+U)")
                icon.source: Icons.get("format-text-underline")
                checkable: true; checked: !!mini.chars.underline
                onClicked: mini.apply(b => b.toggleFont("underline"))
            }
            ColorSplitButton {
                iconName: "format-fill-color"
                text: i18n("Highlight")
                tip: i18n("Highlight the text (arrow: pick a colour)")
                noneLabel: i18n("No Highlight")
                colors: mini.ribbon ? mini.ribbon.highlightColors : []
                current: styleSettings.highlight
                onPicked: (c) => {
                    if (c)
                        styleSettings.highlight = c
                    mini.apply(b => b.setStyle("highlight", c && mini.chars.highlight === c ? "" : c))
                }
            }
            ColorSplitButton {
                iconName: "format-text-color"
                text: i18n("Font Colour")
                tip: i18n("Colour the text (arrow: pick a colour)")
                noneLabel: i18nc("font colour", "Automatic")
                noneIcon: "format-text-color"
                colors: mini.ribbon ? mini.ribbon.fontColors : []
                current: styleSettings.fontColor
                onPicked: (c) => {
                    if (c)
                        styleSettings.fontColor = c
                    mini.apply(b => b.setStyle("color", c && mini.chars.color === c ? "" : c))
                }
            }
            MiniButton {
                text: i18n("Bullets")
                icon.source: Icons.get("format-list-unordered")
                onClicked: mini.apply(b => b.toggleList(TextFormatter.Bullets))
            }
            MiniButton {
                text: i18n("Numbering")
                icon.source: Icons.get("format-list-ordered")
                onClicked: mini.apply(b => b.toggleList(TextFormatter.Numbers))
            }
            MiniButton {
                text: i18n("To Do"); tip: i18n("To-Do Tag (Ctrl+1)")
                icon.source: Icons.get("checkbox")
                onClicked: mini.apply(b => b.checklistKey())
            }
            Item { Layout.fillWidth: true }
            MiniButton {
                text: i18n("Close")
                icon.source: Icons.get("dialog-close")
                onClicked: { mini.close(); if (mini.box) mini.box.editor.forceActiveFocus() }
            }
        }
    }
}
