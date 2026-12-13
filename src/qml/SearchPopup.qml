// SPDX-License-Identifier: GPL-3.0-or-later
// Search everything (Ctrl+E): type, pick a scope, Up/Down + Enter (or click) to open a page.
// The opened page shows the hits highlighted (find bar).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Popup {
    id: popup

    required property SearchIndex index
    property string notebookPath: ""
    property string sectionPath: ""
    signal openRequested(string path, string query)

    // Scope presets. Add one with a single entry; `path` is the folder to search within.
    readonly property var scopes: [
        { key: "all", label: i18nc("@option:radio search scope", "All notebooks"), path: "" },
        { key: "notebook", label: i18nc("@option:radio search scope", "This notebook"), path: notebookPath },
        { key: "section", label: i18nc("@option:radio search scope", "This section"), path: sectionPath }
    ]
    property string scope: "all"
    readonly property string scopePath: {
        for (const s of scopes)
            if (s.key === scope)
                return s.path
        return ""
    }
    property var results: []
    function run() {
        results = field.text.trim().length > 0 ? index.search(field.text, scopePath, 60) : []
        list.currentIndex = results.length > 0 ? 0 : -1
    }
    function openCurrent() {
        if (list.currentIndex < 0 || list.currentIndex >= results.length)
            return
        openRequested(results[list.currentIndex].path, field.text.trim())
        close()
    }
    function start(text) {
        open()
        if (text !== undefined && text.length > 0)
            field.text = text
        field.forceActiveFocus()
        field.selectAll()
        run()
    }

    modal: false
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
    padding: Kirigami.Units.smallSpacing
    width: Math.min(Kirigami.Units.gridUnit * 30, parent ? parent.width - Kirigami.Units.gridUnit * 2 : 600)
    height: Math.min(Kirigami.Units.gridUnit * 34, parent ? parent.height - Kirigami.Units.gridUnit * 4 : 600)

    // re-run when the index catches up (first indexing, or a page was just saved)
    Connections {
        target: popup.index
        function onIndexChanged() { if (popup.opened) popup.run() }
    }
    onScopeChanged: run()

    background: Kirigami.ShadowedRectangle {
        color: Kirigami.Theme.backgroundColor
        radius: Kirigami.Units.cornerRadius
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
        shadow.size: Kirigami.Units.gridUnit
        shadow.color: Qt.rgba(0, 0, 0, 0.35)
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Kirigami.SearchField {
            id: field
            objectName: "searchField"
            Layout.fillWidth: true
            placeholderText: i18n("Search notes…")
            delaySearch: true
            autoAccept: false
            onTextChanged: searchTimer.restart()
            onAccepted: popup.openCurrent()
            Keys.onDownPressed: list.currentIndex = Math.min(list.count - 1, list.currentIndex + 1)
            Keys.onUpPressed: list.currentIndex = Math.max(0, list.currentIndex - 1)
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_PageDown) { list.currentIndex = Math.min(list.count - 1, list.currentIndex + 5); event.accepted = true }
                else if (event.key === Qt.Key_PageUp) { list.currentIndex = Math.max(0, list.currentIndex - 5); event.accepted = true }
            }
            Timer { id: searchTimer; interval: 120; onTriggered: popup.run() }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Repeater {
                model: popup.scopes
                QQC2.ToolButton {
                    required property var modelData
                    text: modelData.label
                    checkable: true
                    checked: popup.scope === modelData.key
                    enabled: modelData.key === "all" || modelData.path.length > 0
                    focusPolicy: Qt.NoFocus
                    onClicked: popup.scope = modelData.key
                }
            }
            Item { Layout.fillWidth: true }
            QQC2.BusyIndicator {
                running: popup.index.busy
                visible: running
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                Layout.preferredWidth: Layout.preferredHeight
            }
            QQC2.Label {
                text: popup.results.length > 0 ? i18np("%1 page", "%1 pages", popup.results.length) : ""
                opacity: 0.7
                font: Kirigami.Theme.smallFont
            }
        }

        Kirigami.Separator { Layout.fillWidth: true }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "searchResults"
                clip: true
                model: popup.results
                highlightMoveDuration: 0
                keyNavigationEnabled: false
                delegate: QQC2.ItemDelegate {
                    id: hit
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    onClicked: {
                        list.currentIndex = index
                        popup.openCurrent()
                    }
                    contentItem: ColumnLayout {
                        spacing: 0
                        QQC2.Label {
                            Layout.fillWidth: true
                            textFormat: Text.StyledText
                            text: hit.modelData.titleRich.length > 0 ? hit.modelData.titleRich : i18n("Untitled page")
                            elide: Text.ElideRight
                            font.weight: Font.DemiBold
                            color: hit.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: hit.modelData.notebook + "  ›  " + hit.modelData.section
                            elide: Text.ElideRight
                            font: Kirigami.Theme.smallFont
                            opacity: 0.7
                            color: hit.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: hit.modelData.snippet.length > 0
                            textFormat: Text.StyledText
                            text: hit.modelData.snippet
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            color: hit.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                    }
                }
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0
                    icon.source: Icons.get(field.text.trim().length > 0 ? "edit-none" : "search"); icon.color: "transparent"
                    text: field.text.trim().length > 0 ? i18n("No pages match") : i18n("Search all your notes")
                    explanation: field.text.trim().length > 0
                        ? (popup.scope !== "all" ? i18n("Try searching all notebooks.") : "")
                        : i18n("Page titles, text and tables. Every word must match; endings are optional (\"plan\" finds \"planning\").")
                }
            }
        }
    }
}