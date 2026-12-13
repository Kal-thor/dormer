// SPDX-License-Identifier: GPL-3.0-or-later
// Customize tags: the built-in set to start with; add, rename, reorder or remove. Stored in library.json.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Kirigami.Dialog {
    id: dlg
    required property var library
    title: i18n("Customize Tags")
    standardButtons: Kirigami.Dialog.NoButton
    preferredWidth: Kirigami.Units.gridUnit * 26
    preferredHeight: Kirigami.Units.gridUnit * 30
    property var work: []
    onOpened: work = library.tagDefinitions.map(t => ({ emoji: t.emoji, label: t.label }))
    readonly property var suggestions: ["⭐", "❓", "📌", "💡", "❗", "✅", "🔥", "⚠️", "📖", "👤", "📞", "🏠", "🌐",
        "🔑", "💬", "📅", "📧", "📚", "🎬", "🎵", "🛒", "💰", "🧪", "🐛", "🎯", "🚩", "❤️", "🔒", "📎", "✏️"]

    customFooterActions: [
        Kirigami.Action {
            text: i18n("Reset to Defaults")
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
            onTriggered: dlg.work = dlg.library.defaultTagDefinitions().map(t => ({ emoji: t.emoji, label: t.label }))
        },
        Kirigami.Action {
            text: i18n("Cancel")
            icon.source: Icons.get("dialog-cancel"); icon.color: "transparent"
            onTriggered: dlg.close()
        },
        Kirigami.Action {
            text: i18n("Save")
            icon.source: Icons.get("dialog-ok"); icon.color: "transparent"
            onTriggered: { dlg.library.tagDefinitions = dlg.work; dlg.close() }
        }
    ]

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.8
            text: i18n("A tag is an emoji at the start of a line. To Do (Ctrl+1) is always there; Ctrl+2 … Ctrl+9 apply the first eight tags below.")
        }
        Repeater {
            model: dlg.work
            RowLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                QQC2.Label {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 3
                    text: index < 8 ? "Ctrl+" + (index + 2) : ""
                    opacity: 0.6
                }
                QQC2.TextField {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 3
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData.emoji
                    onEditingFinished: { const w = dlg.work.slice(); w[index].emoji = text.trim(); dlg.work = w }
                }
                QQC2.TextField {
                    Layout.fillWidth: true
                    text: modelData.label
                    onEditingFinished: { const w = dlg.work.slice(); w[index].label = text; dlg.work = w }
                }
                QQC2.ToolButton {
                    icon.source: Icons.get("go-up"); icon.color: "transparent"; display: QQC2.AbstractButton.IconOnly; text: i18n("Move up")
                    enabled: index > 0
                    onClicked: { const w = dlg.work.slice(); w.splice(index - 1, 0, w.splice(index, 1)[0]); dlg.work = w }
                }
                QQC2.ToolButton {
                    icon.source: Icons.get("list-remove"); icon.color: "transparent"; display: QQC2.AbstractButton.IconOnly; text: i18n("Remove")
                    onClicked: { const w = dlg.work.slice(); w.splice(index, 1); dlg.work = w }
                }
            }
        }
        Kirigami.Separator { Layout.fillWidth: true }
        QQC2.Label { text: i18n("Add a tag:") }
        Flow {
            Layout.fillWidth: true
            spacing: 2
            Repeater {
                model: dlg.suggestions.filter(e => !dlg.work.some(t => t.emoji === e))
                QQC2.ToolButton {
                    required property string modelData
                    text: modelData
                    onClicked: dlg.work = dlg.work.concat([{ emoji: modelData, label: "" }])
                }
            }
        }
        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.6
            font: Kirigami.Theme.smallFont
            text: i18n("Any other emoji works too: add one, then type or pick it (Meta+.) in its box.")
        }
    }
}