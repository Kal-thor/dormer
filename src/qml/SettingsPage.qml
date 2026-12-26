// SPDX-License-Identifier: GPL-3.0-or-later
// App settings. Each choice: a sensible default, a few presets, and a custom option where it makes sense.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import Dormer

FormCard.FormCardPage {
    id: page

    required property var app      // the main window (presets, settings, actions)
    readonly property var s: app.appSettings
    // Android: folders come back as content:// (SAF) URIs that the file-based storage can't use yet,
    // and file:// URLs can't be opened by other apps. Hide those actions there for now.
    readonly property bool android: Qt.platform.os === "android"

    title: i18nc("@title:window", "Settings")

    // Asked for storage access to move the notebooks: carry on once Android grants it.
    property bool wantShared: false
    Connections {
        target: Platform
        function onStorageAccessChanged() {
            if (page.wantShared && Platform.storageAccess) {
                page.wantShared = false
                page.app.useSharedStorage()
            }
        }
    }

    function indexOfKey(list, key) {
        for (let i = 0; i < list.length; ++i)
            if (list[i].key === key)
                return i
        return 0
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Notebooks") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            text: i18n("Notebook folder")
            description: page.app.libraryPath
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            id: changeFolder
            text: i18n("Choose Another Folder…")
            description: page.app.libraryLocked
                ? i18n("Set by the DORMER_LIBRARY environment variable for this run.")
                : i18n("Notebooks are plain folders. Point this at a synced folder (Syncthing, Nextcloud…) to use them on several devices.")
            icon.source: Icons.get("folder-open"); icon.color: "transparent"
            visible: !page.android
            enabled: !page.app.libraryLocked
            onClicked: folderDialog.open()
        }
        FormCard.FormButtonDelegate {
            text: i18n("Use the Default Folder")
            description: page.app.defaultLibraryPath
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
            visible: !page.android && !page.app.libraryLocked && page.app.libraryPath !== page.app.defaultLibraryPath
            onClicked: page.app.setLibraryPath("")
        }
        // Android: the app's own folder (private, removed on uninstall) or Documents/Dormer, which Syncthing can sync
        FormCard.FormButtonDelegate {
            readonly property bool inUse: page.app.libraryPath === Platform.sharedLibraryPath
            visible: page.android && !page.app.libraryLocked
            enabled: !inUse
            text: inUse ? i18n("Notebooks are in shared storage") : i18n("Keep Notebooks in Shared Storage")
            description: inUse ? i18n("Syncthing and file managers can see %1.", Platform.sharedLibraryPath)
                : Platform.storageAccess ? i18n("Copies your notebooks to %1, where Syncthing can sync them.", Platform.sharedLibraryPath)
                : i18n("Lets Syncthing sync your notebooks (%1). Android will ask you to allow “All files access” for Dormer.", Platform.sharedLibraryPath)
            icon.source: Icons.get("folder-sync"); icon.color: "transparent"
            onClicked: {
                if (Platform.storageAccess) {
                    page.app.useSharedStorage()
                } else {
                    page.wantShared = true
                    Platform.requestStorageAccess()
                }
            }
        }
        FormCard.FormButtonDelegate {
            visible: page.android && !page.app.libraryLocked && page.app.libraryPath !== page.app.defaultLibraryPath
            text: i18n("Use App Storage")
            description: i18n("Private to Dormer and not synced; removed if Dormer is uninstalled")
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
            onClicked: page.app.setLibraryPath("")
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            visible: !page.android
            text: i18n("Open Folder in File Manager")
            icon.source: Icons.get("system-file-manager"); icon.color: "transparent"
            onClicked: Qt.openUrlExternally("file://" + page.app.libraryPath)
        }
    }

    SyncSettings { app: page.app }

    FormCard.FormHeader { title: i18nc("@title:group", "Layout") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            text: i18n("Icon style")
            model: [i18n("Chisel"), i18n("Ink"), i18n("Block"), i18n("OneNote")]
            currentIndex: Icons.index
            onActivated: (i) => Icons.prefs.family = Icons.families[i]
        }
        FormCard.FormComboBoxDelegate {
            id: accentCombo
            text: i18n("Icon accent")
            visible: Icons.canTint
            model: Icons.accents
            textRole: "label"
            currentIndex: Icons.accentIndex
            onActivated: (i) => {
                const key = Icons.accents[i].key
                if (key === "custom")
                    iconColor.openPicker()
                else
                    Icons.prefs.accentMode = key
            }
        }
        FormCard.FormButtonDelegate {
            visible: Icons.canTint && Icons.prefs.accentMode === "custom"
            text: i18n("Change custom accent…")
            description: Icons.prefs.customAccent
            icon.source: Icons.get("color-picker"); icon.color: "transparent"
            onClicked: iconColor.openPicker()
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Draw tab pen pictures")
            description: i18n("Also under Draw ▸ Add Pen ▸ Pen Icons")
            model: [i18n("Dormer: pens drawn in their ink"), i18n("OneNote: outlined pens with coloured bands and tips")]
            currentIndex: page.app.penLook === "onenote" ? 1 : 0
            onActivated: (i) => page.app.setPenLook(i === 1 ? "onenote" : "dormer")
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Notebooks, sections and pages")
            model: page.app.layouts
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.layouts, page.s.layout)
            onActivated: (i) => page.s.layout = page.app.layouts[i].key
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("One pane at a time (phone layout)")
            description: i18n("Notebooks, then pages, then the page, with a back arrow")
            model: page.app.compactModes
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.compactModes, page.s.compactMode)
            onActivated: (i) => page.s.compactMode = page.app.compactModes[i].key
        }
        FormCard.FormSwitchDelegate {
            text: i18n("New page and section buttons in the header")
            description: i18n("Otherwise use the page list, right-click menus, or Ctrl+N, Ctrl+Shift+N, Ctrl+T")
            checked: page.s.headerNewButtons
            onToggled: page.s.headerNewButtons = checked
        }
        FormCard.FormSwitchDelegate {
            text: i18n("Click the open ribbon tab to fold it")
            description: i18n("Hides the row of tools for more room; click any tab to bring it back")
            checked: page.s.ribbonFoldOnClick
            onToggled: page.s.ribbonFoldOnClick = checked
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Ribbon tools that don't fit the window")
            description: i18n("The row can always be scrolled with the mouse wheel or by dragging")
            model: page.app.ribbonOverflows
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.ribbonOverflows, page.s.ribbonOverflow)
            onActivated: (i) => page.s.ribbonOverflow = page.app.ribbonOverflows[i].key
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Full Page: title and ribbon from the top strip")
            description: i18n("Rest the pointer on the thin bar at the top in Full Page (F11). Right-click the bar to switch.")
            model: page.app.fullPageReveals
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.fullPageReveals, page.s.fullPageReveal)
            onActivated: (i) => page.s.fullPageReveal = page.app.fullPageReveals[i].key
        }
        FormCard.FormSwitchDelegate {
            text: i18n("Show names on collapsed panes")
            description: i18n("Writes the notebook and section name down the thin strip of a folded pane")
            checked: page.s.railNames
            onToggled: page.s.railNames = checked
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Text") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            text: i18n("Default font")
            description: i18n("For text without a font of its own")
            trailing: FontButton {
                objectName: "settingsFont"
                showOther: page.s.showOtherFonts
                family: page.app.noteFamily
                onPicked: (f) => page.s.textFamily = f   // "" = the system font
            }
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormTextDelegate {
            text: i18n("Default size")
            description: i18n("Headings grow with it")
            trailing: SizeButton {
                objectName: "settingsFontSize"
                size: page.app.noteSize
                onPicked: (sz) => page.s.textSize = Math.abs(sz - Kirigami.Theme.defaultFont.pointSize) < 0.01 ? 0 : sz
            }
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormTextDelegate {
            text: i18n("Page title font")
            description: i18n("A page can still have its own: click its title, then use the font boxes")
            trailing: FontButton {
                objectName: "settingsTitleFont"
                showOther: page.s.showOtherFonts
                family: page.app.titleFamily
                defaultFamily: page.app.noteFamily       // the default font: titles follow it
                onPicked: (f) => page.s.titleFontFamily = f
            }
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormTextDelegate {
            text: i18n("Page title size")
            trailing: SizeButton {
                objectName: "settingsTitleFontSize"
                size: page.app.titleSize
                onPicked: (sz) => page.s.titleFontSize = Math.abs(sz - page.app.defaultTitleSize) < 0.01 ? 0 : sz
            }
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: i18n("List fonts for other languages and symbols")
            description: i18n("Arabic, Chinese, Thai… and symbol fonts at the end of the font list. Typing a font's full name still finds it.")
            checked: page.s.showOtherFonts
            onToggled: page.s.showOtherFonts = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormTextDelegate {
            text: i18n("The quick brown fox jumps over the lazy dog")
            textItem.font.family: page.app.noteFamily
            textItem.font.pointSize: page.app.noteSize
            description: i18n("Text you've given its own font or size keeps it. Applies on this device.")
        }
        FormCard.FormButtonDelegate {
            visible: page.s.textFamily !== "" || page.s.textSize > 0 || page.s.titleFontFamily !== "" || page.s.titleFontSize > 0
            text: i18n("Use the System Font")
            description: Kirigami.Theme.defaultFont.family + ", " + Kirigami.Theme.defaultFont.pointSize + " pt"
            onClicked: { page.s.textFamily = ""; page.s.textSize = 0; page.s.titleFontFamily = ""; page.s.titleFontSize = 0 }
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Pens") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            text: i18n("Pens on the Draw ribbon")
            description: i18n("Click the pen in hand to change its kind, thickness, colour or effect; Add Pen makes a new one.")
        }
        FormCard.FormButtonDelegate {
            text: i18n("Reset to the Default Pens")
            description: i18n("Ink, blue, red, pencil, galaxy, lava, and yellow and green highlighters")
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
            onClicked: page.app.resetPens()
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormComboBoxDelegate {
            id: steadyCombo
            readonly property var presets: page.app.steadinessPresets
            readonly property int preset: presets.findIndex(p => Math.abs(p.key - page.app.steadiness) < 0.01)
            property bool customChosen: false
            readonly property bool custom: customChosen || preset < 0
            text: i18n("Steady strokes")
            description: i18n("Evens out the wobble of quick strokes, mostly drawn with a mouse or touchpad. Corners stay sharp; your ink is saved as you drew it.")
            model: presets.map(p => p.label).concat([i18nc("stroke smoothing", "Custom")])
            currentIndex: custom ? presets.length : preset
            onActivated: (i) => {
                customChosen = i === presets.length
                if (!customChosen)
                    page.app.setSteadiness(presets[i].key)
            }
        }
        FormCard.AbstractFormDelegate {
            visible: steadyCombo.custom
            background: null
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label { text: i18nc("stroke smoothing", "Less") }
                QQC2.Slider {
                    Layout.fillWidth: true
                    from: 0; to: 6; stepSize: 0.1
                    value: page.app.steadiness
                    onMoved: page.app.setSteadiness(Math.round(value * 10) / 10)
                }
                QQC2.Label { text: i18nc("stroke smoothing", "More") }
                QQC2.Label {
                    text: page.app.steadiness.toFixed(1)
                    Layout.minimumWidth: Kirigami.Units.gridUnit * 1.5
                    horizontalAlignment: Text.AlignRight
                }
            }
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Spelling") }
    FormCard.FormCard {
        FormCard.FormSwitchDelegate {
            text: i18n("Check spelling as you type")
            description: Spelling.available ? i18n("Misspelled words get a red underline; right-click one for suggestions")
                                            : i18n("No dictionary is installed. On Arch: hunspell-en_us (or your language)")
            enabled: Spelling.available
            checked: Spelling.available && Spelling.enabled
            onToggled: Spelling.enabled = checked
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Language")
            visible: Spelling.available
            enabled: Spelling.enabled
            model: Spelling.languages
            textRole: "name"
            currentIndex: Math.max(0, Spelling.languages.findIndex(l => l.code === Spelling.language))
            onActivated: (i) => Spelling.language = Spelling.languages[i].code
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "New pages") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            text: i18n("Lines")
            model: page.app.pagePatterns
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.pagePatterns, page.s.pagePattern)
            onActivated: (i) => page.s.pagePattern = page.app.pagePatterns[i].key
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormComboBoxDelegate {
            text: i18n("Line spacing")
            enabled: page.s.pagePattern !== "plain"
            model: page.app.pageSpacings
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.pageSpacings, page.s.pageSpacing)
            onActivated: (i) => page.s.pageSpacing = page.app.pageSpacings[i].key
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormComboBoxDelegate {
            id: paperCombo
            text: i18n("Page colour")
            model: page.app.pagePapers
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.pagePapers, page.s.pagePaper)
            onActivated: (i) => {
                const key = page.app.pagePapers[i].key
                if (key === "custom") {
                    colorDialog.selectedColor = page.s.pagePaperColor
                    colorDialog.open()
                } else {
                    page.s.pagePaper = key
                }
            }
        }
        FormCard.FormTextDelegate {
            visible: page.s.pagePaper === "custom"
            text: i18n("Custom colour")
            description: page.s.pagePaperColor
            trailing: Rectangle {
                implicitWidth: Kirigami.Units.gridUnit * 2
                implicitHeight: Kirigami.Units.gridUnit
                radius: Kirigami.Units.cornerRadius
                color: page.s.pagePaperColor
                border.color: Kirigami.Theme.disabledTextColor
            }
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormTextDelegate {
            description: i18n("Each page can still choose its own look from the Page button above the page.")
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Daily notes") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            id: dailySectionCombo
            text: i18n("Section")
            property var choices: []
            function refresh() {
                choices = [{ key: "", label: i18n("“Daily Notes” in the current notebook (made when needed)") }]
                    .concat(page.app.appLibrary.sectionList().map(s => ({ key: s.id, label: s.where })))
            }
            Component.onCompleted: refresh()
            Connections {
                target: page.app.appLibrary
                function onModelReset() { dailySectionCombo.refresh() }
                function onRowsInserted() { dailySectionCombo.refresh() }
            }
            model: choices
            textRole: "label"
            currentIndex: Math.max(0, choices.findIndex(c => c.key === page.s.dailySectionId))
            onActivated: (i) => page.s.dailySectionId = choices[i].key
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormComboBoxDelegate {
            id: dailyTitleCombo
            text: i18n("Title")
            model: page.app.dailyTitleFormats.concat([{ key: "custom", label: i18nc("@item:inlistbox", "Custom…") }])
            textRole: "label"
            property bool custom: false
            readonly property int preset: page.app.dailyTitleFormats.findIndex(f => f.key === page.s.dailyTitleFormat)
            currentIndex: custom || preset < 0 ? page.app.dailyTitleFormats.length : preset
            onActivated: (i) => {
                custom = i >= page.app.dailyTitleFormats.length
                if (!custom)
                    page.s.dailyTitleFormat = page.app.dailyTitleFormats[i].key
                else
                    customTitle.forceActiveFocus()
            }
        }
        FormCard.FormTextFieldDelegate {
            id: customTitle
            visible: dailyTitleCombo.currentIndex === page.app.dailyTitleFormats.length
            label: i18n("Date format")
            text: page.s.dailyTitleFormat
            placeholderText: "dddd d MMMM yyyy"
            onEditingFinished: page.s.dailyTitleFormat = text.trim()
        }
        FormCard.FormTextDelegate {
            visible: customTitle.visible
            description: i18n("Example: %1. d = day, ddd/dddd = weekday, M/MMM/MMMM = month, yy/yyyy = year; other text in 'quotes'.",
                              Qt.locale().toString(new Date(), page.s.dailyTitleFormat || "dddd d MMMM yyyy"))
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormComboBoxDelegate {
            text: i18n("Template")
            readonly property var choices: [{ id: "", name: i18n("Blank") }].concat(page.app.appLibrary.templates)
            model: choices
            textRole: "name"
            currentIndex: Math.max(0, choices.findIndex(t => t.id === page.s.dailyTemplate))
            onActivated: (i) => page.s.dailyTemplate = choices[i].id
        }
        FormCard.FormTextDelegate {
            description: i18n("Ctrl+Shift+D (or Insert ▸ Daily Note) opens today's note. A daily note shows ‹ › to step to the notes before and after it, and a calendar to pick any day. Notes keep their date when renamed or moved.")
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Saving") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            text: i18n("Save changes after")
            model: page.app.autosaveDelays
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.autosaveDelays, page.s.autosaveDelay)
            onActivated: (i) => page.s.autosaveDelay = page.app.autosaveDelays[i].key
        }
        FormCard.FormTextDelegate {
            description: i18n("There is no save button: pages are also saved when you switch pages or close Dormer.")
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Page history") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            id: intervalCombo
            text: i18n("Keep a version")
            // presets + "Custom…" (minutes)
            model: page.app.historyIntervals.concat([{ key: -1, label: i18nc("@item:inlistbox", "Custom…") }])
            textRole: "label"
            currentIndex: {
                const i = page.indexOfKey(page.app.historyIntervals, page.s.historyMinutes)
                return page.app.historyIntervals[i] && page.app.historyIntervals[i].key === page.s.historyMinutes ? i : page.app.historyIntervals.length
            }
            onActivated: (i) => {
                if (i < page.app.historyIntervals.length)
                    page.s.historyMinutes = page.app.historyIntervals[i].key
                else
                    customMinutes.forceActiveFocus()
            }
        }
        FormCard.FormSpinBoxDelegate {
            id: customMinutes
            visible: intervalCombo.currentIndex === page.app.historyIntervals.length
            label: i18n("Minutes between versions")
            from: 1
            to: 24 * 60
            value: page.s.historyMinutes
            onValueChanged: if (visible) page.s.historyMinutes = value
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Keep versions for")
            enabled: page.s.historyMinutes > 0
            model: page.app.historyRetention
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.historyRetention, page.s.historyKeepDays)
            onActivated: (i) => page.s.historyKeepDays = page.app.historyRetention[i].key
        }
        FormCard.FormComboBoxDelegate {
            text: i18n("Show history as")
            model: page.app.historyStyles
            textRole: "label"
            currentIndex: page.indexOfKey(page.app.historyStyles, page.s.historyStyle)
            onActivated: (i) => page.s.historyStyle = page.app.historyStyles[i].key
        }
        FormCard.FormTextDelegate {
            description: i18n("A version is kept when you come back to a page after a while, and before any restore. All versions from today stay; older ones are thinned to one per hour, then per day, then per week. Versions are plain files in each notebook's hidden .history folder.")
        }
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Unused pictures and files") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            id: hintCombo
            text: i18n("Point them out once they add up to")
            model: page.app.tidyHintSizes.concat([{ key: -1, label: i18nc("@item:inlistbox", "Custom…") }])
            textRole: "label"
            currentIndex: {
                const l = page.app.tidyHintSizes, i = page.indexOfKey(l, page.s.tidyHintMB)
                return l[i].key === page.s.tidyHintMB ? i : l.length
            }
            onActivated: (i) => {
                if (i < page.app.tidyHintSizes.length)
                    page.s.tidyHintMB = page.app.tidyHintSizes[i].key
                else
                    customHint.forceActiveFocus()
            }
        }
        FormCard.FormSpinBoxDelegate {
            id: customHint
            visible: hintCombo.currentIndex === page.app.tidyHintSizes.length
            label: i18n("Megabytes")
            from: 1
            to: 100000
            value: Math.max(1, page.s.tidyHintMB)
            onValueChanged: if (visible) page.s.tidyHintMB = value
        }
        FormCard.FormComboBoxDelegate {
            id: autoCombo
            text: i18n("Move them to the trash after they've been unused for")
            model: page.app.autoTidyAges.concat([{ key: -1, label: i18nc("@item:inlistbox", "Custom…") }])
            textRole: "label"
            currentIndex: {
                const l = page.app.autoTidyAges, i = page.indexOfKey(l, page.s.autoTidyDays)
                return l[i].key === page.s.autoTidyDays ? i : l.length
            }
            onActivated: (i) => {
                if (i < page.app.autoTidyAges.length)
                    page.s.autoTidyDays = page.app.autoTidyAges[i].key
                else
                    customDays.forceActiveFocus()
            }
        }
        FormCard.FormSpinBoxDelegate {
            id: customDays
            visible: autoCombo.currentIndex === page.app.autoTidyAges.length
            label: i18n("Days")
            from: 1
            to: 3650
            value: Math.max(1, page.s.autoTidyDays)
            onValueChanged: if (visible) page.s.autoTidyDays = value
        }
        FormCard.FormTextDelegate {
            description: i18n("Pictures and files you've removed from every page stay in the notebook until it's tidied, so undo keeps working. Dormer checks a few seconds after a notebook opens, without slowing anything down. Tidied files go to the notebook's trash, where Trash… can put them back. The days count from when this device first noticed a file was unused, so a picture still arriving from another device before its page is never tidied away.")
        }
    }

    FolderDialog {
        id: folderDialog
        title: i18nc("@title:window", "Notebook Folder")
        currentFolder: "file://" + page.app.libraryPath
        onAccepted: page.app.setLibraryPath(selectedFolder.toString().replace(/^file:\/\//, ""))
    }

    ColorDialog {
        id: iconColor
        title: i18n("Icon Accent")
        function openPicker() {
            selectedColor = Icons.prefs.customAccent
            open()
        }
        onAccepted: {
            Icons.prefs.customAccent = selectedColor.toString()
            Icons.prefs.accentMode = "custom"
        }
        onRejected: accentCombo.currentIndex = Qt.binding(() => Icons.accentIndex)
    }
    ColorDialog {
        id: colorDialog
        title: i18nc("@title:window", "Page Colour")
        onAccepted: {
            page.s.pagePaperColor = selectedColor.toString()
            page.s.pagePaper = "custom"
        }
        onRejected: paperCombo.currentIndex = page.indexOfKey(page.app.pagePapers, page.s.pagePaper)
    }
}