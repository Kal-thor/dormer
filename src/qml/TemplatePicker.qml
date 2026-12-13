// SPDX-License-Identifier: GPL-3.0-or-later
// New Page from Template: Blank, the built-in presets and the user's own templates as page miniatures.
// Click one to make the page; right-click for the section default, rename and delete.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

Kirigami.Dialog {
    id: dlg
    required property var library
    // where the page goes: a section (or a page, for a subpage)
    property var target: null
    property bool asSubpage: false
    signal picked(string templateId)

    title: asSubpage ? i18nc("@title:dialog", "New Subpage from Template") : i18nc("@title:dialog", "New Page from Template")
    standardButtons: Kirigami.Dialog.NoButton
    preferredWidth: Kirigami.Units.gridUnit * 46
    preferredHeight: Kirigami.Units.gridUnit * 50
    padding: Kirigami.Units.largeSpacing

    property var items: []
    readonly property var sectionIndex: target ? library.sectionOf(target) : null
    readonly property string sectionName: sectionIndex && sectionIndex.valid ? library.nameAt(sectionIndex) : ""
    property string sectionDefault: ""

    function refresh() {
        items = [{ id: "", name: i18n("Blank"), description: i18n("An empty page"), builtin: true }].concat(library.templates)
        sectionDefault = sectionIndex && sectionIndex.valid ? library.sectionTemplate(sectionIndex) : ""
    }
    onOpened: { refresh(); grid.forceActiveFocus() }
    Connections {
        target: dlg.library
        function onTemplatesChanged() { if (dlg.opened) dlg.refresh() }
    }

    customFooterActions: [
        Kirigami.Action {
            text: i18n("Cancel")
            icon.source: Icons.get("dialog-cancel"); icon.color: "transparent"
            onTriggered: dlg.close()
        }
    ]

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.8
            text: i18n("Pick a starting point for the new page in “%1”. Save any page as a template from the ⋮ menu (Save Page as Template…). Right-click a template for more.", dlg.sectionName)
        }

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: cellHeight
            Layout.preferredHeight: Math.ceil(count / Math.max(1, Math.floor(width / cellWidth))) * cellHeight
            clip: true
            model: dlg.items
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 13))))
            cellHeight: Kirigami.Units.gridUnit * 13
            keyNavigationEnabled: true
            QQC2.ScrollBar.vertical: QQC2.ScrollBar {}
            Keys.onReturnPressed: if (currentIndex >= 0) dlg.picked(dlg.items[currentIndex].id)
            Keys.onEnterPressed: if (currentIndex >= 0) dlg.picked(dlg.items[currentIndex].id)

            delegate: QQC2.ItemDelegate {
                id: card
                required property var modelData
                required property int index
                objectName: "templateCard_" + (modelData.id || "blank")
                width: grid.cellWidth - Kirigami.Units.smallSpacing
                height: grid.cellHeight - Kirigami.Units.smallSpacing
                highlighted: GridView.isCurrentItem && grid.activeFocus
                hoverEnabled: true
                onClicked: dlg.picked(modelData.id)
                QQC2.ToolTip.visible: hovered && modelData.description.length > 0
                QQC2.ToolTip.text: modelData.description
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                TapHandler {
                    acceptedButtons: Qt.RightButton
                    // touch taps ignore acceptedButtons, so without this every tap opened the menu
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                    onTapped: { cardMenu.item = card.modelData; cardMenu.popup() }
                }

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing
                    TemplatePreview {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        page: card.modelData.id ? dlg.library.templatePreview(card.modelData.id, dlg.target) : ({})
                        assetsRoot: dlg.library.templatesDir()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: card.modelData.name
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Kirigami.Icon {
                            visible: card.modelData.id === dlg.sectionDefault
                            source: Icons.get("starred-symbolic")
                            implicitWidth: Kirigami.Units.iconSizes.small
                            implicitHeight: implicitWidth
                            QQC2.ToolTip.visible: starHover.hovered
                            QQC2.ToolTip.text: i18n("New pages in this section start from it")
                            HoverHandler { id: starHover }
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        text: card.modelData.builtin ? card.modelData.description : i18n("Your template")
                        font: Kirigami.Theme.smallFont
                        opacity: 0.7
                        elide: Text.ElideRight
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dlg.sectionName.length > 0
            QQC2.Label {
                text: i18n("New pages in “%1” start from:", dlg.sectionName)
            }
            QQC2.ComboBox {
                id: defaultCombo
                objectName: "sectionTemplateCombo"
                Layout.preferredWidth: Kirigami.Units.gridUnit * 14
                model: dlg.items
                textRole: "name"
                currentIndex: Math.max(0, dlg.items.findIndex(t => t.id === dlg.sectionDefault))
                onActivated: (i) => dlg.setDefault(dlg.items[i].id)
            }
            Item { Layout.fillWidth: true }
        }
    }

    function setDefault(id) {
        library.setSectionTemplate(sectionIndex, id)
        sectionDefault = id
    }

    QQC2.Menu {
        id: cardMenu
        property var item: ({})
        QQC2.MenuItem {
            text: cardMenu.item.id === dlg.sectionDefault ? i18n("New Pages in “%1” Start Blank", dlg.sectionName)
                                                           : i18n("Use for New Pages in “%1”", dlg.sectionName)
            icon.source: Icons.get("starred-symbolic"); icon.color: "transparent"
            enabled: dlg.sectionName.length > 0 && !(cardMenu.item.id === "" && dlg.sectionDefault === "")
            onTriggered: dlg.setDefault(cardMenu.item.id === dlg.sectionDefault ? "" : cardMenu.item.id)
        }
        QQC2.MenuSeparator { visible: !cardMenu.item.builtin }
        QQC2.MenuItem {
            visible: !cardMenu.item.builtin
            height: visible ? implicitHeight : 0
            text: i18n("Rename…")
            icon.source: Icons.get("edit-rename"); icon.color: "transparent"
            onTriggered: { renameDialog.item = cardMenu.item; renameField.text = cardMenu.item.name; renameDialog.open() }
        }
        QQC2.MenuItem {
            visible: !cardMenu.item.builtin
            height: visible ? implicitHeight : 0
            text: i18n("Delete Template")
            icon.source: Icons.get("edit-delete"); icon.color: "transparent"
            onTriggered: { deleteDialog.item = cardMenu.item; deleteDialog.open() }
        }
    }

    Kirigami.PromptDialog {
        id: renameDialog
        property var item: ({})
        title: i18nc("@title:dialog", "Rename Template")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onOpened: { renameField.forceActiveFocus(); renameField.selectAll() }
        onAccepted: if (renameField.text.trim().length > 0) dlg.library.renameTemplate(item.id, renameField.text)
        QQC2.TextField {
            id: renameField
            onAccepted: renameDialog.accept()
        }
    }

    Kirigami.PromptDialog {
        id: deleteDialog
        property var item: ({})
        title: i18nc("@title:dialog", "Delete Template")
        subtitle: i18n("Delete the template “%1”? Pages already made from it stay as they are.", item.name || "")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: dlg.library.removeTemplate(item.id)
    }
}