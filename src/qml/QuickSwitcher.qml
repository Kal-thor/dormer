// SPDX-License-Identifier: GPL-3.0-or-later
// Quick switcher (Ctrl+O) and command palette (Ctrl+P) in one popup.
// Pages mode: type a few letters of any page, section or notebook (fuzzy; recent pages first) and press Enter.
// Commands mode: every ribbon button and menu action by name, with its shortcut. Typing ">" in the switcher, or
// Ctrl+P, switches to commands; removing the ">" goes back to pages.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Popup {
    id: popup

    required property var library
    required property var app
    // filled by the app when the popup opens: [{name, group, shortcut, icon, enabled, run}]
    property var commands: []
    property var recentCommands: []   // names, most recent first
    property var recentIds: []        // page ids, most recent first
    property string sectionPath: ""   // where "Create page" puts a new page
    signal pageChosen(string path)
    signal createRequested(string title)
    signal commandChosen(var command)

    readonly property bool commandMode: field.text.startsWith(">")
    readonly property string query: commandMode ? field.text.slice(1).trim() : field.text.trim()
    property var results: []

    function start(commandsMode) {
        field.text = commandsMode ? ">" : ""
        open()
        field.forceActiveFocus()
        refresh()
    }
    function refresh() {
        // read the field directly: inside onTextChanged the `query` binding can still hold the previous text
        const commandMode = field.text.startsWith(">")
        const query = commandMode ? field.text.slice(1).trim() : field.text.trim()
        if (commandMode) {
            let out = []
            if (query.length === 0) {
                // recent first, then everything in ribbon/menu order
                const seen = {}
                for (const n of recentCommands) {
                    const c = commands.find(x => x.group + "\u0001" + x.name === n)
                    if (c) {
                        out.push({ command: c, html: escapeHtml(c.name), recent: true })
                        seen[n] = true
                    }
                }
                for (const c of commands)
                    if (!seen[c.group + "\u0001" + c.name])
                        out.push({ command: c, html: escapeHtml(c.name), recent: false })
            } else {
                const ranked = FuzzyMatcher.rank(query, commands.map(c => c.name), commands.map(c => c.group))
                out = ranked.map(r => ({ command: commands[r.index], html: r.html, recent: false }))
                // usable ones first
                out.sort((a, b) => (b.command.enabled ? 1 : 0) - (a.command.enabled ? 1 : 0))
            }
            results = out
        } else {
            const found = library.quickFind(query, recentIds, 60)
            const out = found.map(f => ({ page: f }))
            if (query.length > 0 && sectionPath.length > 0
                    && !found.some(f => f.kind === Library.Page && f.name.toLowerCase() === query.toLowerCase()))
                out.push({ create: query })
            results = out
        }
        list.currentIndex = results.length > 0 ? 0 : -1
        list.positionViewAtBeginning()
    }
    function escapeHtml(s) {
        return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
    function choose(i) {
        if (i < 0 || i >= results.length)
            return
        const r = results[i]
        if (r.command) {
            if (!r.command.enabled)
                return
            close()
            commandChosen(r.command)
        } else if (r.page) {
            close()
            pageChosen(r.page.path)
        } else if (r.create) {
            close()
            createRequested(r.create)
        }
    }
    function step(n) {
        if (list.count > 0)
            list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + n))
    }
    function kindIcon(kind) {
        return kind === Library.Group ? "folder"
             : kind === Library.Section ? "view-pim-notes" : "note"
    }

    modal: false
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
    padding: Kirigami.Units.smallSpacing
    width: Math.min(Kirigami.Units.gridUnit * 34, parent ? parent.width - Kirigami.Units.gridUnit * 2 : 600)
    height: Math.min(Kirigami.Units.gridUnit * 30, parent ? parent.height - Kirigami.Units.gridUnit * 4 : 600)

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

        QQC2.TextField {
            id: field
            objectName: "quickField"
            Layout.fillWidth: true
            placeholderText: popup.commandMode ? i18n("Type a command…") : i18n("Go to a page, section or notebook… (> for commands)")
            onTextChanged: popup.refresh()
            onAccepted: popup.choose(list.currentIndex)
            Keys.onDownPressed: popup.step(1)
            Keys.onUpPressed: popup.step(-1)
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_PageDown) { popup.step(8); event.accepted = true }
                else if (event.key === Qt.Key_PageUp) { popup.step(-8); event.accepted = true }
            }
        }

        Kirigami.Separator { Layout.fillWidth: true }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "quickResults"
                clip: true
                model: popup.results
                highlightMoveDuration: 0
                keyNavigationEnabled: false
                delegate: QQC2.ItemDelegate {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var cmd: modelData.command || null
                    readonly property var page: modelData.page || null
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    enabled: !cmd || cmd.enabled
                    onClicked: popup.choose(index)
                    // hovering moves the selection, as in other pickers
                    onHoveredChanged: if (hovered) list.currentIndex = index
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        Kirigami.Icon {
                            readonly property bool notebook: !!row.page && row.page.kind === Library.Notebook
                            readonly property var book: notebook ? popup.library.indexForPath(row.page.path) : null
                            readonly property string tint: notebook ? popup.library.colorAt(book) : ""
                            readonly property string shape: notebook ? popup.library.iconNameAt(book) : ""
                            readonly property string coverUrl: Icons.cover(shape, tint, notebook && popup.library.coverOnlyAt(book))
                            isMask: tint.length > 0 && !coverUrl
                            color: isMask ? tint : "transparent"
                            source: coverUrl || Icons.get(notebook ? shape
                                  : row.cmd ? (row.cmd.icon || "system-run")
                                  : row.page ? popup.kindIcon(row.page.kind) : "document-new")
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            textFormat: Text.StyledText
                            elide: Text.ElideRight
                            text: row.cmd ? row.modelData.html
                                : row.page ? row.page.nameHtml
                                : i18n("Create page “%1”", popup.escapeHtml(row.modelData.create))
                        }
                        Kirigami.Icon {
                            visible: !!(row.page && row.page.recent) || !!row.modelData.recent
                            source: Icons.get("document-open-recent")
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            opacity: 0.5
                        }
                        QQC2.Label {
                            Layout.maximumWidth: row.width * 0.45
                            text: row.cmd ? row.cmd.group
                                : row.page ? row.page.where
                                : i18n("in %1", popup.library.nameAt(popup.library.indexForPath(popup.sectionPath)))
                            elide: Text.ElideLeft
                            opacity: 0.6
                            font: Kirigami.Theme.smallFont
                        }
                        QQC2.Label {
                            visible: !!(row.cmd && row.cmd.shortcut)
                            text: row.cmd ? row.cmd.shortcut : ""
                            font: Kirigami.Theme.smallFont
                            opacity: 0.8
                            leftPadding: Kirigami.Units.smallSpacing
                            rightPadding: Kirigami.Units.smallSpacing
                            background: Rectangle {
                                radius: Kirigami.Units.cornerRadius
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.08)
                            }
                        }
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0
                    icon.source: Icons.get(popup.commandMode ? "system-run" : "search"); icon.color: "transparent"
                    text: popup.commandMode ? i18n("No command matches")
                        : popup.query.length > 0 ? i18n("Nothing matches") : i18n("Pages you open show up here")
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            font: Kirigami.Theme.smallFont
            opacity: 0.6
            elide: Text.ElideRight
            text: popup.commandMode
                ? i18n("↑↓ choose · Enter run · Esc close · delete the > to find pages")
                : i18n("↑↓ choose · Enter open · Esc close · type > for commands (Ctrl+P)")
        }
    }
}