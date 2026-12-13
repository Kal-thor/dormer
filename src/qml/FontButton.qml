// SPDX-License-Identifier: GPL-3.0-or-later
// Ribbon font picker: shows the font at the caret; the list offers Default, a few presets (the first installed font of
// each kind, so it works on any system), recently used fonts, and "More Fonts…" with every installed font.
// The list never takes focus, so the selection in the text box stays put.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtCore
import org.kde.kirigami as Kirigami

QQC2.ToolButton {
    id: fontButton
    property string family: ""         // at the caret; "" = default
    property bool active: true
    signal picked(string family)       // "" = default
    signal pickerOpening()             // "More Fonts…" takes focus: the ribbon remembers the text box

    Settings {
        id: prefs
        category: "TextStyle"
        property var recentFonts: []
    }
    // presets: kind -> candidates, first installed wins (add a kind here)
    readonly property var presetKinds: [
        { label: i18nc("font kind", "Sans"), candidates: ["Noto Sans", "Segoe UI", "Roboto", "Open Sans", "DejaVu Sans", "Liberation Sans", "Arial"] },
        { label: i18nc("font kind", "Serif"), candidates: ["Noto Serif", "Georgia", "Source Serif 4", "DejaVu Serif", "Liberation Serif", "Times New Roman"] },
        { label: i18nc("font kind", "Monospace"), candidates: ["Hack", "JetBrains Mono", "Noto Sans Mono", "Cascadia Mono", "DejaVu Sans Mono", "Liberation Mono", "Consolas"] },
        { label: i18nc("font kind", "Handwriting"), candidates: ["Caveat", "Kalam", "Patrick Hand", "Indie Flower", "Segoe Print", "Comic Neue", "Comic Sans MS"] }
    ]
    readonly property var installed: Qt.fontFamilies()
    readonly property var presets: {
        const out = []
        for (const k of presetKinds) {
            const f = k.candidates.find(c => installed.indexOf(c) >= 0)
            if (f)
                out.push({ family: f, label: k.label })
        }
        return out
    }
    function remember(f) {
        if (!f || presets.some(p => p.family === f))
            return
        prefs.recentFonts = [f].concat(prefs.recentFonts.filter(x => x !== f)).slice(0, 5)
    }
    function choose(f) {
        popup.close()
        remember(f)
        picked(f)
    }

    focusPolicy: Qt.NoFocus
    enabled: active || popup.visible
    checkable: true
    checked: popup.visible
    // not `text`: the desktop style's ToolButton background paints `text` itself, under our own label (a ghost copy)
    readonly property string label: family || i18nc("@item default font", "Default font")
    Accessible.name: label
    readonly property string tip: i18n("Font")   // the command palette's name for it
    font.family: family || Kirigami.Theme.defaultFont.family
    display: QQC2.AbstractButton.TextOnly
    Layout.preferredWidth: Kirigami.Units.gridUnit * 8
    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            Layout.fillWidth: true
            text: fontButton.label
            font.family: fontButton.font.family
            elide: Text.ElideRight
            opacity: fontButton.enabled ? 1 : 0.5
        }
        Kirigami.Icon {
            source: Icons.get("arrow-down")
            implicitWidth: Kirigami.Units.iconSizes.small / 2 + 2
            implicitHeight: implicitWidth
        }
    }
    onClicked: popup.visible ? popup.close() : popup.open()
    QQC2.ToolTip.text: i18n("Font")
    QQC2.ToolTip.visible: hovered
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

    component FontRow: QQC2.ItemDelegate {
        property string fontFamily
        property string label
        focusPolicy: Qt.NoFocus
        Layout.fillWidth: true
        highlighted: fontButton.family === fontFamily
        contentItem: RowLayout {
            QQC2.Label {
                Layout.fillWidth: true
                text: parent.parent.label
                font.family: parent.parent.fontFamily || Kirigami.Theme.defaultFont.family
                elide: Text.ElideRight
            }
            QQC2.Label {
                visible: parent.parent.fontFamily.length > 0 && parent.parent.label !== parent.parent.fontFamily
                text: parent.parent.fontFamily
                font: Kirigami.Theme.smallFont
                opacity: 0.7
            }
        }
        onClicked: fontButton.choose(fontFamily)
    }

    QQC2.Popup {
        id: popup
        y: fontButton.height
        width: Kirigami.Units.gridUnit * 15
        focus: false
        margins: Kirigami.Units.smallSpacing // stays inside the window
        padding: Kirigami.Units.smallSpacing
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent
        contentItem: ColumnLayout {
            spacing: 0
            FontRow { fontFamily: ""; label: i18nc("@item default font", "Default font") }
            Kirigami.ListSectionHeader { Layout.fillWidth: true; text: i18n("Presets") }
            Repeater {
                model: fontButton.presets
                FontRow {
                    required property var modelData
                    fontFamily: modelData.family
                    label: modelData.label
                }
            }
            Kirigami.ListSectionHeader { Layout.fillWidth: true; text: i18n("Recent"); visible: prefs.recentFonts.length > 0 }
            Repeater {
                model: prefs.recentFonts
                FontRow {
                    required property var modelData
                    fontFamily: modelData
                    label: modelData
                }
            }
            Kirigami.Separator { Layout.fillWidth: true; Layout.topMargin: Kirigami.Units.smallSpacing }
            QQC2.ItemDelegate {
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                icon.source: Icons.get("preferences-desktop-font"); icon.color: "transparent"
                text: i18n("More Fonts…")
                onClicked: {
                    popup.close()
                    fontButton.pickerOpening()
                    allFonts.open()
                }
            }
        }
    }

    // every installed font, searchable, each shown in itself
    Kirigami.Dialog {
        id: allFonts
        title: i18nc("@title:dialog", "Font")
        preferredWidth: Kirigami.Units.gridUnit * 24
        preferredHeight: Kirigami.Units.gridUnit * 26
        standardButtons: Kirigami.Dialog.Cancel
        onOpened: {
            search.text = ""
            search.forceActiveFocus()
        }
        header: Kirigami.SearchField {
            id: search
            placeholderText: i18n("Search fonts…")
            onAccepted: if (fontList.count > 0) { allFonts.close(); fontButton.choose(fontList.model[Math.max(0, fontList.currentIndex)]) }
            Keys.onDownPressed: fontList.currentIndex = Math.min(fontList.count - 1, fontList.currentIndex + 1)
            Keys.onUpPressed: fontList.currentIndex = Math.max(0, fontList.currentIndex - 1)
        }
        ListView {
            id: fontList
            clip: true
            model: {
                const q = search.text.trim().toLowerCase()
                return q ? fontButton.installed.filter(f => f.toLowerCase().indexOf(q) >= 0) : fontButton.installed
            }
            currentIndex: 0
            highlightMoveDuration: 0
            delegate: QQC2.ItemDelegate {
                required property string modelData
                required property int index
                width: ListView.view.width
                highlighted: ListView.isCurrentItem
                text: modelData
                font.family: modelData
                onClicked: { allFonts.close(); fontButton.choose(modelData) }
            }
        }
    }
}