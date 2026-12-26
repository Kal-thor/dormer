// SPDX-License-Identifier: GPL-3.0-or-later
// Pick which notebooks to bring in from a source (Google Drive, a folder of OneNote notebooks): a checklist,
// nothing ticked at first, Select All / None, and "Add N Notebooks".
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Kirigami.Dialog {
    id: picker

    // [{ name, path?, note?, detail? }]
    property var items: []
    property string emptyText: i18n("There's nothing to add.")
    property var picked: []
    // optional second button that takes everything (e.g. "All of Them")
    property string allText: ""
    property string hint: ""
    signal chosen(var items)
    signal chosenAll()

    function show(list) {
        items = list
        picked = []
        open()
    }
    function toggle(i, on) {
        let p = picked.filter(x => x !== i)
        if (on)
            p.push(i)
        picked = p
    }

    parent: QQC2.Overlay.overlay
    padding: Kirigami.Units.largeSpacing
    preferredWidth: Kirigami.Units.gridUnit * 24
    standardButtons: Kirigami.Dialog.NoButton
    customFooterActions: [
        Kirigami.Action {
            text: picker.picked.length > 0
                ? i18np("Add 1 Notebook", "Add %1 Notebooks", picker.picked.length)
                : picker.allText.length > 0 ? i18n("None for Now") : i18n("Add Notebooks")
            icon.source: Icons.get("list-add"); icon.color: "transparent"
            // with an "all" choice, picking none is a valid answer too
            enabled: picker.picked.length > 0 || picker.allText.length > 0
            onTriggered: {
                picker.chosen(picker.picked.slice().sort((a, b) => a - b).map(i => picker.items[i]))
                picker.close()
            }
        },
        Kirigami.Action {
            text: picker.allText
            visible: picker.allText.length > 0
            icon.source: Icons.get("folder-sync"); icon.color: "transparent"
            onTriggered: {
                picker.chosenAll()
                picker.close()
            }
        },
        Kirigami.Action {
            text: i18n("Cancel")
            visible: picker.allText.length === 0
            icon.source: Icons.get("dialog-cancel"); icon.color: "transparent"
            onTriggered: picker.close()
        }
    ]

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            visible: picker.hint.length > 0
            Layout.fillWidth: true
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            wrapMode: Text.Wrap
            text: picker.hint
        }
        QQC2.Label {
            visible: picker.items.length === 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: picker.emptyText
        }
        RowLayout {
            visible: picker.items.length > 1
            QQC2.Button {
                text: i18n("Select All")
                flat: true
                onClicked: picker.picked = picker.items.map((x, i) => i)
            }
            QQC2.Button {
                text: i18n("Select None")
                flat: true
                enabled: picker.picked.length > 0
                onClicked: picker.picked = []
            }
        }
        Repeater {
            model: picker.items
            delegate: QQC2.CheckDelegate {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                // note: shown after the name (e.g. "already in your library"); detail: in the tooltip
                text: modelData.name + (modelData.note ? "  —  " + modelData.note : "")
                icon.source: Icons.get("folder-notes"); icon.color: "transparent"
                checked: picker.picked.indexOf(index) >= 0
                onToggled: {
                    picker.toggle(index, checked)
                    checked = Qt.binding(() => picker.picked.indexOf(index) >= 0) // Select All/None keep working
                }
                QQC2.ToolTip.text: modelData.detail || modelData.path || ""
                QQC2.ToolTip.visible: hovered && QQC2.ToolTip.text.length > 0
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}
