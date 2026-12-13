// SPDX-License-Identifier: GPL-3.0-or-later
// Tags summary: every tagged paragraph (to-dos, ⭐, ❓ …) across a page, section, notebook or the whole library,
// grouped by tag, section or page. Click a row to jump to it. "Create summary page" writes them onto a new page.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtCore
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Pane {
    id: panel
    required property var app        // Main: searchIndex, tagDefinitions, current paths, revealTag(), …
    implicitWidth: Kirigami.Units.gridUnit * 19
    padding: 0
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false

    Settings {
        id: prefs
        category: "TagsSummary"
        property string scope: "all"      // page | section | notebook | all
        property string group: "tag"      // tag | section | page
        property bool hideDone: false
    }
    readonly property var scopes: [
        { key: "page", label: i18n("This page") },
        { key: "section", label: i18n("This section") },
        { key: "notebook", label: i18n("This notebook") },
        { key: "all", label: i18n("All notebooks") }
    ]
    readonly property var groups: [
        { key: "tag", label: i18n("By tag") },
        { key: "section", label: i18n("By section") },
        { key: "page", label: i18n("By page") }
    ]
    function scopePath() {
        switch (prefs.scope) {
        case "page": return app.currentPath
        case "section": return app.currentSectionPath
        case "notebook": return app.currentNotebookPath
        }
        return ""
    }
    function labelOf(tag) {
        if (tag === "todo")
            return i18n("To Do")
        const d = app.tagDefinitions.find(t => t.emoji === tag)
        return d ? d.label : tag
    }
    function tagRank(tag) {
        if (tag === "todo")
            return -1
        const i = app.tagDefinitions.findIndex(t => t.emoji === tag)
        return i < 0 ? 1000 : i
    }
    // rows, filtered and sorted for the current grouping; refreshed whenever the index changes
    readonly property var rows: {
        app.searchIndex.revision // dependency
        const scope = scopePath()
        if (prefs.scope !== "all" && !scope)
            return []
        let r = app.searchIndex.tagged(scope, prefs.hideDone)
        const f = filter.text.trim().toLowerCase()
        if (f)
            r = r.filter(t => t.text.toLowerCase().includes(f) || t.title.toLowerCase().includes(f)
                         || labelOf(t.tag).toLowerCase().includes(f))
        for (let i = 0; i < r.length; ++i) {
            const t = r[i]
            t.seq = i
            t.group = prefs.group === "tag" ? (t.tag === "todo" ? "☐ " : t.tag + " ") + labelOf(t.tag)
                    : prefs.group === "section" ? t.notebook + " › " + t.section
                    : (t.title || i18n("Untitled")) + "  ·  " + t.section
        }
        if (prefs.group === "tag")
            r.sort((a, b) => tagRank(a.tag) - tagRank(b.tag) || (a.tag < b.tag ? -1 : a.tag > b.tag ? 1 : 0) || a.seq - b.seq)
        return r
    }

    Kirigami.Separator { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        QQC2.ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                Kirigami.Heading { level: 4; text: i18n("Tags summary"); Layout.fillWidth: true; leftPadding: Kirigami.Units.smallSpacing }
                QQC2.ToolButton {
                    icon.source: Icons.get("dialog-close"); icon.color: "transparent"
                    display: QQC2.AbstractButton.IconOnly
                    text: i18n("Close tags summary")
                    onClicked: panel.app.tagsOpen = false
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            columns: 2
            columnSpacing: Kirigami.Units.smallSpacing
            rowSpacing: Kirigami.Units.smallSpacing
            QQC2.ComboBox {
                objectName: "tagsScope"
                Layout.fillWidth: true
                model: panel.scopes
                textRole: "label"
                currentIndex: Math.max(0, panel.scopes.findIndex(s => s.key === prefs.scope))
                onActivated: (i) => prefs.scope = panel.scopes[i].key
            }
            QQC2.ComboBox {
                Layout.fillWidth: true
                model: panel.groups
                textRole: "label"
                currentIndex: Math.max(0, panel.groups.findIndex(s => s.key === prefs.group))
                onActivated: (i) => prefs.group = panel.groups[i].key
            }
            Kirigami.SearchField {
                id: filter
                Layout.fillWidth: true
                Layout.columnSpan: 2
                placeholderText: i18n("Filter tagged notes…")
            }
            QQC2.CheckBox {
                Layout.columnSpan: 2
                text: i18n("Hide completed to-dos")
                checked: prefs.hideDone
                onToggled: prefs.hideDone = checked
            }
        }
        Kirigami.Separator { Layout.fillWidth: true }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "tagsList"
                clip: true
                model: panel.rows
                section.property: "group"
                section.delegate: Kirigami.ListSectionHeader {
                    required property string section
                    width: ListView.view.width
                    text: section
                }
                delegate: QQC2.ItemDelegate {
                    id: row
                    required property var modelData
                    width: ListView.view.width
                    onClicked: panel.app.revealTag(modelData)
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        QQC2.Label {
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 1.2
                            horizontalAlignment: Text.AlignHCenter
                            text: row.modelData.tag === "todo" ? (row.modelData.done ? "☑" : "☐") : row.modelData.tag
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.modelData.text || i18n("(empty)")
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                                font.strikeout: row.modelData.tag === "todo" && row.modelData.done
                                opacity: row.modelData.tag === "todo" && row.modelData.done ? 0.6 : 1
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: prefs.group === "page" ? panel.labelOf(row.modelData.tag)
                                                             : (row.modelData.title || i18n("Untitled")) + "  ·  " + row.modelData.section
                                font: Kirigami.Theme.smallFont
                                opacity: 0.7
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0
                    icon.source: Icons.get("tag"); icon.color: "transparent"
                    text: filter.text ? i18n("No matching tags") : i18n("No tagged notes here")
                    explanation: filter.text ? "" : i18n("Tag a line from Home ▸ Tag, or with Ctrl+1 (To Do) … Ctrl+9")
                }
            }
        }

        Kirigami.Separator { Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.fillWidth: true
                text: i18np("%1 tagged note", "%1 tagged notes", list.count)
                opacity: 0.7
            }
            QQC2.Button {
                objectName: "tagsCreatePage"
                icon.source: Icons.get("document-new"); icon.color: "transparent"
                text: i18n("Create summary page")
                enabled: list.count > 0 && panel.app.currentSectionPath.length > 0
                onClicked: panel.app.createTagSummaryPage(panel.rows, prefs.group, panel.scopes.find(s => s.key === prefs.scope).label)
                QQC2.ToolTip.text: i18n("Puts these notes on a new page in the current section, with where each came from")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}