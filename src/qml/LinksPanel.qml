// SPDX-License-Identifier: GPL-3.0-or-later
// Linked from: the paragraphs on other pages that link here, and "unlinked mentions", pages that use this page's
// title without linking it (one click turns them into links). Click a row to jump to it.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Pane {
    id: panel
    required property var app        // Main: searchIndex, pageDoc info, revealLinkSource(), linkMentions()
    implicitWidth: Kirigami.Units.gridUnit * 19
    padding: 0
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false

    readonly property string pageId: app.currentPageId
    readonly property string pageTitle: app.currentPageTitle
    readonly property var linked: {
        app.searchIndex.revision // dependency
        return pageId ? app.searchIndex.backlinks(pageId).map(r => Object.assign(r, { group: "linked" })) : []
    }
    readonly property var mentions: {
        app.searchIndex.revision
        return pageId && showMentions.checked
            ? app.searchIndex.unlinkedMentions(app.currentPath, pageTitle).map(r => Object.assign(r, { group: "mentions" }))
            : []
    }
    // distinct pages, for the counts
    function pageCount(rows) { return new Set(rows.map(r => r.path)).size }

    Kirigami.Separator { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        QQC2.ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                Kirigami.Heading { level: 4; text: i18n("Linked from"); Layout.fillWidth: true; leftPadding: Kirigami.Units.smallSpacing }
                QQC2.ToolButton {
                    icon.source: Icons.get("dialog-close"); icon.color: "transparent"
                    display: QQC2.AbstractButton.IconOnly
                    text: i18n("Close Linked from")
                    onClicked: panel.app.linksOpen = false
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "linksList"
                clip: true
                model: panel.linked.concat(panel.mentions)
                section.property: "group"
                section.delegate: Kirigami.ListSectionHeader {
                    required property string section
                    width: ListView.view.width
                    text: section === "linked"
                        ? i18np("Links to this page (%1 page)", "Links to this page (%1 pages)", panel.pageCount(panel.linked))
                        : i18np("Unlinked mentions (%1 page)", "Unlinked mentions (%1 pages)", panel.pageCount(panel.mentions))
                }
                delegate: QQC2.ItemDelegate {
                    id: row
                    required property var modelData
                    width: ListView.view.width
                    onClicked: panel.app.revealLinkSource(modelData)
                    QQC2.ToolTip.text: modelData.group === "linked" ? i18n("Open %1 at the link", modelData.title || i18n("Untitled"))
                                                                    : i18n("Open %1 at the mention", modelData.title || i18n("Untitled"))
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay * 2
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        Kirigami.Icon {
                            Layout.alignment: Qt.AlignTop
                            implicitWidth: Kirigami.Units.iconSizes.small
                            implicitHeight: implicitWidth
                            source: Icons.get(row.modelData.group === "linked" ? "insert-link" : "format-text-underline")
                            opacity: 0.7
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.modelData.title || i18n("Untitled")
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.modelData.text || i18n("(empty)")
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.modelData.notebook + "  ›  " + row.modelData.section
                                font: Kirigami.Theme.smallFont
                                opacity: 0.7
                                elide: Text.ElideRight
                            }
                        }
                        QQC2.Button {
                            objectName: "linkMention"
                            Layout.alignment: Qt.AlignTop
                            visible: row.modelData.group === "mentions"
                            text: i18nc("@action:button turn a mention into a link", "Link")
                            icon.source: Icons.get("insert-link"); icon.color: "transparent"
                            onClicked: panel.app.linkMentions([row.modelData])
                            QQC2.ToolTip.text: row.modelData.count > 1
                                ? i18n("Turn the %1 mentions in this text box into links", row.modelData.count)
                                : i18n("Turn this mention into a link")
                            QQC2.ToolTip.visible: hovered
                            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        }
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0
                    icon.source: Icons.get("insert-link"); icon.color: "transparent"
                    text: panel.pageId ? i18n("Nothing links here yet") : i18n("No page open")
                    explanation: panel.pageId ? i18n("Type [[ in a text box to link to a page, or use Copy Link to Page") : ""
                }
            }
        }

        Kirigami.Separator { Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            QQC2.CheckBox {
                id: showMentions
                Layout.fillWidth: true
                text: i18n("Unlinked mentions")
                checked: true
                QQC2.ToolTip.text: i18n("Also list pages that use the title “%1” without linking it", panel.pageTitle)
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
            QQC2.Button {
                objectName: "linkAllMentions"
                text: i18n("Link All")
                icon.source: Icons.get("insert-link"); icon.color: "transparent"
                enabled: panel.mentions.length > 0
                onClicked: panel.app.linkMentions(panel.mentions)
                QQC2.ToolTip.text: i18n("Turn every unlinked mention into a link to this page")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}