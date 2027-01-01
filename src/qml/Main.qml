// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import org.kde.kirigami as Kirigami
import Dormer

Kirigami.ApplicationWindow {
    id: root

    width: Kirigami.Units.gridUnit * 72
    height: Kirigami.Units.gridUnit * 46
    // narrow windows (and phones) switch to the one-pane phone layout, so the window can get this small
    minimumWidth: Kirigami.Units.gridUnit * 18
    minimumHeight: Kirigami.Units.gridUnit * 20
    title: pageDoc.loaded
        ? i18nc("@title:window %1 is the page title", "%1 — Dormer", pageDoc.title.length > 0 ? pageDoc.title : i18n("Untitled page"))
        : i18nc("@title:window", "Dormer")

    // Path of the node the user last picked (notebook dir, section dir or page file).
    property string currentPath: ""
    // Derived context for the tab/pane layouts; refreshed by updateContext().
    property string currentSectionPath: ""
    property string currentNotebookPath: ""

    // Sidebar layout presets. Add one by adding a Component below and an entry here.
    readonly property var layouts: [
        { key: "tree", label: i18nc("@option:radio sidebar layout", "Tree"), component: treeLayout },
        { key: "tabs", label: i18nc("@option:radio sidebar layout", "Section tabs"), component: tabsLayout },
        { key: "panes", label: i18nc("@option:radio sidebar layout", "Two panes"), component: panesLayout }
    ]
    // Page look presets. Add one with a single entry; "custom" opens a colour picker.
    readonly property var pagePatterns: [
        { key: "plain", label: i18nc("@item:inmenu page pattern", "Plain") },
        { key: "ruled", label: i18nc("@item:inmenu page pattern", "Ruled") },
        { key: "grid", label: i18nc("@item:inmenu page pattern", "Grid") },
        { key: "dots", label: i18nc("@item:inmenu page pattern", "Dots") }
    ]
    readonly property var pageSpacings: [
        { key: 20, label: i18nc("@item:inmenu line spacing", "Narrow") },
        { key: 28, label: i18nc("@item:inmenu line spacing", "Medium") },
        { key: 40, label: i18nc("@item:inmenu line spacing", "Wide") }
    ]
    readonly property var pagePapers: [
        { key: "theme", label: i18nc("@item:inmenu page colour", "Follow colour scheme") },
        { key: "paper", label: i18nc("@item:inmenu page colour", "Warm paper"), color: "#fbf8ef" },
        { key: "white", label: i18nc("@item:inmenu page colour", "White"), color: "#ffffff" },
        { key: "night", label: i18nc("@item:inmenu page colour", "Night"), color: "#1d2027" },
        { key: "custom", label: i18nc("@item:inmenu page colour", "Custom…") }
    ]
    readonly property var pageDefaults: ({ pattern: settings.pagePattern, spacing: settings.pageSpacing,
                                           paper: settings.pagePaper, paperColor: settings.pagePaperColor })
    function setPageDefaults(bg) {
        settings.pagePattern = bg.pattern
        settings.pageSpacing = bg.spacing
        settings.pagePaper = bg.paper
        settings.pagePaperColor = bg.paperColor
    }

    // Small screens: one pane at a time (notebooks › pages › page). "auto" switches by window width.
    readonly property var compactModes: [
        { key: "auto", label: i18nc("@option:radio phone layout", "Automatic (narrow windows and phones)") },
        { key: "always", label: i18nc("@option:radio phone layout", "Always") },
        { key: "never", label: i18nc("@option:radio phone layout", "Never") }
    ]
    readonly property bool compact: settings.compactMode === "always"
        || (settings.compactMode === "auto" && root.width < Kirigami.Units.gridUnit * 40)
    // phone layout: 0 = notebooks and sections, 1 = pages of the section, 2 = the page
    property int mobileLevel: 2
    readonly property var mobileTitles: [i18n("Notebooks"), lib.nameAt(lib.indexForPath(root.currentSectionPath)) || i18n("Pages"),
                                         pageDoc.loaded ? (pageDoc.title.length > 0 ? pageDoc.title : i18n("Untitled page")) : i18n("Dormer")]
    function mobileUp() {
        if (mobileLevel > 0)
            mobileLevel = mobileLevel - 1
    }
    // Android's Back key (main.cpp filters it on the window): close an open layer (Settings) or go up a level
    // in the phone layout; false lets Back close the app as usual
    function backRequested() {
        if (root.pageStack.layers.depth > 1) {
            root.pageStack.layers.pop()
            return true
        }
        if (root.compact && root.mobileLevel > 0) {
            root.mobileUp()
            return true
        }
        return false
    }

    function layoutComponent(key) {
        for (const l of layouts)
            if (l.key === key)
                return l.component
        return treeLayout
    }

    function updateContext() {
        const idx = lib.indexForPath(root.currentPath)
        root.currentSectionPath = lib.pathAt(lib.sectionOf(idx))
        root.currentNotebookPath = lib.pathAt(lib.notebookOf(idx))
    }

    property alias appSettings: settings
    readonly property var appLibrary: lib
    readonly property bool libraryLocked: lib.environmentOverride
    readonly property string defaultLibraryPath: lib.defaultPath
    readonly property string libraryPath: lib.rootPath
    readonly property var autosaveDelays: [
        { key: 300, label: i18nc("@item:inlistbox autosave delay", "Right away (0.3 s)") },
        { key: 800, label: i18nc("@item:inlistbox autosave delay", "A moment (0.8 s)") },
        { key: 3000, label: i18nc("@item:inlistbox autosave delay", "A pause in typing (3 s)") }
    ]

    // Android: move the library to shared storage (Documents/Dormer) so Syncthing can sync it.
    function useSharedStorage() {
        const target = Platform.sharedLibraryPath
        if (target.length === 0)
            return
        pageDoc.save()
        const copied = lib.copyLibraryTo(target)
        setLibraryPath(target)
        if (copied)
            showPassiveNotification(i18n("Notebooks copied to %1. The old copy in app storage is kept until you uninstall.", target), "long")
    }
    function setLibraryPath(path) {
        pageDoc.save()
        pageDoc.path = ""
        settings.libraryPath = path
        lib.rootPath = path.length > 0 ? path : lib.defaultPath
        lib.ensureStarterContent()
        root.currentPath = ""
        open(lib.firstPage(lib.firstIndex()))
        showPassiveNotification(i18n("Notebook folder: %1", lib.rootPath))
    }

    Settings {
        id: settings
        category: "Session"
        property string lastPath: ""
        property real sidebarWidth: Kirigami.Units.gridUnit * 16
        property string layout: "panes"
        property string compactMode: "auto"
        // New Page / Subpage / Section buttons in the window header (also in the page lists and right-click menus)
        property bool headerNewButtons: false
        // the notebook/section name written sideways on a collapsed pane
        property bool railNames: false
        // clicking the ribbon tab that's already open folds its tools away
        property bool ribbonFoldOnClick: true
        // ribbon tools that don't fit the window: see ribbonOverflows
        property string ribbonOverflow: "both"
        // Full Page: the title and ribbon coming back from the top strip push the page down, or float over it
        property string fullPageReveal: "push"
        // the notebook and page panes hidden with the Notebooks button (top right of the page)
        property bool navHidden: false
        // Full Page's floating Draw toolbar left open (OneNote keeps it until closed)
        property bool fullPageDraw: false
        // collapsed sidebar panes (remembered)
        property bool tabsNotebooksCollapsed: false
        property bool panesNotebooksCollapsed: false
        property bool panesListsCollapsed: false
        property string panesExpanded: "[]"
        // pages whose subpages are folded away in the page lists (page ids)
        property string collapsedPages: "[]"
        // notebooks closed on this device (ids, JSON); their files stay in the library folder
        property string closedNotebooks: "[]"
        // default page look (a page can override it; stored in the page file)
        property string pagePattern: "plain"
        property real pageSpacing: 28
        property string pagePaper: "theme"
        property string pagePaperColor: "#f4f1e8"
        property string libraryPath: ""
        property int autosaveDelay: 800
        property int historyMinutes: 10
        property int historyKeepDays: 0
        property string historyStyle: "panel"
        // daily notes: the section they go in (id; "" = a "Daily Notes" section in the current notebook, made when
        // first needed), how they're titled (Qt date format; "" = the locale's long date), and their template
        property string dailySectionId: ""
        property string dailyTitleFormat: ""
        property string dailyTemplate: "builtin:daily"
        // quick switcher and command palette: most recent first (page ids; "group\u0001name" of commands)
        property string recentPages: "[]"
        property string recentCommands: "[]"
        // colours saved in the notebook/section colour dialog (JSON list of "#rrggbb", newest first)
        property string savedColors: "[]"
        // unused pictures and files: point them out once they add up to this many MB (0 = never), move them to the
        // trash once they've been unused this many days (0 = never), and what "Not Now" was said to (notebook id → bytes)
        property real tidyHintMB: 20
        property int autoTidyDays: 0
        property string tidyDismissed: "{}"
        // the font and size of text that has none of its own (text boxes, tables); "" / 0 = the system's
        property string textFamily: ""
        property real textSize: 0
        // the font list's second group (fonts for other scripts, symbols); typing a name still finds them
        property bool showOtherFonts: true
        // page titles without a font of their own: "" = the default font above, 0 = 1.9 × the system size
        property string titleFontFamily: ""
        property real titleFontSize: 0
        // View tab: page titles hidden, pages that follow the colour scheme shown the other way round, kept on top
        property bool hidePageTitle: false
        property bool switchBackground: false
        property bool alwaysOnTop: false
        // Draw tab pen pictures: "dormer" (pens in their ink) or "onenote" (white pens, coloured band and tip)
        property string penLook: "dormer"
    }
    readonly property string penLook: settings.penLook
    function setPenLook(key) { settings.penLook = key }
    // View ▸ Always on Top: Qt's flag (Windows, X11) and, on Plasma Wayland, a KWin script
    readonly property bool alwaysOnTop: settings.alwaysOnTop
    function setAlwaysOnTop(on) {
        settings.alwaysOnTop = on
        root.flags = on ? (root.flags | Qt.WindowStaysOnTopHint) : (root.flags & ~Qt.WindowStaysOnTopHint)
        Platform.setKeepAbove(root.title, on)
    }
    // View ▸ New Quick Note: a new page in the current notebook's "Quick Notes" section (made the first time)
    function newQuickNote() {
        if (pageDoc.dirty) pageDoc.save()
        const id = lib.ensureSection(currentIndex(), i18nc("default section name", "Quick Notes"))
        const sec = id.length > 0 ? lib.indexForPath(lib.pathForId(id)) : null
        if (!sec || !sec.valid) {
            showPassiveNotification(i18n("Make a notebook first"))
            return
        }
        const idx = lib.createPage(sec, "")
        if (idx.valid) {
            open(idx)
            canvas.focusTitle()
        }
    }
    // History ▸ Recent Edits
    function showRecentEdits(days, label) {
        recentEditsDialog.title = i18n("Recent Edits: %1", label)
        recentEditsDialog.rows = lib.recentPages(days)
        recentEditsDialog.open()
    }
    Kirigami.Dialog {
        id: recentEditsDialog
        objectName: "recentEditsDialog"
        property var rows: []
        preferredWidth: Kirigami.Units.gridUnit * 30
        preferredHeight: Math.min(root.height * 0.8, Kirigami.Units.gridUnit * 30)
        standardButtons: Kirigami.Dialog.Close
        ListView {
            id: recentList
            clip: true
            implicitHeight: contentHeight
            model: recentEditsDialog.rows
            QQC2.Label {
                anchors.centerIn: parent
                visible: recentList.count === 0
                text: i18n("No pages were changed in that time.")
                opacity: 0.7
            }
            delegate: QQC2.ItemDelegate {
                required property var modelData
                width: ListView.view.width
                contentItem: ColumnLayout {
                    spacing: 0
                    QQC2.Label { text: modelData.title || i18n("Untitled page"); font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.fillWidth: true }
                    QQC2.Label {
                        text: modelData.notebook + " › " + modelData.section + "  ·  " + new Date(modelData.modified).toLocaleString(Qt.locale(), Locale.ShortFormat)
                        opacity: 0.7; elide: Text.ElideRight; Layout.fillWidth: true
                        font: Kirigami.Theme.smallFont
                    }
                }
                onClicked: {
                    recentEditsDialog.close()
                    const idx = lib.indexForPath(modelData.path)
                    if (idx.valid)
                        root.open(idx)
                }
            }
        }
    }
    // View ▸ Immersive Reader: the page's text, large, with Read Aloud
    function openImmersiveReader() {
        immersiveReader.text = canvas.pageText()
        immersiveReader.heading = pageDoc.title || i18n("Untitled page")
        immersiveReader.open()
    }
    QQC2.Popup {
        id: immersiveReader
        objectName: "immersiveReader"
        property string text: ""
        property string heading: ""
        property real scaleFactor: 1.6
        parent: QQC2.Overlay.overlay
        x: 0; y: 0
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        modal: true
        padding: 0
        onClosed: ReadAloud.stop()
        background: Rectangle { color: "#f6f1e7" }
        contentItem: ColumnLayout {
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                QQC2.ToolButton {
                    icon.source: Icons.get(ReadAloud.speaking && !ReadAloud.paused ? "media-playback-pause" : "media-playback-start"); icon.color: "transparent"
                    text: ReadAloud.speaking && !ReadAloud.paused ? i18n("Pause") : i18n("Read Aloud")
                    display: QQC2.AbstractButton.TextBesideIcon
                    enabled: ReadAloud.available
                    onClicked: ReadAloud.speaking ? (ReadAloud.paused ? ReadAloud.resume() : ReadAloud.pause())
                                                  : ReadAloud.speak(immersiveReader.heading + ".\n" + immersiveReader.text)
                    QQC2.ToolTip.text: ReadAloud.available ? "" : i18n("No text-to-speech voice is installed")
                    QQC2.ToolTip.visible: hovered && !ReadAloud.available
                }
                QQC2.ToolButton {
                    icon.source: Icons.get("media-playback-stop"); icon.color: "transparent"
                    text: i18n("Stop"); display: QQC2.AbstractButton.IconOnly
                    enabled: ReadAloud.speaking
                    onClicked: ReadAloud.stop()
                }
                QQC2.Label { text: i18n("Voice speed"); color: "#3b3b3b" }
                QQC2.Slider { from: 0.5; to: 2.0; value: ReadAloud.rate > 0 ? ReadAloud.rate : 1; onMoved: ReadAloud.rate = value; Layout.preferredWidth: Kirigami.Units.gridUnit * 6 }
                Item { Layout.fillWidth: true }
                QQC2.ToolButton { text: "A−"; onClicked: immersiveReader.scaleFactor = Math.max(1, immersiveReader.scaleFactor - 0.2) }
                QQC2.ToolButton { text: "A+"; onClicked: immersiveReader.scaleFactor = Math.min(3, immersiveReader.scaleFactor + 0.2) }
                QQC2.ToolButton {
                    icon.source: Icons.get("dialog-close"); icon.color: "transparent"
                    text: i18n("Close (Esc)"); display: QQC2.AbstractButton.IconOnly
                    onClicked: immersiveReader.close()
                }
            }
            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: Math.min(parent.width, Kirigami.Units.gridUnit * 40 * immersiveReader.scaleFactor / 1.6)
                    x: (parent.width - width) / 2
                    spacing: Kirigami.Units.largeSpacing * 2
                    Item { implicitHeight: Kirigami.Units.gridUnit }
                    QQC2.Label {
                        Layout.fillWidth: true
                        text: immersiveReader.heading
                        color: "#1d1d1f"
                        wrapMode: Text.Wrap
                        font.pointSize: Kirigami.Theme.defaultFont.pointSize * immersiveReader.scaleFactor * 1.5
                        font.weight: Font.DemiBold
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        text: immersiveReader.text
                        color: "#1d1d1f"
                        wrapMode: Text.Wrap
                        lineHeight: 1.5
                        font.pointSize: Kirigami.Theme.defaultFont.pointSize * immersiveReader.scaleFactor
                    }
                    Item { implicitHeight: Kirigami.Units.gridUnit * 2 }
                }
            }
        }
    }
    readonly property string noteFamily: settings.textFamily || Kirigami.Theme.defaultFont.family
    readonly property real noteSize: settings.textSize > 0 ? settings.textSize : Kirigami.Theme.defaultFont.pointSize
    readonly property string titleFamily: settings.titleFontFamily || noteFamily
    readonly property real defaultTitleSize: Math.round(Kirigami.Theme.defaultFont.pointSize * 1.9)
    readonly property real titleSize: settings.titleFontSize > 0 ? settings.titleFontSize : defaultTitleSize

    // built-in sync (M10): Settings ▸ Sync, header button
    readonly property SyncController cloudSync: cloudSyncCtl
    SyncController {
        id: cloudSyncCtl
        library: lib
        property int shownState: SyncController.Off
        onFirstChoiceNeeded: (remote, local) => firstSyncPicker.show(remote.map(f => ({
            name: f, note: local.indexOf(f) >= 0 ? i18n("also on this device (merged)") : ""
        })))
        onStateChanged: {
            // say it once when something needs the user (not on every retry)
            if (state !== shownState && (state === SyncController.Error || state === SyncController.SignedOut))
                root.showPassiveNotification(i18n("Sync: %1", message))
            shownState = state
        }
    }

    NotebookPicker {
        id: firstSyncPicker
        title: i18nc("@title:window", "Notebooks in Google Drive")
        allText: i18n("All of Them")
        hint: i18n("Google Drive already has notebooks from your other devices. Pick the ones to bring to this device. The notebooks already here sync either way, and you can change this later in Settings ▸ Sync.")
        closePolicy: QQC2.Popup.NoAutoClose
        showCloseButton: false
        // the notebooks this device has itself always sync; this picks what comes over from Drive
        onChosen: (items) => cloudSyncCtl.chooseFirstNotebooks(items.map(i => i.name), false)
        onChosenAll: cloudSyncCtl.chooseFirstNotebooks([], true)
    }

    Library {
        id: lib
        closedNotebooks: root.closedNotebookIds
        onErrorOccurred: (message) => root.showPassiveNotification(message)
        // anything restructured (moves, trash, restore, sync changes on reload): catch up the index
        onModelReset: searchIndex.refresh()
        // file sync: pages edited elsewhere (no structure change) need re-indexing too
        onFilesChanged: searchIndex.refresh()
        onExternallyChanged: root.followExternalChange()
        onUnusedAssetsChecked: (path, result) => root.unusedAssetsChecked(path, result)
        onConflictsFound: (titles) => root.showPassiveNotification(
            i18np("“%2” was changed on two devices at once. Both versions are kept; see the bar above the page.",
                  "%1 pages were changed on two devices at once. Both versions are kept; see the bar above each page.",
                  titles.length, titles[0] || i18n("Untitled")), "long")
    }

    // ---- file sync ----
    readonly property var syncConflicts: lib.conflicts
    // The library changed on disk (another device): find the open page again by id.
    function followExternalChange() {
        const id = pageDoc.pageId
        if (pageDoc.loaded && id.length > 0) {
            pageDoc.checkDisk()
            const target = lib.pathForId(id)
            if (target.length > 0) {
                if (target !== pageDoc.path)
                    pageDoc.relocate(target)
                root.currentPath = target
            } else if (pageDoc.missing) {
                if (pageDoc.dirty && pageDoc.keepDeleted()) {
                    lib.reload()
                    root.currentPath = pageDoc.path
                    showPassiveNotification(i18n("“%1” was deleted on another device while you were editing it. Your version was kept.", pageDoc.title), "long")
                } else {
                    const title = pageDoc.title
                    const section = lib.indexForPath(root.currentSectionPath)
                    pageDoc.path = ""
                    root.currentPath = ""
                    open(section.valid ? section : lib.firstIndex())
                    showPassiveNotification(i18n("“%1” was moved or deleted on another device.", title || i18n("Untitled")))
                    return
                }
            }
        }
        updateContext()
        settings.lastPath = root.currentPath
        if (layoutLoader.item && layoutLoader.item.select)
            layoutLoader.item.select(root.currentIndex())
    }
    function mergeConflict(c) {
        if (!c)
            return
        const r = pageDoc.mergeFrom(c.version)
        pageDoc.save()
        lib.resolveConflict(c.version)
        showPassiveNotification(r.conflicts > 0
            ? i18np("Merged. %1 box was changed on both devices: their version is beside yours. Ctrl+Z undoes the merge.",
                    "Merged. %1 boxes were changed on both devices: their versions are beside yours. Ctrl+Z undoes the merge.", r.conflicts)
            : i18n("Merged. Ctrl+Z undoes it."), "long")
    }
    function compareConflict(c) {
        if (!c)
            return
        history.show()
        history.select(c.version)
    }
    function keepMineConflict(c) {
        if (!c)
            return
        lib.resolveConflict(c.version)
        showPassiveNotification(i18n("Kept this version. Their copy stays in History."))
    }

    SearchIndex {
        id: searchIndex
        rootPath: lib.rootPath
        excludedPaths: lib.closedList.map(n => n.path)
    }

    SearchPopup {
        id: searchPopup
        parent: QQC2.Overlay.overlay
        x: parent ? parent.width - width - Kirigami.Units.largeSpacing : 0
        y: Kirigami.Units.gridUnit * 3
        index: searchIndex
        notebookPath: root.currentNotebookPath
        sectionPath: root.currentSectionPath
        onOpenRequested: (path, query) => {
            root.open(lib.indexForPath(path))
            canvas.showFind(query)
        }
    }

    // ---- used by the ribbon (FormatBar) ----
    readonly property bool historyOpen: history.open
    readonly property bool ribbonFoldOnClick: settings.ribbonFoldOnClick
    // presets for a ribbon row wider than the window (add one with an entry here and a case in FormatBar's RibbonRow)
    readonly property var ribbonOverflows: [
        { key: "both", label: i18nc("@option ribbon overflow", "Arrows and a menu of hidden tools") },
        { key: "arrows", label: i18nc("@option ribbon overflow", "Arrows at the edges") },
        { key: "menu", label: i18nc("@option ribbon overflow", "A menu of hidden tools (⋯)") },
        { key: "scroll", label: i18nc("@option ribbon overflow", "Just scroll (wheel or drag)") }
    ]
    readonly property string ribbonOverflow: settings.ribbonOverflow
    // ---- tags ----
    readonly property var tagDefinitions: lib.tagDefinitions
    readonly property alias searchIndex: searchIndex
    property bool tagsOpen: false
    function toggleTags() { tagsOpen = !tagsOpen }
    onTagsOpenChanged: if (tagsOpen) linksOpen = false
    // ---- Linked from (backlinks) ----
    property bool linksOpen: false
    function toggleLinks() { linksOpen = !linksOpen }
    onLinksOpenChanged: if (linksOpen) tagsOpen = false
    readonly property string currentPageId: pageDoc.loaded ? pageDoc.pageId : ""
    readonly property string currentPageTitle: pageDoc.loaded ? pageDoc.title : ""
    // a row from the Linked from panel: open that page at the paragraph
    function revealLinkSource(r) {
        if (history.open)
            history.close()
        nav.visit(() => {
            if (r.path !== pageDoc.path)
                root.open(lib.indexForPath(r.path))
            pendingReveal = { objectId: r.objectId, source: true, hash: r.hash, text: r.group === "mentions" ? currentPageTitle : r.text }
            revealTimer.tries = 0
            revealTimer.restart()
        })
    }
    // [[New title → "Create page": a page in the current section, not opened. Returns its id.
    function createLinkedPage(title) {
        const sec = lib.indexForPath(currentSectionPath)
        if (!sec.valid)
            return ""
        const idx = lib.createPage(sec, title)
        if (!idx.valid)
            return ""
        searchIndex.pageSaved("", lib.pathAt(idx))
        return lib.idAt(idx)
    }
    // unlinked mentions → links (rows from the panel); other pages are edited on disk, with history
    function linkMentions(rows) {
        const url = LinkHelper.itemUrl("page", pageDoc.pageId)
        let count = 0
        const pages = new Set()
        for (const r of rows) {
            if (r.path === pageDoc.path)
                continue
            const n = LinkHelper.linkMentions(r.path, currentPageTitle, url, r.objectId)
            if (n > 0) {
                count += n
                pages.add(r.path)
                searchIndex.pageSaved(r.path, r.path)
            }
        }
        showPassiveNotification(count > 0 ? i18np("Linked %1 mention", "Linked %1 mentions", count)
                                          + " " + i18np("on %1 page.", "on %1 pages.", pages.size)
                                          + " " + i18n("Each page's History can undo it.")
                                          : i18n("Nothing to link: the text changed since."))
    }
    function customizeTags() { tagsDialog.open() }
    property var pendingReveal: null
    function revealTag(t) {
        if (history.open)
            history.close()
        if (t.path !== pageDoc.path)
            root.open(lib.indexForPath(t.path))
        pendingReveal = t
        revealTimer.tries = 0
        revealTimer.restart()
    }
    Timer {
        id: revealTimer
        property int tries: 0
        interval: 40
        onTriggered: {
            const t = root.pendingReveal
            if (!t)
                return
            const done = t.source ? canvas.revealSource(t.objectId, t.hash, t.text)
                       : t.hash !== undefined ? canvas.revealParagraph(t.objectId, t.paragraph, t.hash)
                       : canvas.revealObject(t.objectId, t.text)
            if (done || ++tries > 25)
                root.pendingReveal = null
            else
                restart()
        }
    }
    // ---- links inside the library (dormer://…, see core/links.h) ----
    readonly property var kindNames: ["notebook", "section", "page", "group"]
    function pageList() { return lib.pageList() }
    // Copy Link to Page / Section / Section Group / Notebook
    function copyItemLink(path) {
        const idx = lib.indexForPath(path)
        if (!idx.valid)
            return
        if (path === pageDoc.path)
            pageDoc.save()
        const kind = lib.kindAt(idx)
        const name = lib.nameAt(idx)
        LinkHelper.copyLink(LinkHelper.itemUrl(kindNames[kind], lib.idAt(idx)), name)
        showPassiveNotification(i18n("Link to “%1” copied. Paste it anywhere with Ctrl+V.", name || i18n("Untitled")))
    }
    // the name a pasted or picked link shows: the page (section, notebook) title
    function linkName(url) {
        const l = LinkHelper.parse(url)
        const info = l.valid ? lib.describeId(l.id) : ({})
        return info.name || url
    }
    // hover text for a link
    function describeLink(url) {
        const l = LinkHelper.parse(url)
        if (!l.valid)
            return url
        const info = lib.describeId(l.id)
        if (!info.path)
            return i18n("Missing: the linked item isn't in your notebooks (deleted, or in the trash)")
        const where = info.where ? "  (" + info.where + ")" : ""
        if (l.object)
            return i18n("Paragraph on “%1”", info.name || i18n("Untitled")) + where
        if (info.kind === "page")
            return i18n("Page “%1”", info.name || i18n("Untitled")) + where
        if (info.kind === "notebook")
            return i18n("Notebook “%1”", info.name)
        return i18n("Section “%1”", info.name) + where
    }
    // Ctrl+click on a dormer:// link: open the page (or section/notebook), select the paragraph. Alt+Left goes back.
    function followLink(url) {
        const l = LinkHelper.parse(url)
        if (!l.valid)
            return
        const info = lib.describeId(l.id)
        if (!info.path) {
            showPassiveNotification(i18n("The linked page isn't in your notebooks any more. It may be in the trash (History ▸ Trash)."))
            return
        }
        if (history.open)
            history.close()
        nav.visit(() => {
            if (info.path !== pageDoc.path)
                root.open(lib.indexForPath(info.path))
            if (l.object) {
                pendingReveal = { objectId: l.object, paragraph: l.paragraph, hash: l.hash }
                revealTimer.tries = 0
                revealTimer.restart()
            }
        })
    }
    // Back / forward between pages visited through links (Alt+Left / Alt+Right, or the header's Back button)
    QtObject {
        id: nav
        property var back: []
        property var forward: []
        function here() { return pageDoc.loaded ? { id: pageDoc.pageId, y: canvas.scrollY } : null }
        function visit(go) {
            const h = here()
            go()
            if (h && h.id !== pageDoc.pageId) {
                back = back.concat([h]).slice(-50)
                forward = []
            }
        }
        function jump(from, to) {
            while (from.length > 0) {
                const t = from[from.length - 1]
                from = from.slice(0, -1)
                const path = lib.pathForId(t.id)
                if (path.length === 0)
                    continue // deleted since
                const h = here()
                if (h)
                    to = to.concat([h])
                if (history.open)
                    history.close()
                root.open(lib.indexForPath(path))
                Qt.callLater(() => canvas.scrollY = t.y)
                return [from, to]
            }
            return [from, to]
        }
        function goBack() { const r = jump(back, forward); back = r[0]; forward = r[1] }
        function goForward() { const r = jump(forward, back); forward = r[0]; back = r[1] }
    }
    // Kirigami's PageRow owns Back/Forward (Alt+Left/Right) for its own pages; two shortcuts on one key are ambiguous
    // and neither fires. So its two are switched off and these do both jobs (page layers like Settings first).
    Shortcut {
        sequences: [StandardKey.Back]
        onActivated: root.pageStack.layers.depth > 1 || nav.back.length === 0 ? root.pageStack.goBack() : nav.goBack()
    }
    Shortcut {
        sequences: [StandardKey.Forward]
        onActivated: root.pageStack.layers.depth > 1 || nav.forward.length === 0 ? root.pageStack.goForward() : nav.goForward()
    }
    function disableKirigamiBackShortcuts() {
        let n = 0
        for (const o of root.pageStack.resources)
            if (o && String(o).startsWith("QQuickShortcut")) {
                o.enabled = false
                ++n
            }
        if (n !== 2)
            console.warn("Dormer: expected Kirigami's two Back/Forward shortcuts in PageRow, found", n)
    }

    // A new page in the current section listing these tagged notes, grouped as shown in the summary.
    // Headings name the tag after the text ("Important (⭐)"), so the summary page doesn't count as tagged itself.
    function createTagSummaryPage(rows, group, scopeLabel) {
        const sec = lib.indexForPath(root.currentSectionPath)
        if (!sec.valid)
            return
        const label = (tag) => tag === "todo" ? i18n("To Do") : ((tagDefinitions.find(d => d.emoji === tag) || { label: tag }).label)
        const esc = (s) => s.replace(/([\\`*_\[\]#<>|])/g, "\\$1")
        let md = i18n("Collected %1 from %2.", new Date().toLocaleString(Qt.locale(), Locale.ShortFormat), scopeLabel) + "\n"
        let last = null
        for (const t of rows) {
            if (t.group !== last) {
                const g = group === "tag" ? label(t.tag) + (t.tag === "todo" ? "" : " (" + t.tag + ")") : t.group
                md += "\n## " + esc(g) + "\n\n"
                last = t.group
            }
            const mark = group === "tag" ? (t.tag === "todo" ? (t.done ? "☑ " : "☐ ") : "")
                                         : (t.tag === "todo" ? (t.done ? "☑ " : "☐ ") : label(t.tag) + ": ")
            md += "- " + mark + esc(t.text) + " — *" + esc(t.title || i18n("Untitled")) + "*\n"
        }
        root.open(lib.createPage(sec, ""))
        pageDoc.title = i18n("Tags summary")
        pageDoc.setMarkdown(pageDoc.addTextBox(Kirigami.Units.gridUnit * 3, Kirigami.Units.gridUnit * 8, Kirigami.Units.gridUnit * 30), md)
    }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: root.toggleTags() }
    // hide the whole ribbon / bring it back (OneNote uses Ctrl+F1, but KWin takes that for desktop 1)
    Shortcut {
        sequence: "Ctrl+Shift+R"
        enabled: canvas.ribbonOutside
        onActivated: canvas.ribbon.hidden ? canvas.ribbon.showRibbon() : canvas.ribbon.hidden = true
    }
    Shortcut { sequence: "Ctrl+Shift+B"; onActivated: root.toggleLinks() }
    TagsDialog { id: tagsDialog; library: lib }
    Component { id: tagsPanelComp; TagsPanel { app: root } }
    Component { id: linksPanelComp; LinksPanel { app: root } }
    readonly property int historyMinutes: settings.historyMinutes
    readonly property string layoutKey: settings.layout
    // Full page view: only the page, no notebooks/sections/pages (F11)
    property bool focusMode: false
    // On desktop Full Page also hides the window header and the ribbon (OneNote-like): they slide back in over the
    // page while the pointer is on the thin strip at the top of the window, and away again once it leaves.
    readonly property bool fullPage: focusMode && !compact
    property bool chromeRevealed: false
    // Full Page reveal presets. Add one with a single entry (and handle its key in layoutLoader's topMargin).
    readonly property var fullPageReveals: [
        { key: "push", label: i18nc("@option:radio full page reveal", "Push the page down") },
        { key: "overlay", label: i18nc("@option:radio full page reveal", "Float over the page") }
    ]
    readonly property bool revealPushes: settings.fullPageReveal !== "overlay"
    // Notebooks button (next to Full Page, top right of the page): shows or hides the notebook and page panes.
    // In Full Page they stay hidden until it is clicked, and hide again when Full Page is left and re-entered.
    property bool fullPageNav: false
    onFocusModeChanged: { chromeRevealed = false; fullPageNav = false }
    readonly property bool navShown: focusMode ? fullPageNav : !settings.navHidden
    readonly property bool drawBarShown: fullPage && settings.fullPageDraw
    function setDrawBar(on) { settings.fullPageDraw = on }
    // The Notebooks button's own flyout (OneNote's notebook drop-down): notebooks and sections, the section's pages
    // beside them, and a pin that docks the regular panes instead.
    function openNotebookFlyout(button) {
        const o = QQC2.Overlay.overlay
        const p = button.mapToItem(o, 0, 0)
        notebookFlyout.x = Math.max(Kirigami.Units.smallSpacing, Math.min(p.x + button.width - notebookFlyout.width,
                                    o.width - notebookFlyout.width - Kirigami.Units.smallSpacing))
        notebookFlyout.y = p.y + button.height + 2
        notebookFlyout.open()
    }
    QQC2.Popup {
        id: notebookFlyout
        objectName: "notebookFlyout"
        parent: QQC2.Overlay.overlay
        width: Math.min(Kirigami.Units.gridUnit * 26, root.width - Kirigami.Units.gridUnit * 2)
        height: Math.min(Kirigami.Units.gridUnit * 30, (parent ? parent.height : root.height) - y - Kirigami.Units.gridUnit)
        padding: 1
        modal: false
        focus: true
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
        background: Kirigami.ShadowedRectangle {
            color: Kirigami.Theme.backgroundColor
            radius: Kirigami.Units.cornerRadius
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            shadow.size: Kirigami.Units.gridUnit
            shadow.color: Qt.rgba(0, 0, 0, 0.3)
            shadow.yOffset: 2
        }
        contentItem: ColumnLayout {
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                Layout.leftMargin: Kirigami.Units.largeSpacing
                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 4
                    text: i18n("Notebooks")
                }
                QQC2.ToolButton {
                    objectName: "flyoutPin"
                    display: QQC2.AbstractButton.IconOnly
                    focusPolicy: Qt.NoFocus
                    icon.source: Icons.get("window-pin"); icon.color: "transparent"
                    checkable: true
                    checked: root.navShown
                    onToggled: { notebookFlyout.close(); if (checked !== root.navShown) root.toggleNav()
                                 checked = Qt.binding(() => root.navShown) }
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    QQC2.ToolTip.text: root.navShown ? i18n("Unpin the notebook and page panes from the side")
                                                     : i18n("Pin the notebook and page panes to the side")
                }
            }
            Kirigami.Separator { Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                NotebookTree {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                    Layout.fillHeight: true
                    library: lib
                    dnd: dragCtl
                    showHeading: false
                    currentNotebookPath: root.currentNotebookPath
                    currentSectionPath: root.currentSectionPath
                    expandedJson: settings.panesExpanded
                    onExpandedJsonChanged: settings.panesExpanded = expandedJson
                    onSectionActivated: (path) => root.open(lib.indexForPath(path))
                    onContextRequested: (path) => root.showNodeMenu(path)
                    onAddNotebookRequested: { notebookFlyout.close(); notebookDialog.open() }
                    onAddSectionRequested: (where) => { notebookFlyout.close(); sectionDialog.notebookPath = where; sectionDialog.open() }
                    onAddGroupRequested: (where) => { notebookFlyout.close(); sectionDialog.notebookPath = where; sectionDialog.makeGroup = true; sectionDialog.open() }
                }
                Kirigami.Separator { Layout.fillHeight: true }
                NavList {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    library: lib
                    dnd: dragCtl
                    heading: lib.nameAt(lib.indexForPath(root.currentSectionPath)) || i18n("Pages")
                    parentPath: root.currentSectionPath
                    flatten: true
                    collapsedIds: root.collapsedPageIds
                    onFoldToggled: (id) => root.toggleFold(id)
                    currentPath: pageDoc.path
                    addText: i18n("Page")
                    onActivated: (path) => { root.open(lib.indexForPath(path)); notebookFlyout.close() }
                    onContextRequested: (path) => root.showNodeMenu(path)
                    onAddRequested: { notebookFlyout.close(); root.newPage(false) }
                }
            }
        }
    }
    function toggleNav() {
        if (focusMode)
            fullPageNav = !fullPageNav
        else
            settings.navHidden = !settings.navHidden
    }
    function anyPopupOpen() {
        // open menus and pickers (their popup items sit in the window overlay, next to the passive notifications)
        const o = QQC2.Overlay.overlay
        if (!o)
            return false
        for (let i = 0; i < o.children.length; ++i) {
            const c = o.children[i]
            if (c.visible && String(c).startsWith("QQuickPopupItem"))
                return true
        }
        return false
    }
    function toggleHistory() { history.open ? history.close() : history.show() }
    // notebook: only what was deleted from that notebook (the notebook's right-click ▸ Notebook Recycle Bin)
    function openTrash(notebook) { trashDialog.notebook = notebook || ""; trashDialog.open() }
    function newSection() { sectionDialog.open() }
    function openSearch(term) { searchPopup.start(term === undefined ? canvas.findTerm : term) }
    function openSettings() { root.pageStack.layers.push(Qt.createComponent("Dormer", "SettingsPage"), { app: root }) }
    function setLayout(key) { settings.layout = key }
    function resetPens() { canvas.resetPens() }
    // Settings → Pens → Steady strokes (stored with the other ink choices in PageCanvas)
    readonly property real steadiness: canvas.steadiness
    function setSteadiness(v) { canvas.setSteadiness(v) }
    readonly property var steadinessPresets: canvas.steadinessPresets
    Component {
        id: focusLayout
        Item {
            property alias canvasSlot: slot
            Item { id: slot; anchors.fill: parent }
        }
    }

    // ---- drag and drop between panes ----
    // Lists start a drag here; panes that accept drops register with dropInfo(scenePos, kind, path).
    QtObject {
        id: dragCtl
        property string kind: ""     // "page" or "section" (sections and groups)
        property string path: ""
        property string name: ""
        property string icon: ""
        property point scenePos: Qt.point(0, 0)
        property var source: null    // the list it started in: no floating label while still inside it
        property bool outside: false
        property var hover: null     // {owner, path, where, …} from a drop target
        property var targets: []
        readonly property bool active: path.length > 0
        function register(t) { targets = targets.filter(x => x !== t).concat([t]) }
        function unregister(t) { targets = targets.filter(x => x !== t) }
        function start(k, p, n, i, pos, src) {
            kind = k; name = n; icon = i; source = src || null; path = p
            move(pos)
        }
        function move(pos) {
            scenePos = pos
            if (source && source.contains_)
                outside = !source.contains_(pos)
            else
                outside = true
            let h = null
            for (const t of targets) {
                h = t.dropInfo(pos, kind, path)
                if (h)
                    break
            }
            hover = h
        }
        function finish(pos) {
            move(pos)
            const h = hover, k = kind, p = path
            cancel()
            if (h)
                root.performDrop(k, p, h)
        }
        function cancel() { path = ""; hover = null; source = null; outside = false }
    }
    function performDrop(kind, path, h) {
        if (kind === "page") {
            const name = lib.nameAt(lib.indexForPath(h.path))
            restructure(() => { lib.movePage(path, h.path, "") })
            showPassiveNotification(i18n("Moved to %1", name))
        } else {
            restructure(() => { lib.moveContainerItem(path, h.path, h.where) })
        }
    }
    function moveNotebook(path, beforePath) {
        if (beforePath.length > 0)
            moveContainer(path, beforePath, Library.Before)
        else
            moveContainer(path, lib.pathAt(lib.index(lib.rowCount() - 1, 0)), Library.After)
    }
    function moveContainer(path, refPath, where) {
        restructure(() => { lib.moveContainerItem(path, refPath, where) })
    }
    // what's being dragged follows the pointer once it leaves its own list
    Rectangle {
        parent: QQC2.Overlay.overlay
        z: 1000
        visible: dragCtl.active && dragCtl.outside
        x: dragCtl.scenePos.x + Kirigami.Units.largeSpacing
        y: dragCtl.scenePos.y + Kirigami.Units.smallSpacing
        width: ghostRow.implicitWidth + Kirigami.Units.largeSpacing * 2
        height: ghostRow.implicitHeight + Kirigami.Units.smallSpacing * 2
        radius: Kirigami.Units.cornerRadius
        color: Kirigami.Theme.backgroundColor
        border.color: dragCtl.hover ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
        opacity: dragCtl.hover ? 0.95 : 0.7
        RowLayout {
            id: ghostRow
            anchors.centerIn: parent
            Kirigami.Icon {
                source: Icons.get(dragCtl.hover ? dragCtl.icon : "dialog-cancel")
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
            }
            QQC2.Label { text: dragCtl.name }
        }
    }

    // ---- OneNote import (converter: importer/, runs in a separate process) ----
    // Several notebooks import one after another (a queue); the result dialog sums them up at the end.
    OneNoteImport {
        id: oneNote
        property var queue: []
        property var results: []
        onFinished: (summary) => {
            results = results.concat([summary])
            if (!next())
                done()
        }
        onFailed: (message) => {
            results = results.concat([{ error: message }])
            if (!next())
                done()
        }
        function next() {
            while (queue.length > 0) {
                const path = queue[0]
                queue = queue.slice(1)
                if (start(path, lib.rootPath))
                    return true
            }
            return false
        }
        function done() {
            lib.reload()
            const ok = results.filter(r => r.error === undefined)
            if (ok.length > 0) {
                const first = lib.firstPage(lib.indexForPath(ok[0].notebook))
                if (first.valid)
                    root.open(first)
            }
            importResult.summary = results.length === 1 ? results[0] : { several: results }
            results = []
            importResult.open()
        }
    }
    function importOneNote(paths) {
        paths = Array.isArray(paths) ? paths : [paths]
        oneNote.queue = oneNote.queue.concat(paths)
        oneNote.results = []
        if (!oneNote.busy && oneNote.next())
            root.showPassiveNotification(paths.length > 1 ? i18n("Importing %1 notebooks from OneNote…", paths.length)
                                                          : i18n("Importing from OneNote…"))
    }
    FileDialog {
        id: oneNoteFileDialog
        title: i18nc("@title:window", "Import OneNote Notebooks")
        fileMode: FileDialog.OpenFiles
        nameFilters: [i18n("OneNote notebooks (*.onetoc2 *.onepkg *.one)"), i18n("All files (*)")]
        onAccepted: root.importOneNote(selectedFiles.map(u => u.toString()))
    }
    FolderDialog {
        id: oneNoteFolderDialog
        title: i18nc("@title:window", "Import OneNote Notebook Folder")
        onAccepted: root.importOneNoteFrom(selectedFolder.toString())
    }
    // one notebook (or a file): straight in; a folder of notebooks: pick which
    function importOneNoteFrom(path) {
        const found = oneNote.scanFolder(path)
        if (found.length <= 1)
            root.importOneNote([found.length === 1 ? found[0].path : path])
        else {
            const here = cloudSyncCtl.localNotebooks().map(n => n.folder.toLowerCase())
            oneNotePicker.show(found.map(f => ({
                name: f.name, path: f.path, detail: f.path,
                note: here.indexOf(f.name.toLowerCase()) >= 0 ? i18n("already in your library (adds a copy)") : ""
            })))
        }
    }
    NotebookPicker {
        id: oneNotePicker
        title: i18nc("@title:window", "Import OneNote Notebooks")
        onChosen: (items) => root.importOneNote(items.map(i => i.path))
    }
    Kirigami.PromptDialog {
        id: importResult
        objectName: "importResult"
        property var summary: ({})
        readonly property bool ok: summary.error === undefined
        title: summary.several ? i18nc("@title:dialog", "OneNote import")
             : ok ? i18nc("@title:dialog", "Imported “%1”", summary.name || "") : i18nc("@title:dialog", "Import failed")
        subtitle: {
            if (summary.several)
                return summary.several.map(r => r.error !== undefined ? i18n("✗ %1", r.error)
                    : i18n("✓ %1: %2, %3", r.name, i18np("%1 section", "%1 sections", r.sections), i18np("%1 page", "%1 pages", r.pages))
                      + ((r.warnings || []).length ? i18np(" (1 thing skipped)", " (%1 things skipped)", r.warnings.length) : "")).join("\n")
            if (!ok)
                return summary.error
            let parts = [i18np("%1 section", "%1 sections", summary.sections), i18np("%1 page", "%1 pages", summary.pages)]
            if (summary.images > 0) parts.push(i18np("%1 picture", "%1 pictures", summary.images))
            if (summary.tables > 0) parts.push(i18np("%1 table", "%1 tables", summary.tables))
            if (summary.strokes > 0) parts.push(i18np("%1 ink stroke", "%1 ink strokes", summary.strokes))
            if (summary.attachments > 0) parts.push(i18np("%1 attachment", "%1 attachments", summary.attachments))
            let text = parts.join(", ") + "."
            const w = summary.warnings || []
            if (w.length > 0)
                text += "\n\n" + i18np("1 thing could not be imported:", "%1 things could not be imported:", w.length)
                      + "\n• " + w.slice(0, 6).join("\n• ") + (w.length > 6 ? "\n…" : "")
            return text
        }
        standardButtons: Kirigami.Dialog.Ok
    }

    // ---- page history ----
    // Viewer presets. Add one with a Component + an entry.
    readonly property var historyStyles: [
        { key: "panel", label: i18nc("@item:inlistbox history viewer", "List beside the page") },
        { key: "timeline", label: i18nc("@item:inlistbox history viewer", "Timeline above the page") }
    ]
    readonly property var historyIntervals: [
        { key: 0, label: i18nc("@item:inlistbox history", "Off") },
        { key: 5, label: i18nc("@item:inlistbox history", "Every 5 minutes") },
        { key: 10, label: i18nc("@item:inlistbox history", "Every 10 minutes") },
        { key: 30, label: i18nc("@item:inlistbox history", "Every 30 minutes") },
        { key: 60, label: i18nc("@item:inlistbox history", "Every hour") }
    ]
    readonly property var historyRetention: [
        { key: 0, label: i18nc("@item:inlistbox keep history", "Forever (thinned out over time)") },
        { key: 365, label: i18nc("@item:inlistbox keep history", "1 year") },
        { key: 180, label: i18nc("@item:inlistbox keep history", "6 months") },
        { key: 30, label: i18nc("@item:inlistbox keep history", "1 month") }
    ]
    PageHistory { id: pageHistory }
    PageDocument { id: previewDoc }
    QtObject {
        id: history
        property bool open: false
        property string file: ""   // "" = the current page
        readonly property var versions: pageHistory.versions
        function show() {
            if (!pageDoc.loaded)
                return
            pageDoc.save()
            pageHistory.pagePath = pageDoc.path
            pageHistory.reload()
            file = ""
            open = true
        }
        function close() {
            open = false
            file = ""
        }
        function select(f) {
            if (f.length > 0 && !previewDoc.loadSnapshot(f, pageDoc.path))
                return
            file = f
        }
        function restore() {
            if (file.length === 0)
                return
            const when = label(timeOf(file))
            if (pageDoc.restoreVersion(file)) {
                close()
                root.showPassiveNotification(i18n("Restored the version from %1. Ctrl+Z undoes it.", when))
            }
        }
        function timeOf(f) {
            for (const v of versions)
                if (v.file === f)
                    return v.time
            return null
        }
        function label(t) {
            if (!t)
                return ""
            const d = new Date(t)
            const today = new Date()
            const yesterday = new Date(); yesterday.setDate(today.getDate() - 1)
            const time = d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
            if (d.toDateString() === today.toDateString())
                return i18nc("history: today at %1", "Today %1", time)
            if (d.toDateString() === yesterday.toDateString())
                return i18nc("history: yesterday at %1", "Yesterday %1", time)
            return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat) + "  " + time
        }
        function summary(v) {
            let parts = []
            if (v.fromSync)
                parts.push(i18n("copy from another device"))
            if (v.title && v.title !== pageDoc.title)
                parts.push(i18n("titled “%1”", v.title))
            if (v.preview)
                parts.push(v.preview)
            else if (v.strokes > 0)
                parts.push(i18np("%1 ink stroke", "%1 ink strokes", v.strokes))
            else if (v.objects === 0)
                parts.push(i18n("(empty page)"))
            return parts.join(" — ")
        }
    }
    Connections {
        target: pageDoc
        // another page opened: leave history
        function onPathChanged() { if (history.open) history.close() }
    }
    Shortcut {
        sequence: "Escape"
        enabled: history.open
        onActivated: history.close()
    }
    Component { id: historyPanelComp; HistoryPanel { controller: history } }
    Component { id: historyTimelineComp; HistoryTimeline { controller: history } }

    PageDocument {
        id: pageDoc
        autosaveDelay: settings.autosaveDelay
        historyMinutes: settings.historyMinutes
        historyKeepDays: settings.historyKeepDays
        onSaved: (oldPath, newPath, title) => {
            searchIndex.pageSaved(oldPath, newPath)
            lib.pageRenamed(oldPath, newPath, title)
            if (root.currentPath === oldPath) {
                root.currentPath = newPath
                root.updateContext()
            }
            settings.lastPath = root.currentPath
        }
        onSaveFailed: (message) => root.showPassiveNotification(i18n("Could not save: %1", message))
        onExternallyChanged: (conflicts) => {
            searchIndex.refresh()
            if (conflicts > 0)
                root.showPassiveNotification(i18np("This page was also changed on another device. Where you both changed the same box, their version is beside yours.",
                                                   "This page was also changed on another device. Where you both changed the same boxes, their versions are beside yours.", conflicts), "long")
        }
    }

    // ---- quick switcher (Ctrl+O) and command palette (Ctrl+P) ----
    function rememberPage(id) {
        if (!id || id.length === 0)
            return
        let list = []
        try { list = JSON.parse(settings.recentPages) } catch (e) {}
        list = [id].concat(list.filter(x => x !== id)).slice(0, 30)
        settings.recentPages = JSON.stringify(list)
    }
    function recentList(json) {
        try { return JSON.parse(json) } catch (e) { return [] }
    }
    function shortcutText(s) {
        if (typeof s === "string")
            return s
        if (s === StandardKey.New)
            return "Ctrl+N"
        return ""
    }
    // Everything the palette can run: the ribbon's buttons (read from the ribbon) and the window's menu actions.
    function collectCommands() {
        const out = canvas.ribbon ? canvas.ribbon.commands() : []
        const seen = {}
        for (const c of out)
            seen[c.name.toLowerCase()] = true
        const menu = i18nc("command palette group", "Menu")
        const visit = (actions) => {
            for (let i = 0; i < actions.length; ++i) {
                const a = actions[i]
                if (!a || a.visible === false)
                    continue
                if (a.children && a.children.length > 0) {
                    visit(a.children)
                    continue
                }
                const name = String(a.text || "").replace(/…$/, "")
                if (name.length === 0 || seen[name.toLowerCase()])
                    continue
                seen[name.toLowerCase()] = true
                out.push({ name: name, group: menu, shortcut: shortcutText(a.shortcut), icon: a.icon.source.toString() || "",
                           enabled: a.enabled, run: () => a.trigger() })
            }
        }
        visit(root.menuCommands)
        visit(mainPage.actions)
        const extra = [
            { name: i18n("Customize Tags"), icon: "tag", run: () => root.customizeTags() },
            { name: i18n("Pick a Day for a Daily Note"), icon: "view-calendar", run: () => root.showDailyCalendar(null) }
        ]
        for (const e of extra)
            if (!seen[e.name.toLowerCase()])
                out.push({ name: e.name, group: menu, shortcut: "", icon: e.icon, enabled: true, run: e.run })
        return out
    }
    property var paletteEditBox: null
    function showQuick(commandsMode) {
        // read the commands while the text box still has focus, so formatting commands count as available
        paletteEditBox = canvas.ribbon && canvas.ribbon.editing ? canvas.activeBox : null
        quick.commands = collectCommands()
        quick.recentCommands = recentList(settings.recentCommands)
        // the open page isn't "recent": Ctrl+O, Enter goes back to the previous page
        const here = lib.idAt(lib.indexForPath(pageDoc.path))
        quick.recentIds = recentList(settings.recentPages).filter(id => id !== here)
        quick.sectionPath = root.currentSectionPath
        quick.start(commandsMode)
    }
    function runCommand(cmd) {
        let list = recentList(settings.recentCommands)
        const key = cmd.group + "\u0001" + cmd.name
        settings.recentCommands = JSON.stringify([key].concat(list.filter(x => x !== key)).slice(0, 8))
        const box = paletteEditBox
        paletteEditBox = null
        if (box && box.editor)
            box.editor.forceActiveFocus() // back to the text and its selection, then run
        Qt.callLater(cmd.run)
    }
    QuickSwitcher {
        id: quick
        parent: QQC2.Overlay.overlay
        x: parent ? Math.round((parent.width - width) / 2) : 0
        y: Kirigami.Units.gridUnit * 3
        library: lib
        app: root
        onPageChosen: (path) => { if (pageDoc.dirty) pageDoc.save(); root.open(lib.indexForPath(path)) }
        onCommandChosen: (cmd) => root.runCommand(cmd)
        onCreateRequested: (title) => {
            const sec = lib.indexForPath(sectionPath)
            if (!sec.valid)
                return
            if (pageDoc.dirty)
                pageDoc.save()
            root.open(lib.createPage(sec, title))
        }
    }

    // ---- folded subpages (page lists) ----
    readonly property var collapsedPageIds: { try { return JSON.parse(settings.collapsedPages) } catch (e) { return [] } }
    function setFolded(id, folded) {
        if (!id || (root.collapsedPageIds.indexOf(id) >= 0) === folded)
            return
        const ids = root.collapsedPageIds.filter(x => x !== id)
        if (folded)
            ids.push(id)
        settings.collapsedPages = JSON.stringify(ids)
    }
    function toggleFold(id) {
        setFolded(id, root.collapsedPageIds.indexOf(id) < 0)
    }
    // unfold every page above this one, so an opened subpage (search, links…) shows in the list
    function revealPage(index) {
        let ids = root.collapsedPageIds
        let p = index.parent
        let changed = false
        while (p.valid && lib.kindAt(p) === Library.Page) {
            const id = lib.idAt(p)
            if (ids.indexOf(id) >= 0) {
                ids = ids.filter(x => x !== id)
                changed = true
            }
            p = p.parent
        }
        if (changed)
            settings.collapsedPages = JSON.stringify(ids)
    }

    function open(index) {
        if (!index || !index.valid)
            return
        let pageIndex = lib.kindAt(index) === Library.Page ? index : lib.firstPage(index)
        root.currentPath = lib.pathAt(index)
        pageDoc.path = pageIndex.valid ? lib.pathAt(pageIndex) : ""
        if (pageIndex.valid)
            root.currentPath = lib.pathAt(pageIndex)
        updateContext()
        if (layoutLoader.item && layoutLoader.item.select)
            layoutLoader.item.select(pageIndex.valid ? pageIndex : index)
        settings.lastPath = root.currentPath
        if (pageIndex.valid) {
            rememberPage(lib.idAt(pageIndex))
            revealPage(pageIndex)
        }
        // phone layout: whatever opened a page (search, links, new page…) shows it; picking a section
        // in the notebook pane sets the pages level right after this
        root.mobileLevel = pageIndex.valid ? 2 : 1
    }

    // ---- rename / delete (anything in the library) ----
    function renameNode(path, name) {
        name = name.trim()
        if (name.length === 0)
            return
        if (path === pageDoc.path) {
            pageDoc.title = name
            pageDoc.save()
            return
        }
        pageDoc.save()
        const oldPage = pageDoc.path
        const newPath = lib.renameNode(lib.indexForPath(path), name)
        if (oldPage.startsWith(path + "/")) {
            const moved = newPath + oldPage.substring(path.length)
            pageDoc.path = moved
            root.currentPath = moved
        } else if (root.currentPath === path) {
            root.currentPath = newPath
        }
        root.updateContext()
        settings.lastPath = root.currentPath
        if (layoutLoader.item && layoutLoader.item.select)
            layoutLoader.item.select(root.currentIndex())
    }

    function removeNode(path) {
        const idx = lib.indexForPath(path)
        const kind = lib.kindAt(idx)
        const name = lib.nameAt(idx)
        // where to go afterwards: the parent section/notebook of what was removed
        const fallback = kind === Library.Page ? lib.pathAt(lib.sectionOf(idx))
                       : kind === Library.Section ? lib.pathAt(lib.notebookOf(idx)) : ""
        const affectsOpen = pageDoc.path === path || pageDoc.path.startsWith(path + "/")
            || (kind === Library.Page && lib.pathAt(lib.indexForPath(pageDoc.path)).length > 0
                && isDescendantPage(path, pageDoc.path))
        pageDoc.save()
        if (affectsOpen)
            pageDoc.path = ""
        if (!lib.removeNode(idx))
            return
        showPassiveNotification(i18n("“%1” moved to the trash folder", name))
        if (affectsOpen || root.currentPath === path) {
            let next = lib.indexForPath(fallback)
            if (!next.valid)
                next = lib.firstPage(lib.firstIndex())
            if (next.valid)
                open(next)
            else {
                root.currentPath = ""
                updateContext()
            }
        } else if (layoutLoader.item && layoutLoader.item.select) {
            layoutLoader.item.select(root.currentIndex())
        }
    }

    function isDescendantPage(parentPath, path) {
        let idx = lib.indexForPath(path)
        while (idx.valid) {
            if (lib.pathAt(idx) === parentPath)
                return true
            idx = idx.parent
        }
        return false
    }

    // ---- structure: reorder / nest / move (the open page is saved first and reloaded after) ----
    function restructure(op) {
        pageDoc.save()
        const openId = pageDoc.pageId
        op()
        // find the open page again by id: moves can change its path
        const target = lib.pathForId(openId)
        pageDoc.path = ""
        pageDoc.path = target
        if (target.length > 0)
            root.currentPath = target
        updateContext()
        settings.lastPath = root.currentPath
        if (layoutLoader.item && layoutLoader.item.select)
            layoutLoader.item.select(root.currentIndex())
    }
    // ---- page sorting ----
    // Section sort presets (Library::sortModes); "" = manual order. Add one in Library::sortLess + an entry here.
    readonly property var pageSorts: [
        { key: "", label: i18nc("@item:inmenu page order", "Manual Order (drag to arrange)") },
        { key: "title", label: i18nc("@item:inmenu page order", "Title A → Z") },
        { key: "title-desc", label: i18nc("@item:inmenu page order", "Title Z → A") },
        { key: "created-desc", label: i18nc("@item:inmenu page order", "Newest First") },
        { key: "created", label: i18nc("@item:inmenu page order", "Oldest First") },
        { key: "modified-desc", label: i18nc("@item:inmenu page order", "Recently Changed First") }
    ]
    property string currentSort: ""
    readonly property string currentSortLabel: {
        const s = pageSorts.find(p => p.key === currentSort && p.key !== "")
        return s ? s.label : ""
    }
    function refreshSort() {
        currentSort = root.currentSectionPath.length > 0 ? lib.sectionSort(lib.indexForPath(root.currentSectionPath)) : ""
    }
    onCurrentSectionPathChanged: refreshSort()
    Connections {
        target: lib
        function onSectionSortChanged() { root.refreshSort() }
        function onModelReset() { root.refreshSort() }
    }
    function showSortMenu(sectionPath, button) {
        sortMenu.sectionPath = sectionPath
        sortMenu.current = lib.sectionSort(lib.indexForPath(sectionPath))
        if (button)
            sortMenu.popup(button, 0, button.height)
        else
            sortMenu.popup()
    }
    function setSort(sectionPath, key) {
        if (pageDoc.dirty)
            pageDoc.save()
        lib.setSectionSort(lib.indexForPath(sectionPath), key)
    }
    // Arranging pages by hand in a sorted section switches it to manual order (keeping the sorted order as the start).
    function ensureManual(pagePath) {
        const idx = lib.indexForPath(pagePath)
        if (lib.sectionSort(idx).length === 0)
            return
        const sec = lib.sectionOf(idx)
        lib.setSectionSort(sec, "")
        showPassiveNotification(i18n("“%1” is in manual order now. Sort it again from the sort button.", lib.nameAt(sec)))
    }
    QQC2.Menu {
        id: sortMenu
        property string sectionPath: ""
        property string current: ""
        QQC2.MenuItem {
            enabled: false
            text: i18nc("@title:menu", "Sort Pages in “%1”", lib.nameAt(lib.indexForPath(sortMenu.sectionPath)))
        }
        Repeater {
            model: root.pageSorts
            delegate: QQC2.MenuItem {
                required property var modelData
                objectName: "sort_" + (modelData.key || "manual")
                text: modelData.label
                checkable: true
                // radio look, but no ButtonGroup: toggling would break the binding (stale ticks per section)
                checked: sortMenu.current === modelData.key
                autoExclusive: false
                onTriggered: {
                    checked = Qt.binding(() => sortMenu.current === modelData.key)
                    sortMenu.current = modelData.key
                    root.setSort(sortMenu.sectionPath, modelData.key)
                }
            }
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            enabled: false
            text: i18n("Sorted sections stay sorted as pages are added or renamed.\nDragging a page switches back to manual order.")
        }
    }

    function movePage(path, delta) {
        ensureManual(path)
        const idx = lib.indexForPath(path)
        restructure(() => { lib.moveNode(idx, idx.row + delta) })
    }
    function setPageLevel(path, delta) {
        const idx = lib.indexForPath(path)
        restructure(() => { lib.changePageLevel(idx, delta) })
    }
    function dropPage(path, beforePath) {
        if (lib.pathAt(lib.sectionOf(lib.indexForPath(path))) === lib.pathAt(lib.sectionOf(lib.indexForPath(beforePath)))
                || beforePath.length === 0)
            ensureManual(path)
        restructure(() => { lib.placePageBefore(path, beforePath) })
    }
    function moveSectionTo(path, row) {
        restructure(() => { lib.moveNode(lib.indexForPath(path), row) })
    }
    function movePageToSection(path, sectionPath) {
        const name = lib.nameAt(lib.indexForPath(sectionPath))
        restructure(() => { lib.movePageToSection(lib.indexForPath(path), lib.indexForPath(sectionPath)) })
        showPassiveNotification(i18n("Moved to %1", name))
    }

    function showNodeMenu(path) {
        const idx = lib.indexForPath(path)
        nodeMenu.path = path
        nodeMenu.kind = lib.kindAt(idx)
        nodeMenu.nodeId = lib.idAt(idx)
        nodeMenu.hasSubpages = nodeMenu.kind === Library.Page && lib.rowCount(idx) > 0
        nodeMenu.row = idx.row
        nodeMenu.siblings = lib.rowCount(lib.parent(idx))
        nodeMenu.popup()
    }

    // Move Up / Down (Left / Right for section tabs) from the right-click menu, for every kind
    function moveNodeBy(path, delta) {
        const idx = lib.indexForPath(path)
        if (lib.kindAt(idx) === Library.Page)
            movePage(path, delta)
        else
            restructure(() => { lib.moveNode(idx, idx.row + delta) })
    }

    // ---- page Cut / Copy / Paste (inside Dormer; by id, since moves change paths) ----
    property var pageClip: ({})
    function clipPage(path, cut) {
        const idx = lib.indexForPath(path)
        pageClip = { id: lib.idAt(idx), name: lib.nameAt(idx), cut: cut }
        showPassiveNotification(cut ? i18n("“%1” cut. Right-click a page or section and choose Paste to move it there.", pageClip.name)
                                    : i18n("“%1” copied. Right-click a page or section and choose Paste.", pageClip.name))
    }
    // the page that follows `path` at its level or above (its subpages stay with it); "" = the end of the section
    function pageAfter(path) {
        let idx = lib.indexForPath(path)
        while (idx.valid && lib.kindAt(idx) === Library.Page) {
            const parent = lib.parent(idx)
            if (idx.row + 1 < lib.rowCount(parent))
                return lib.pathAt(lib.index(idx.row + 1, 0, parent))
            idx = parent
        }
        return ""
    }
    function pastePage(targetPath) {
        const src = lib.pathForId(pageClip.id || "")
        if (src.length === 0) {
            showPassiveNotification(i18n("The page to paste is gone."))
            pageClip = ({})
            return
        }
        const target = lib.indexForPath(targetPath)
        const onPage = lib.kindAt(target) === Library.Page
        const section = onPage ? lib.pathAt(lib.sectionOf(target)) : targetPath
        let before = onPage ? pageAfter(targetPath) : ""
        if (before === src)
            before = pageAfter(src)
        if (pageClip.cut) {
            if (onPage && (targetPath === src || lib.pathForId(pageClip.id) === targetPath))
                return
            const id = pageClip.id
            restructure(() => {
                const sameSection = lib.pathAt(lib.sectionOf(lib.indexForPath(src))) === section
                if (sameSection)
                    ensureManual(src)
                const moved = lib.movePage(src, section, before)
                if (sameSection && before.length === 0 && moved.length > 0)
                    lib.placePageBefore(moved, "")
            })
            pageClip = ({})
            open(lib.indexForPath(lib.pathForId(id)))
        } else {
            copyPageTo(src, section, before)
        }
    }
    function copyPageTo(src, section, before) {
        let made = ""
        restructure(() => { made = lib.copyPage(src, section, before) })
        if (made.length > 0) {
            open(lib.indexForPath(made))
            showPassiveNotification(i18n("Copied to %1", lib.nameAt(lib.indexForPath(section))))
        }
    }
    // page right-click ▸ New Page: a new page right below this one, at the same level
    function newPageAfter(path) {
        const idx = lib.indexForPath(path)
        const before = pageAfter(path)
        pageDoc.save()
        const made = lib.createPage(lib.parent(idx), "")
        if (!made.valid)
            return
        const newPath = lib.pathAt(made)
        if (before.length > 0 && lib.kindAt(lib.parent(lib.indexForPath(before))) === lib.kindAt(lib.parent(lib.indexForPath(newPath)))
                && lib.pathAt(lib.parent(lib.indexForPath(before))) === lib.pathAt(lib.parent(lib.indexForPath(newPath))))
            lib.placePageBefore(newPath, before)
        open(lib.indexForPath(newPath))
        canvas.focusTitle()
    }

    // ---- closing notebooks (this device only; files stay, search leaves them out) ----
    readonly property var closedNotebookIds: { try { return JSON.parse(settings.closedNotebooks) } catch (e) { return [] } }
    function closeNotebook(path) {
        const idx = lib.indexForPath(path)
        if (lib.rowCount() <= 1) {
            showPassiveNotification(i18n("This is the only open notebook. Open or create another one first."))
            return
        }
        const name = lib.nameAt(idx)
        const id = lib.idAt(idx)
        const wasOpen = root.currentPath === path || root.currentPath.startsWith(path + "/")
        restructure(() => { settings.closedNotebooks = JSON.stringify(closedNotebookIds.concat([id])) })
        if (wasOpen || !lib.indexForPath(root.currentPath).valid)
            open(lib.firstIndex())
        showPassiveNotification(i18n("“%1” closed. Its files stay where they are; reopen it from ⋮ ▸ Open Closed Notebook.", name), "long")
    }
    function reopenNotebook(id) {
        settings.closedNotebooks = JSON.stringify(closedNotebookIds.filter(i => i !== id))
        const back = lib.pathForId(id)
        if (back.length > 0)
            open(lib.indexForPath(back))
    }

    function askRename(path) {
        renameDialog.path = path
        renameDialog.open()
    }

    function askRemove(path) {
        const idx = lib.indexForPath(path)
        if (lib.kindAt(idx) === Library.Page) {
            removeNode(path)
            return
        }
        removeDialog.path = path
        removeDialog.open()
    }

    function currentIndex() {
        return lib.indexForPath(root.currentPath)
    }

    // ---- templates ----
    function pageParent(asSubpage) {
        let cur = currentIndex()
        let parent = asSubpage && lib.kindAt(cur) === Library.Page ? cur : lib.sectionOf(cur)
        if (!parent.valid)
            parent = lib.sectionOf(lib.firstPage(lib.firstIndex()))
        return parent
    }
    function newPageFromTemplate(asSubpage) {
        const parent = pageParent(asSubpage)
        if (!parent.valid) {
            sectionDialog.open()
            return
        }
        templatePicker.target = parent
        templatePicker.asSubpage = asSubpage && lib.kindAt(parent) === Library.Page
        templatePicker.open()
    }
    function createFromTemplate(templateId) {
        templatePicker.close()
        if (pageDoc.dirty) pageDoc.save()
        const idx = lib.createPageFromTemplate(templatePicker.target, templateId, "")
        if (idx.valid) {
            open(idx)
            canvas.focusTitle()
        }
    }
    function askSaveTemplate(path) {
        saveTemplateDialog.path = path
        const title = path === pageDoc.path ? pageDoc.title : lib.nameAt(lib.indexForPath(path))
        saveTemplateName.text = title
        saveTemplateTitle.text = ""
        saveTemplateDialog.open()
    }
    function saveTemplate() {
        if (saveTemplateDialog.path === pageDoc.path && pageDoc.dirty)
            pageDoc.save()
        const name = saveTemplateName.text.trim()
        if (name.length === 0)
            return
        const existed = lib.templates.some(t => !t.builtin && t.name.toLowerCase() === name.toLowerCase())
        if (lib.saveAsTemplate(saveTemplateDialog.path, name, saveTemplateTitle.text).length > 0)
            showPassiveNotification(existed ? i18n("Template “%1” replaced.", name)
                                            : i18n("Saved as the template “%1”. Use it from Insert ▸ Template.", name))
    }
    Kirigami.PromptDialog {
        id: saveTemplateDialog
        property string path: ""
        title: i18nc("@title:dialog", "Save Page as Template")
        standardButtons: Kirigami.Dialog.Save | Kirigami.Dialog.Cancel
        preferredWidth: Kirigami.Units.gridUnit * 26
        onOpened: { saveTemplateName.forceActiveFocus(); saveTemplateName.selectAll() }
        onAccepted: root.saveTemplate()
        ColumnLayout {
            QQC2.Label { text: i18n("Template name") }
            QQC2.TextField {
                id: saveTemplateName
                objectName: "templateName"
                Layout.fillWidth: true
                onAccepted: saveTemplateDialog.accept()
            }
            QQC2.Label {
                Layout.fillWidth: true
                visible: lib.templates.some(t => !t.builtin && t.name.toLowerCase() === saveTemplateName.text.trim().toLowerCase())
                text: i18n("This replaces your template with the same name.")
                color: Kirigami.Theme.neutralTextColor
                wrapMode: Text.Wrap
            }
            QQC2.Label { text: i18n("Title for new pages (optional)"); Layout.topMargin: Kirigami.Units.smallSpacing }
            QQC2.TextField {
                id: saveTemplateTitle
                objectName: "templateTitle"
                Layout.fillWidth: true
                placeholderText: i18n("e.g. Standup {{date}}")
                onAccepted: saveTemplateDialog.accept()
            }
            QQC2.Label {
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 24
                wrapMode: Text.Wrap
                opacity: 0.7
                font: Kirigami.Theme.smallFont
                text: i18n("Everything on the page comes along: text, tables, pictures, ink and the page look. In the title and the text, {{date}}, {{time}}, {{weekday}}, {{week}}, {{title}}, {{section}} and {{notebook}} are filled in when a page is made. Dates can have a format and an offset: {{date:yyyy-MM-dd}}, {{date+1:dddd}}.")
            }
        }
    }
    // ---- tidy notebook ----
    function askTidy(notebookPath) {
        if (notebookPath.length === 0)
            return
        if (pageDoc.dirty)
            pageDoc.save()
        tidyDialog.notebookPath = notebookPath
        // the open page's pictures, including ones its undo steps could bring back
        tidyDialog.alsoUsed = pageDoc.loaded && lib.pathAt(lib.notebookOf(lib.indexForPath(pageDoc.path))) === notebookPath
            ? pageDoc.assetRefs() : []
        tidyDialog.open()
    }
    TidyDialog {
        id: tidyDialog
        library: lib
        onTidied: (count, bytes) => {
            root.showPassiveNotification(
                i18np("Moved 1 unused file (%2) to the trash.", "Moved %1 unused files (%2) to the trash.", count, tidyDialog.sizeText(bytes))
                + " " + i18n("Trash… can put them back."), "long")
            root.checkUnusedAssets(tidyDialog.notebookPath)
        }
    }

    // Unused pictures and files, checked in the background a few seconds after a notebook opens (never at startup's
    // expense): a banner over the page once they add up (settings.tidyHintMB), and optionally automatic tidying of
    // files unused for settings.autoTidyDays. Presets + Custom in Settings ▸ Unused pictures and files.
    readonly property var tidyHintSizes: [
        { key: 0, label: i18nc("@item:inlistbox unused files hint", "Never") },
        { key: 5, label: i18nc("@item:inlistbox unused files hint", "5 MB") },
        { key: 20, label: i18nc("@item:inlistbox unused files hint", "20 MB") },
        { key: 100, label: i18nc("@item:inlistbox unused files hint", "100 MB") }
    ]
    readonly property var autoTidyAges: [
        { key: 0, label: i18nc("@item:inlistbox automatic tidy", "Never (tidy by hand)") },
        { key: 7, label: i18nc("@item:inlistbox automatic tidy", "1 week") },
        { key: 30, label: i18nc("@item:inlistbox automatic tidy", "30 days") },
        { key: 90, label: i18nc("@item:inlistbox automatic tidy", "90 days") }
    ]
    // notebook path -> {notebook, count, size} for the banner
    property var tidyHints: ({})
    function setTidyHint(path, hint) {
        const h = Object.assign({}, tidyHints)
        if (hint) h[path] = hint
        else delete h[path]
        tidyHints = h
    }
    property var tidyCheckedAt: ({})   // notebook path -> when it was last checked (ms)
    function checkUnusedAssets(notebookPath) {
        if (notebookPath.length === 0)
            return
        if (settings.tidyHintMB <= 0 && settings.autoTidyDays <= 0) {
            setTidyHint(notebookPath, null)
            return
        }
        const checked = Object.assign({}, tidyCheckedAt)
        checked[notebookPath] = Date.now()
        tidyCheckedAt = checked
        // the open page's pictures, including ones its undo steps could bring back
        const refs = pageDoc.loaded && lib.pathAt(lib.notebookOf(lib.indexForPath(pageDoc.path))) === notebookPath
            ? pageDoc.assetRefs() : []
        lib.checkUnusedAssets(notebookPath, refs, settings.autoTidyDays)
    }
    function notebookKey(path) {
        return lib.idAt(lib.indexForPath(path)) || path
    }
    function unusedAssetsChecked(path, r) {
        if (r.tidiedCount > 0)
            showPassiveNotification(
                i18np("Moved 1 file no page had used for %3 days (%2) from “%4” to the trash.",
                      "Moved %1 files no page had used for %3 days (%2) from “%4” to the trash.",
                      r.tidiedCount, tidyDialog.sizeText(r.tidiedSize), settings.autoTidyDays, lib.nameAt(lib.indexForPath(path)))
                + " " + i18n("Trash… can put them back."), "long")
        const limit = settings.tidyHintMB * 1024 * 1024
        const dismissed = JSON.parse(settings.tidyDismissed || "{}")[notebookKey(path)] || 0
        setTidyHint(path, limit > 0 && r.size >= limit && r.size >= dismissed + limit
                    ? { notebook: path, count: r.count, size: r.size } : null)
    }
    // "Not Now": quiet until another tidyHintMB of unused files piles up on top of this
    function dismissTidyHint() {
        const hint = visibleTidyHint
        if (!hint)
            return
        const d = JSON.parse(settings.tidyDismissed || "{}")
        d[notebookKey(hint.notebook)] = hint.size
        settings.tidyDismissed = JSON.stringify(d)
        setTidyHint(hint.notebook, null)
    }
    readonly property var visibleTidyHint: tidyHints[currentNotebookPath] || null
    readonly property string visibleTidyText: visibleTidyHint
        ? i18np("“%3” has 1 picture or file that no page uses (%2).", "“%3” has %1 pictures and files that no page uses (%2).",
                visibleTidyHint.count, tidyDialog.sizeText(visibleTidyHint.size), lib.nameAt(lib.indexForPath(visibleTidyHint.notebook)))
        : ""
    // a few seconds after a notebook is opened (once an hour per notebook at most)
    Timer {
        id: tidyCheckTimer
        interval: 5000
        onTriggered: {
            const path = root.currentNotebookPath
            const last = root.tidyCheckedAt[path] || 0
            if (Date.now() - last > 60 * 60 * 1000)
                root.checkUnusedAssets(path)
        }
    }
    onCurrentNotebookPathChanged: tidyCheckTimer.restart()
    Connections {
        target: settings
        function onTidyHintMBChanged() { root.tidyCheckedAt = ({}); root.tidyHints = ({}); tidyCheckTimer.restart() }
        function onAutoTidyDaysChanged() { root.tidyCheckedAt = ({}); tidyCheckTimer.restart() }
    }

    TemplatePicker {
        id: templatePicker
        library: lib
        onPicked: (templateId) => root.createFromTemplate(templateId)
    }

    // ---- daily notes ----
    // Title presets (Qt date formats; "" = the locale's long date). Custom formats are typed in Settings.
    readonly property var dailyTitleFormats: [
        { key: "", label: i18nc("@item:inlistbox daily note title, %1 = example", "Long date (%1)", new Date().toLocaleDateString(Qt.locale(), Locale.LongFormat)) },
        { key: "yyyy-MM-dd", label: Qt.formatDate(new Date(), "yyyy-MM-dd") },
        { key: "ddd d MMM yyyy", label: Qt.locale().toString(new Date(), "ddd d MMM yyyy") },
        { key: "dddd d MMMM", label: Qt.locale().toString(new Date(), "dddd d MMMM") }
    ]
    function isoDate(d) {
        return d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0") + "-" + String(d.getDate()).padStart(2, "0")
    }
    // The section daily notes go in (made in the current notebook the first time if none is set or it's gone).
    function dailySection() {
        if (settings.dailySectionId.length > 0 && lib.pathForId(settings.dailySectionId).length > 0)
            return settings.dailySectionId
        const id = lib.ensureSection(currentIndex(), i18nc("default section name", "Daily Notes"))
        if (id.length > 0)
            settings.dailySectionId = id
        return id
    }
    // Opens the daily note for a date (yyyy-MM-dd; "" = today), making it if needed. `sectionId` defaults to the setting.
    function openDaily(iso, sectionId) {
        if (pageDoc.dirty) pageDoc.save()
        const sec = sectionId && sectionId.length > 0 ? sectionId : dailySection()
        const idx = lib.dailyPage(sec, iso && iso.length > 0 ? iso : isoDate(new Date()), true,
                                  settings.dailyTitleFormat, settings.dailyTemplate)
        if (idx.valid) {
            open(idx)
            refreshDailyDates()
        }
    }
    // dates with notes in the open daily note's section (for ‹ › and the calendar)
    property var dailyDates: []
    function refreshDailyDates() {
        dailyDates = pageDoc.daily.length > 0 ? lib.dailyDates(lib.idAt(lib.sectionOf(currentIndex()))) : []
    }
    Connections {
        target: pageDoc
        function onLoadedChanged() { root.refreshDailyDates() }
    }
    function openDailySibling(iso) {
        openDaily(iso, lib.idAt(lib.sectionOf(currentIndex())))
    }
    function showDailyCalendar(item) {
        const sec = pageDoc.daily.length > 0 ? lib.idAt(lib.sectionOf(currentIndex())) : dailySection()
        dailyCalendar.sectionId = sec
        dailyCalendar.dates = lib.dailyDates(sec)
        dailyCalendar.current = pageDoc.daily
        dailyCalendar.parent = item || root.contentItem
        dailyCalendar.x = 0
        dailyCalendar.y = item ? item.height : 0
        dailyCalendar.show(pageDoc.daily)
    }
    DailyCalendar {
        id: dailyCalendar
        property string sectionId: ""
        onPicked: (iso) => root.openDaily(iso, sectionId)
    }

    function newPage(asSubpage) {
        let cur = currentIndex()
        let parent = asSubpage && lib.kindAt(cur) === Library.Page ? cur : lib.sectionOf(cur)
        if (!parent.valid)
            parent = lib.sectionOf(lib.firstPage(lib.firstIndex()))
        if (!parent.valid) {
            sectionDialog.open()
            return
        }
        let idx = lib.createPage(parent, "")
        if (idx.valid) {
            open(idx)
            canvas.focusTitle()
        }
    }

    QQC2.Dialog {
        id: bookColors
        implicitWidth: Math.max(contentItem.implicitWidth + leftPadding + rightPadding, Kirigami.Units.gridUnit * (section ? 12 : 16))
        component SelectionRing: Rectangle {
            anchors.fill: parent
            radius: Kirigami.Units.cornerRadius
            color: "transparent"
            border.color: Kirigami.Theme.textColor
            border.width: 2
            z: 2
        }
        component Swatch: QQC2.ToolButton {
            id: swatch
            required property string modelData
            Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
            Layout.preferredHeight: Layout.preferredWidth
            width: Layout.preferredWidth
            height: Layout.preferredHeight
            readonly property bool current: bookColors.current.toLowerCase() === modelData.toLowerCase()
            highlighted: current
            SelectionRing { visible: !bookColors.section && swatch.current }
            Accessible.name: bookColors.section ? i18n("Section color %1", modelData) : i18n("Notebook color %1", modelData)
            QQC2.ToolTip.text: removable ? i18n("%1 (right-click to remove)", modelData) : modelData
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            contentItem: Item {
                Kirigami.Icon {
                    anchors.fill: parent
                    visible: !bookColors.section
                    readonly property string coverUrl: Icons.cover(bookColors.shape, swatch.modelData, bookColors.coverOnly)
                    source: coverUrl || Icons.get(bookColors.shape)
                    isMask: !coverUrl
                    color: isMask ? swatch.modelData : "transparent"
                }
                // a little section tab
                Rectangle {
                    visible: bookColors.section
                    anchors.centerIn: parent
                    width: parent.width * 0.8
                    height: parent.height * 0.6
                    radius: Kirigami.Units.cornerRadius
                    color: swatch.modelData
                    // ring around the section's current colour
                    Rectangle {
                        visible: swatch.current
                        anchors.fill: parent
                        anchors.margins: -3
                        radius: parent.radius + 3
                        color: "transparent"
                        border.width: 2
                        border.color: Kirigami.Theme.textColor
                    }
                }
            }
            onClicked: bookColors.chooseColor(modelData)
            // saved colours: right-click (or press and hold) to remove
            property bool removable: false
            TapHandler {
                enabled: swatch.removable
                acceptedButtons: Qt.RightButton
                onTapped: swatch.askRemove()
            }
            onPressAndHold: if (removable) askRemove()
            function askRemove() {
                savedColorMenu.color = modelData
                savedColorMenu.popup(swatch)
            }
        }
        parent: QQC2.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        // used for notebooks (icon colour), sections (tab colour) and section groups (marker colour)
        readonly property bool group: kind === Library.Group
        readonly property bool section: kind === Library.Section || group
        title: group ? i18n("Section Group Color") : kind === Library.Section ? i18n("Section Color") : i18n("Notebook Icon and Color")
        standardButtons: section ? QQC2.Dialog.Cancel : QQC2.Dialog.Ok | QQC2.Dialog.Cancel
        onAccepted: { if (!section) apply(current) }
        property string shape: "folder-notes"
        property bool coverOnly: false
        readonly property var shapes: [
            { icon: "folder-notes", label: i18n("Tabbed notebook (default)") },
            { icon: "notebook-classic", label: i18n("Classic") },
            { icon: "notebook-spiral", label: i18n("Spiral") },
            { icon: "group-book", label: i18n("Open book") },
            { icon: "group-briefcase", label: i18n("Work") },
            { icon: "group-home", label: i18n("Home") },
            { icon: "group-school", label: i18n("School") },
            { icon: "group-idea", label: i18n("Ideas") }
        ]
        property string path
        property string bookId
        property string current
        property string automatic
        property int kind: Library.Notebook
        // presets: one entry each; the section list starts with the colours new sections get
        readonly property var bookPresets: ["#ed6064", "#ed8b36", "#dbac28", "#54b76d",
                                            "#20b4ab", "#449deb", "#9875e9", "#e361aa",
                                            // primaries
                                            "#E02424", "#F57C00", "#FFCC00", "#2EA043", "#00A3E0", "#1F4FD8", "#6A1B9A", "#D81B60"]
        readonly property var sectionPresets: lib.sectionPalette().concat(
            ["#D64541", "#F5C518", "#8BC34A", "#1ABC9C", "#3F51B5", "#FF8A65", "#8D6E63", "#6C7A89", "#455A64",
             "#E02424", "#F57C00", "#FFCC00", "#2EA043", "#00A3E0", "#1F4FD8", "#6A1B9A", "#D81B60"])
        // saved custom colours (settings.savedColors, newest first, shared by every kind)
        property var saved: []
        readonly property int savedMax: 16
        function loadSaved() {
            let list = []
            try { list = JSON.parse(settings.savedColors) } catch (e) {}
            saved = Array.isArray(list) ? list.filter(c => /^#[0-9a-f]{6}$/.test(c)) : []
        }
        function isSaved(c) { return saved.indexOf(String(c).toLowerCase()) >= 0 }
        function saveColor(c) {
            c = String(c).toLowerCase()
            if (!/^#[0-9a-f]{6}$/.test(c)) return
            saved = [c].concat(saved.filter(x => x !== c)).slice(0, savedMax)
            settings.savedColors = JSON.stringify(saved)
        }
        function forgetColor(c) {
            saved = saved.filter(x => x !== String(c).toLowerCase())
            settings.savedColors = JSON.stringify(saved)
        }
        function pick(p) {
            loadSaved()
            path = p
            const idx = lib.indexForPath(p)
            bookId = lib.idAt(idx)
            kind = lib.kindAt(idx)
            current = lib.colorAt(idx)
            shape = section ? "folder-notes" : lib.iconNameAt(idx)
            coverOnly = !section && lib.coverOnlyAt(idx)
            automatic = kind === Library.Section ? lib.defaultSectionColor(idx) : ""
            open()
        }
        function apply(value) {
            const idx = lib.indexForPath(path)
            if (!idx.valid || lib.idAt(idx) !== bookId) {
                root.showPassiveNotification(group ? i18n("Section group moved. Choose its color again.")
                                             : section ? i18n("Section moved. Choose its color again.")
                                             : i18n("Notebook moved. Choose its color again."))
            } else {
                if (section)
                    lib.setNodeColor(idx, value)
                else
                    lib.setNotebookAppearance(idx, value, shape, coverOnly)
            }
            if (section) close()
        }
        function chooseColor(value) {
            if (section) apply(value)
            else current = value
        }
        contentItem: ColumnLayout {
            QQC2.Label {
                visible: !bookColors.section
                text: i18n("Icon")
                font.bold: true
            }
            GridLayout {
                visible: !bookColors.section
                columns: 4
                Layout.alignment: Qt.AlignHCenter
                Repeater {
                    model: bookColors.shapes
                    delegate: QQC2.ToolButton {
                        id: shapeButton
                        required property var modelData
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                        Layout.preferredHeight: Layout.preferredWidth
                        highlighted: bookColors.shape === modelData.icon
                        SelectionRing { visible: shapeButton.highlighted }
                        Accessible.checked: highlighted
                        Accessible.name: modelData.label
                        QQC2.ToolTip.text: modelData.label
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        contentItem: Kirigami.Icon {
                            readonly property string coverUrl: Icons.cover(shapeButton.modelData.icon, bookColors.current, bookColors.coverOnly)
                            source: coverUrl || Icons.get(shapeButton.modelData.icon)
                            isMask: bookColors.current.length > 0 && !coverUrl
                            color: isMask ? bookColors.current : "transparent"
                        }
                        onClicked: bookColors.shape = modelData.icon
                    }
                }
            }
            QQC2.Label {
                visible: !bookColors.section
                text: i18n("Color")
                font.bold: true
            }
            GridLayout {
                id: presetGrid
                columns: bookColors.section ? 8 : 4
                Layout.alignment: Qt.AlignHCenter
                Repeater {
                    model: bookColors.section ? bookColors.sectionPresets : bookColors.bookPresets
                    delegate: Swatch {}
                }
            }
            // saved custom colours: shared by notebooks, sections and groups (Custom… adds to it)
            QQC2.Label {
                text: i18n("Saved")
                font.bold: true
            }
            Flow {
                // lines up with the presets above, filled from the left
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: presetGrid.width
                spacing: presetGrid.columnSpacing
                Repeater {
                    model: bookColors.saved
                    delegate: Swatch { removable: true }
                }
                QQC2.ToolButton {
                    objectName: "saveColorButton"
                    width: Kirigami.Units.gridUnit * 2.5
                    height: width
                    icon.name: "list-add"
                    enabled: bookColors.current.length > 0 && !bookColors.isSaved(bookColors.current)
                    Accessible.name: i18n("Save Current Color")
                    QQC2.ToolTip.text: enabled ? i18n("Save the current color (%1)", bookColors.current)
                                               : i18n("Pick a color to save it here. Custom colors are saved automatically.")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    onClicked: bookColors.saveColor(bookColors.current)
                }
            }
            QQC2.Menu {
                id: savedColorMenu
                property string color
                QQC2.MenuItem {
                    text: i18n("Remove from Saved")
                    icon.name: "edit-delete-remove"
                    onTriggered: bookColors.forgetColor(savedColorMenu.color)
                }
            }
            QQC2.Switch {
                visible: !bookColors.section && bookColors.shape === "folder-notes"
                text: i18n("Color cover only")
                checked: bookColors.coverOnly
                onToggled: bookColors.coverOnly = checked
                QQC2.ToolTip.text: i18n("Keep the tabs in the theme’s text color.")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
            RowLayout {
                QQC2.Button {
                    text: bookColors.group ? i18n("No Color") : bookColors.section ? i18n("Automatic") : i18n("Default")
                    QQC2.ToolTip.text: bookColors.group ? i18n("No color marker on this group")
                                     : bookColors.section ? i18n("The color this section gets from its place in the list")
                                     : i18n("Follow the icon style")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    icon.source: bookColors.section ? "" : Icons.get(bookColors.shape); icon.color: "transparent"
                    onClicked: bookColors.chooseColor("")
                }
                QQC2.Button {
                    text: i18n("Custom…")
                    onClicked: {
                        customBookColor.selectedColor = bookColors.current || Kirigami.Theme.highlightColor
                        customBookColor.open()
                    }
                }
            }
        }
    }
    ColorDialog {
        id: customBookColor
        title: bookColors.title
        onAccepted: {
            const c = selectedColor.toString()
            bookColors.saveColor(c)
            bookColors.chooseColor(c)
        }
    }

    QQC2.Dialog {
        id: groupIcons
        objectName: "groupIconDialog"
        parent: QQC2.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: i18n("Section Group Icon")
        standardButtons: QQC2.Dialog.Cancel
        property string path
        property string groupId
        property string current
        // presets: one entry each (bundled icons, all three icon styles)
        readonly property var presets: [
            { icon: "folder", label: i18n("Folder") }, { icon: "group-briefcase", label: i18n("Work") },
            { icon: "group-home", label: i18n("Home") }, { icon: "group-person", label: i18n("People") },
            { icon: "group-school", label: i18n("School") }, { icon: "group-book", label: i18n("Reading") },
            { icon: "group-idea", label: i18n("Ideas") }, { icon: "group-code", label: i18n("Code") },
            { icon: "group-money", label: i18n("Money") }, { icon: "group-travel", label: i18n("Travel") },
            { icon: "group-globe", label: i18n("World") }, { icon: "group-nature", label: i18n("Nature") },
            { icon: "group-health", label: i18n("Health") }, { icon: "group-heart", label: i18n("Favourites") },
            { icon: "group-music", label: i18n("Music") }, { icon: "group-flag", label: i18n("Goals") },
            { icon: "group-archive", label: i18n("Archive") }, { icon: "starred-symbolic", label: i18n("Starred") },
            { icon: "tag", label: i18n("Tagged") }, { icon: "view-calendar-day", label: i18n("Calendar") },
            { icon: "folder-pictures", label: i18n("Pictures") }
        ]
        function pick(p) {
            path = p
            const idx = lib.indexForPath(p)
            groupId = lib.idAt(idx)
            current = lib.groupIconAt(idx)
            open()
        }
        function apply(value) {
            const idx = lib.indexForPath(path)
            if (!idx.valid || lib.idAt(idx) !== groupId)
                root.showPassiveNotification(i18n("Section group moved. Choose its icon again."))
            else
                lib.setGroupIcon(idx, value)
            close()
        }
        // Sizes from the content explicitly: left to the style, the Dialog's implicitWidth looped through its title
        // header and the layout (a binding-loop warning at startup).
        contentWidth: groupIconColumn.implicitWidth
        contentHeight: groupIconColumn.implicitHeight
        contentItem: ColumnLayout {
            id: groupIconColumn
            GridLayout {
                columns: 7
                Layout.alignment: Qt.AlignHCenter
                Repeater {
                    model: groupIcons.presets
                    delegate: QQC2.ToolButton {
                        required property var modelData
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                        Layout.preferredHeight: Layout.preferredWidth
                        highlighted: groupIcons.current === modelData.icon
                        icon.source: Icons.get(modelData.icon); icon.color: "transparent"
                        icon.width: Kirigami.Units.iconSizes.medium
                        icon.height: Kirigami.Units.iconSizes.medium
                        display: QQC2.AbstractButton.IconOnly
                        text: modelData.label
                        Accessible.name: i18n("Group icon %1", modelData.label)
                        QQC2.ToolTip.text: modelData.label
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        onClicked: groupIcons.apply(modelData.icon)
                    }
                }
            }
            QQC2.Button {
                objectName: "noGroupIcon"
                Layout.alignment: Qt.AlignHCenter
                text: i18n("No Icon")
                checkable: true
                checked: groupIcons.current.length === 0
                onClicked: groupIcons.apply("")
            }
        }
    }

    // Right-click menu for anything in the library, laid out like OneNote's for each kind. KindItem / KindSep
    // show only for the listed kinds (and `shown`); hidden ones take no room.
    component KindItem: QQC2.MenuItem {
        property var kinds: []
        property bool shown: true
        visible: shown && kinds.indexOf(nodeMenu.kind) >= 0
        height: visible ? implicitHeight : 0
        icon.color: "transparent"
    }
    component KindSep: QQC2.MenuSeparator {
        property var kinds: []
        property bool shown: true
        visible: shown && kinds.indexOf(nodeMenu.kind) >= 0
        height: visible ? implicitHeight : 0
    }
    QQC2.Menu {
        id: nodeMenu
        property string path: ""
        property int kind: -1
        // built-in sync, per notebook (folder name = the notebook's folder in the library)
        readonly property string folder: path.split("/").pop()
        // from the properties themselves, so it follows changes (a bare read in a block isn't tracked once compiled)
        readonly property bool synced: cloudSyncCtl.wholeLibrary || cloudSyncCtl.notebooks.indexOf(folder) >= 0
        readonly property bool syncShown: kind === Library.Notebook && cloudSyncCtl.available
        property string nodeId: ""
        property bool hasSubpages: false
        property int row: 0
        property int siblings: 0
        readonly property bool folded: root.collapsedPageIds.indexOf(nodeId) >= 0
        readonly property var pg: [Library.Page]
        readonly property var nb: [Library.Notebook]
        readonly property var sec: [Library.Section]
        readonly property var grp: [Library.Group]
        readonly property var all: [Library.Notebook, Library.Section, Library.Group, Library.Page]

        // ---- notebook: sync ----
        KindItem {
            kinds: nodeMenu.nb
            shown: nodeMenu.syncShown && cloudSyncCtl.account !== "" && nodeMenu.synced
            enabled: cloudSyncCtl.enabled && cloudSyncCtl.state !== SyncController.Syncing
            text: i18nc("@action:inmenu", "Sync This Notebook Now   (Shift+F9)")
            icon.source: Icons.get("document-sync")
            onTriggered: cloudSyncCtl.syncNow()
        }
        KindItem {
            kinds: nodeMenu.nb
            shown: nodeMenu.syncShown
            text: cloudSyncCtl.account === "" ? i18nc("@action:inmenu", "Sync with Google Drive…")
                : nodeMenu.synced ? i18nc("@action:inmenu", "Stop Syncing with Google Drive")
                : i18nc("@action:inmenu", "Sync with Google Drive")
            icon.source: Icons.get("folder-sync")
            onTriggered: {
                if (cloudSyncCtl.account === "") {
                    root.openSettings()
                    return
                }
                const wasWhole = cloudSyncCtl.wholeLibrary
                const name = lib.nameAt(lib.indexForPath(nodeMenu.path))
                cloudSyncCtl.setNotebookSynced(nodeMenu.folder, !nodeMenu.synced)
                if (cloudSyncCtl.isNotebookSynced(nodeMenu.folder))
                    root.showPassiveNotification(i18n("“%1” now syncs with Google Drive.", name))
                else if (wasWhole)
                    root.showPassiveNotification(i18n("“%1” no longer syncs. The other notebooks still do (Settings ▸ Sync).", name))
                else
                    root.showPassiveNotification(i18n("“%1” no longer syncs. Its copy in Google Drive stays.", name))
            }
        }
        KindItem {
            kinds: nodeMenu.nb
            shown: nodeMenu.syncShown
            text: i18nc("@action:inmenu", "Notebook Sync Status…")
            icon.source: Icons.get("sync-status")
            onTriggered: { syncStatusDialog.path = nodeMenu.path; syncStatusDialog.open() }
        }
        KindSep { kinds: nodeMenu.nb; shown: nodeMenu.syncShown }

        // ---- page: clipboard ----
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "Cut")
            icon.source: Icons.get("edit-cut")
            onTriggered: root.clipPage(nodeMenu.path, true)
        }
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "Copy")
            icon.source: Icons.get("edit-copy")
            onTriggered: root.clipPage(nodeMenu.path, false)
        }
        KindItem {
            kinds: [Library.Page, Library.Section]
            enabled: root.pageClip.id !== undefined && lib.pathForId(root.pageClip.id).length > 0
            text: root.pageClip.id !== undefined
                  ? i18nc("@action:inmenu paste page", "Paste “%1”", root.pageClip.name) : i18nc("@action:inmenu", "Paste")
            icon.source: Icons.get("edit-paste")
            onTriggered: root.pastePage(nodeMenu.path)
        }
        KindSep { kinds: nodeMenu.pg }

        // ---- page: new / structure ----
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "New Page")
            icon.source: Icons.get("document-new")
            onTriggered: root.newPageAfter(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "New Subpage")
            icon.source: Icons.get("format-indent-more")
            onTriggered: { root.open(lib.indexForPath(nodeMenu.path)); root.newPage(true) }
        }
        KindItem {
            kinds: [Library.Notebook, Library.Group]
            text: i18nc("@action:inmenu", "New Section…")
            icon.source: Icons.get("view-pim-notes")
            onTriggered: { sectionDialog.notebookPath = nodeMenu.path; sectionDialog.open() }
        }
        KindItem {
            kinds: [Library.Notebook, Library.Section, Library.Group]
            text: i18nc("@action:inmenu", "New Section Group…")
            icon.source: Icons.get("folder-new")
            // on a section: the group goes next to it
            onTriggered: { sectionDialog.notebookPath = nodeMenu.path; sectionDialog.makeGroup = true; sectionDialog.open() }
        }
        KindItem {
            kinds: nodeMenu.sec
            text: i18nc("@action:inmenu", "New Page from Template…")
            icon.source: Icons.get("document-new-from-template")
            onTriggered: { root.open(lib.indexForPath(nodeMenu.path)); root.newPageFromTemplate(false) }
        }
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "Make Subpage")
            enabled: nodeMenu.row > 0
            icon.source: Icons.get("format-indent-more")
            onTriggered: root.setPageLevel(nodeMenu.path, +1)
        }
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "Promote Subpage")
            enabled: lib.kindAt(lib.parent(lib.indexForPath(nodeMenu.path))) === Library.Page
            icon.source: Icons.get("format-indent-less")
            onTriggered: root.setPageLevel(nodeMenu.path, -1)
        }
        KindItem {
            kinds: nodeMenu.pg
            shown: nodeMenu.hasSubpages
            text: nodeMenu.folded ? i18nc("@action:inmenu", "Show Subpages") : i18nc("@action:inmenu", "Hide Subpages")
            icon.source: Icons.get(nodeMenu.folded ? "arrow-right" : "arrow-down")
            onTriggered: root.toggleFold(nodeMenu.nodeId)
        }
        KindSep { kinds: nodeMenu.all }

        // ---- links, place ----
        KindItem {
            kinds: nodeMenu.all
            text: nodeMenu.kind === Library.Page ? i18nc("@action:inmenu", "Copy Link to Page")
                : nodeMenu.kind === Library.Section ? i18nc("@action:inmenu", "Copy Link to Section")
                : nodeMenu.kind === Library.Group ? i18nc("@action:inmenu", "Copy Link to Section Group")
                : i18nc("@action:inmenu", "Copy Link to Notebook")
            icon.source: Icons.get("insert-link")
            onTriggered: root.copyItemLink(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.nb
            shown: Qt.platform.os !== "android"
            text: i18nc("@action:inmenu", "Open Notebook Folder")
            icon.source: Icons.get("folder-open")
            onTriggered: Qt.openUrlExternally("file://" + nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "Move or Copy…")
            icon.source: Icons.get("go-jump")
            onTriggered: { moveDialog.path = nodeMenu.path; moveDialog.open() }
        }
        KindSep { kinds: nodeMenu.all }
        KindItem {
            kinds: nodeMenu.all
            enabled: nodeMenu.row > 0
            text: nodeMenu.kind === Library.Section ? i18nc("@action:inmenu", "Move Left") : i18nc("@action:inmenu", "Move Up")
            icon.source: Icons.get(nodeMenu.kind === Library.Section ? "go-previous" : "go-up")
            onTriggered: root.moveNodeBy(nodeMenu.path, -1)
        }
        KindItem {
            kinds: nodeMenu.all
            enabled: nodeMenu.row < nodeMenu.siblings - 1
            text: nodeMenu.kind === Library.Section ? i18nc("@action:inmenu", "Move Right") : i18nc("@action:inmenu", "Move Down")
            icon.source: Icons.get(nodeMenu.kind === Library.Section ? "go-next" : "go-down")
            onTriggered: root.moveNodeBy(nodeMenu.path, +1)
        }
        KindSep { kinds: nodeMenu.all }

        // ---- naming, looks, upkeep ----
        KindItem {
            kinds: nodeMenu.all
            text: i18nc("@action:inmenu", "Rename…")
            icon.source: Icons.get("edit-rename")
            onTriggered: root.askRename(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.nb
            text: i18nc("@action:inmenu", "Notebook Icon and Color…")
            icon.source: Icons.get("color-picker")
            onTriggered: bookColors.pick(nodeMenu.path)
        }
        KindItem {
            kinds: [Library.Section, Library.Group]
            text: nodeMenu.kind === Library.Group ? i18nc("@action:inmenu", "Section Group Color…") : i18nc("@action:inmenu", "Section Color…")
            icon.source: Icons.get("color-picker")
            onTriggered: bookColors.pick(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.grp
            text: i18nc("@action:inmenu", "Section Group Icon…")
            icon.source: Icons.get("group-briefcase")
            onTriggered: groupIcons.pick(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.sec
            text: i18nc("@action:inmenu", "Sort Pages…")
            icon.source: Icons.get("view-sort-ascending")
            onTriggered: root.showSortMenu(nodeMenu.path, null)
        }
        KindItem {
            kinds: nodeMenu.pg
            text: i18nc("@action:inmenu", "Save as Template…")
            icon.source: Icons.get("document-save-as-template")
            onTriggered: root.askSaveTemplate(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.nb
            text: i18nc("@action:inmenu", "Tidy Notebook…")
            icon.source: Icons.get("edit-clear-all")
            onTriggered: root.askTidy(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.nb
            text: i18nc("@action:inmenu", "Notebook Recycle Bin")
            icon.source: Icons.get("notebook-recycle-bin")
            onTriggered: root.openTrash(lib.nameAt(lib.indexForPath(nodeMenu.path)))
        }
        KindItem {
            kinds: nodeMenu.nb
            text: i18nc("@action:inmenu", "Properties…")
            icon.source: Icons.get("document-properties")
            onTriggered: { propertiesDialog.path = nodeMenu.path; propertiesDialog.open() }
        }
        QQC2.MenuSeparator {}
        KindItem {
            kinds: nodeMenu.nb
            text: i18nc("@action:inmenu", "Close This Notebook")
            icon.source: Icons.get("notebook-close")
            onTriggered: root.closeNotebook(nodeMenu.path)
        }
        KindItem {
            kinds: nodeMenu.all
            text: nodeMenu.kind === Library.Page ? i18nc("@action:inmenu", "Delete Page")
                : nodeMenu.kind === Library.Section ? i18nc("@action:inmenu", "Delete Section…")
                : nodeMenu.kind === Library.Group ? i18nc("@action:inmenu", "Delete Section Group…")
                : i18nc("@action:inmenu", "Delete Notebook…")
            icon.source: Icons.get("edit-delete")
            onTriggered: root.askRemove(nodeMenu.path)
        }
    }

    // Move or Copy (pages): pick a section, then Move or Copy
    Kirigami.Dialog {
        id: moveDialog
        property string path: ""
        property string target: ""
        title: i18nc("@title:dialog", "Move or Copy “%1”", lib.nameAt(lib.indexForPath(path)))
        preferredWidth: Kirigami.Units.gridUnit * 22
        preferredHeight: Kirigami.Units.gridUnit * 20
        standardButtons: Kirigami.Dialog.Cancel
        onOpened: target = ""
        customFooterActions: [
            Kirigami.Action {
                text: i18nc("@action:button", "Move")
                icon.source: Icons.get("go-jump"); icon.color: "transparent"
                enabled: moveDialog.target.length > 0
                         && moveDialog.target !== lib.pathAt(lib.sectionOf(lib.indexForPath(moveDialog.path)))
                onTriggered: {
                    moveDialog.close()
                    root.movePageToSection(moveDialog.path, moveDialog.target)
                }
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Copy")
                icon.source: Icons.get("edit-copy"); icon.color: "transparent"
                enabled: moveDialog.target.length > 0
                onTriggered: {
                    moveDialog.close()
                    root.copyPageTo(moveDialog.path, moveDialog.target, "")
                }
            }
        ]
        ListView {
            id: moveList
            clip: true
            model: NodeListModel { library: lib; allSections: true }
            delegate: QQC2.ItemDelegate {
                required property string name
                required property string path
                required property string color
                width: ListView.view.width
                text: path === lib.pathAt(lib.sectionOf(lib.indexForPath(moveDialog.path)))
                      ? i18nc("section name, the page is in it now", "%1  (current)", name) : name
                highlighted: moveDialog.target === path
                icon.source: Icons.get("view-pim-notes")
                icon.color: color
                onClicked: moveDialog.target = path
                onDoubleClicked: { moveDialog.target = path; moveDialog.customFooterActions[0].trigger() }
            }
        }
    }

    // Notebook ▸ Properties…
    Kirigami.Dialog {
        id: propertiesDialog
        property string path: ""
        property var info: ({})
        title: i18nc("@title:dialog", "Notebook Properties")
        preferredWidth: Kirigami.Units.gridUnit * 26
        standardButtons: Kirigami.Dialog.Close
        onOpened: info = lib.nodeInfo(path)
        function refresh() { info = lib.nodeInfo(path) }
        Connections {
            target: lib
            function onDataChanged() { if (propertiesDialog.opened) propertiesDialog.refresh() }
            function onModelReset() { if (propertiesDialog.opened) propertiesDialog.refresh() }
        }
        Kirigami.FormLayout {
            RowLayout {
                Kirigami.FormData.label: i18nc("@label", "Name:")
                Kirigami.Icon {
                    readonly property var idx: lib.indexForPath(propertiesDialog.path)
                    source: Icons.cover(lib.iconNameAt(idx), lib.colorAt(idx), lib.coverOnlyAt(idx)) || Icons.get(lib.iconNameAt(idx) || "folder-notes")
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                }
                QQC2.Label { text: propertiesDialog.info.name || ""; font.bold: true }
                QQC2.ToolButton {
                    text: i18nc("@action:button", "Rename…")
                    icon.source: Icons.get("edit-rename"); icon.color: "transparent"
                    display: QQC2.AbstractButton.IconOnly
                    QQC2.ToolTip.text: text; QQC2.ToolTip.visible: hovered
                    onClicked: root.askRename(propertiesDialog.path)
                }
                QQC2.ToolButton {
                    text: i18nc("@action:button", "Icon and Color…")
                    icon.source: Icons.get("color-picker"); icon.color: "transparent"
                    display: QQC2.AbstractButton.IconOnly
                    QQC2.ToolTip.text: text; QQC2.ToolTip.visible: hovered
                    onClicked: bookColors.pick(propertiesDialog.path)
                }
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Contains:")
                text: i18ncp("notebook contents", "%1 section", "%1 sections", propertiesDialog.info.sections || 0)
                      + (propertiesDialog.info.groups ? ", " + i18ncp("notebook contents", "%1 section group", "%1 section groups", propertiesDialog.info.groups) : "")
                      + ", " + i18ncp("notebook contents", "%1 page", "%1 pages", propertiesDialog.info.pages || 0)
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Size on disk:")
                text: Qt.locale().formattedDataSize(propertiesDialog.info.bytes || 0)
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Last changed:")
                visible: !!propertiesDialog.info.modified
                text: propertiesDialog.info.modified ? new Date(propertiesDialog.info.modified).toLocaleString(Qt.locale(), Locale.ShortFormat) : ""
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Oldest page:")
                visible: !!propertiesDialog.info.created
                text: propertiesDialog.info.created ? new Date(propertiesDialog.info.created).toLocaleDateString(Qt.locale(), Locale.ShortFormat) : ""
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Sync:")
                visible: cloudSyncCtl.available
                text: cloudSyncCtl.account === "" ? i18n("Google Drive isn't set up")
                    : (cloudSyncCtl.wholeLibrary || cloudSyncCtl.notebooks.indexOf(propertiesDialog.path.split("/").pop()) >= 0)
                      ? i18n("Syncs with Google Drive (%1)", cloudSyncCtl.account) : i18n("Only on this device")
            }
            RowLayout {
                Kirigami.FormData.label: i18nc("@label", "Location:")
                Layout.maximumWidth: Kirigami.Units.gridUnit * 18
                QQC2.Label {
                    Layout.fillWidth: true
                    text: propertiesDialog.path
                    elide: Text.ElideMiddle
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: locHover.hovered
                    HoverHandler { id: locHover }
                }
                QQC2.ToolButton {
                    visible: Qt.platform.os !== "android"
                    text: i18nc("@action:button", "Open Folder")
                    icon.source: Icons.get("folder-open"); icon.color: "transparent"
                    display: QQC2.AbstractButton.IconOnly
                    QQC2.ToolTip.text: text; QQC2.ToolTip.visible: hovered
                    onClicked: Qt.openUrlExternally("file://" + propertiesDialog.path)
                }
            }
        }
    }

    // Notebook ▸ Notebook Sync Status…
    Kirigami.Dialog {
        id: syncStatusDialog
        property string path: ""
        readonly property bool included: cloudSyncCtl.wholeLibrary || cloudSyncCtl.notebooks.indexOf(path.split("/").pop()) >= 0
        // an unset QDateTime arrives as an Invalid Date (which still has getTime)
        readonly property bool hasSynced: !!cloudSyncCtl.lastSync && !isNaN(cloudSyncCtl.lastSync.getTime())
        title: i18nc("@title:dialog", "Notebook Sync Status")
        preferredWidth: Kirigami.Units.gridUnit * 24
        standardButtons: Kirigami.Dialog.Close
        customFooterActions: [
            Kirigami.Action {
                text: i18nc("@action:button", "Sync Now")
                icon.source: Icons.get("document-sync"); icon.color: "transparent"
                enabled: cloudSyncCtl.account !== "" && cloudSyncCtl.enabled && syncStatusDialog.included
                         && cloudSyncCtl.state !== SyncController.Syncing
                onTriggered: cloudSyncCtl.syncNow()
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Sync Settings…")
                icon.source: Icons.get("configure"); icon.color: "transparent"
                onTriggered: { syncStatusDialog.close(); root.openSettings() }
            }
        ]
        function stateText() {
            if (cloudSyncCtl.account === "")
                return i18n("Not signed in to Google Drive.")
            if (!included)
                return i18n("This notebook stays on this device. Turn syncing on from its right-click menu.")
            switch (cloudSyncCtl.state) {
            case SyncController.Syncing: return i18n("Syncing…")
            case SyncController.Off: return i18n("Sync is off on this device.")
            case SyncController.Offline:
            case SyncController.Error:
            case SyncController.SignedOut: return cloudSyncCtl.message
            }
            return hasSynced ? i18n("Up to date") : i18n("Not synced yet")
        }
        Kirigami.FormLayout {
            RowLayout {
                Kirigami.FormData.label: i18nc("@label", "Notebook:")
                Kirigami.Icon {
                    source: Icons.get(syncStatusDialog.included && cloudSyncCtl.state === SyncController.Error ? "dialog-close"
                                      : syncStatusDialog.included && cloudSyncCtl.account !== "" ? "dialog-ok" : "document-sync")
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                }
                QQC2.Label { text: lib.nameAt(lib.indexForPath(syncStatusDialog.path)); font.bold: true }
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Status:")
                Layout.maximumWidth: Kirigami.Units.gridUnit * 16
                wrapMode: Text.Wrap
                text: syncStatusDialog.stateText()
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Last synced:")
                visible: syncStatusDialog.included && syncStatusDialog.hasSynced
                text: visible ? cloudSyncCtl.lastSync.toLocaleString(Qt.locale(), Locale.ShortFormat) : ""
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "Account:")
                visible: cloudSyncCtl.account !== ""
                text: cloudSyncCtl.account
            }
            QQC2.Label {
                Kirigami.FormData.label: i18nc("@label", "In Drive:")
                visible: syncStatusDialog.included && cloudSyncCtl.account !== ""
                text: cloudSyncCtl.remoteFolder + "/" + syncStatusDialog.path.split("/").pop()
            }
        }
    }

    // ⋮ ▸ Open Closed Notebook…
    Kirigami.Dialog {
        id: closedDialog
        title: i18nc("@title:dialog", "Open a Closed Notebook")
        preferredWidth: Kirigami.Units.gridUnit * 22
        standardButtons: Kirigami.Dialog.Close
        ColumnLayout {
            spacing: 0
            Layout.preferredWidth: Kirigami.Units.gridUnit * 20
            Repeater {
                model: lib.closedList
                delegate: QQC2.ItemDelegate {
                    required property var modelData
                    Layout.fillWidth: true
                    text: modelData.name
                    icon.source: Icons.cover("folder-notes", modelData.color || "", true) || Icons.get("folder-notes")
                    icon.color: "transparent"
                    onClicked: { closedDialog.close(); root.reopenNotebook(modelData.id) }
                }
            }
            QQC2.Label {
                visible: lib.closedList.length === 0
                text: i18n("No notebooks are closed.")
                Layout.margins: Kirigami.Units.largeSpacing
            }
        }
    }

    Kirigami.Dialog {
        id: trashDialog
        property var all: []
        property string notebook: ""
        readonly property var items: notebook.length > 0 ? all.filter(i => i.notebook === notebook) : all
        title: notebook.length > 0 ? i18nc("@title:dialog", "Recycle Bin: %1", notebook) : i18nc("@title:dialog", "Trash")
        customFooterActions: [
            Kirigami.Action {
                text: i18nc("@action:button", "Show All Notebooks")
                visible: trashDialog.notebook.length > 0
                onTriggered: trashDialog.notebook = ""
            }
        ]
        preferredWidth: Kirigami.Units.gridUnit * 28
        preferredHeight: Kirigami.Units.gridUnit * 22
        standardButtons: Kirigami.Dialog.Close
        onOpened: all = lib.trashItems()
        ListView {
            clip: true
            model: trashDialog.items
            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                visible: trashDialog.items.length === 0
                icon.source: Icons.get("user-trash"); icon.color: "transparent"
                text: i18n("The trash is empty")
            }
            delegate: QQC2.ItemDelegate {
                id: trashRow
                required property var modelData
                width: ListView.view.width
                contentItem: RowLayout {
                    Kirigami.Icon {
                        source: Icons.get(trashRow.modelData.kind === Library.Page ? "note"
                              : trashRow.modelData.kind === Library.Section ? "view-pim-notes"
                              : trashRow.modelData.kind === Library.Files ? "folder-pictures" : "folder-notes")
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: trashRow.modelData.notebook.length > 0
                            ? i18nc("item name, notebook", "%1  (%2)", trashRow.modelData.name, trashRow.modelData.notebook)
                            : trashRow.modelData.name
                    }
                    QQC2.ToolButton {
                        icon.source: Icons.get("edit-undo"); icon.color: "transparent"
                        text: i18nc("@action:button", "Restore")
                        onClicked: {
                            const name = trashRow.modelData.name
                            const back = lib.restoreFromTrash(trashRow.modelData.path)
                            if (back.length > 0) {
                                root.open(lib.indexForPath(back))
                                root.showPassiveNotification(i18n("“%1” restored", name))
                            }
                            // last: resetting the model destroys this delegate
                            trashDialog.all = lib.trashItems()
                        }
                    }
                    QQC2.ToolButton {
                        icon.source: Icons.get("edit-delete-remove"); icon.color: "transparent"
                        display: QQC2.AbstractButton.IconOnly
                        text: i18nc("@action:button", "Delete Permanently")
                        QQC2.ToolTip.text: text
                        QQC2.ToolTip.visible: hovered
                        onClicked: { purgeDialog.item = trashRow.modelData; purgeDialog.open() }
                    }
                }
            }
        }
    }

    Kirigami.PromptDialog {
        id: purgeDialog
        property var item: ({})
        title: i18nc("@title:dialog", "Delete Permanently")
        subtitle: i18n("“%1” will be erased from disk. This cannot be undone.", item.name || "")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: {
            lib.deleteFromTrash(item.path)
            trashDialog.all = lib.trashItems()
        }
    }

    Kirigami.PromptDialog {
        id: renameDialog
        property string path: ""
        title: i18nc("@title:dialog", "Rename")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onOpened: {
            renameField.text = lib.nameAt(lib.indexForPath(path))
            renameField.forceActiveFocus()
            renameField.selectAll()
        }
        onAccepted: root.renameNode(path, renameField.text)
        QQC2.TextField {
            id: renameField
            // a fixed width: the field's own implicit width depends on the style (tiny with Windows' native one)
            implicitWidth: Kirigami.Units.gridUnit * 18
            onAccepted: renameDialog.accept()
        }
    }

    Kirigami.PromptDialog {
        id: removeDialog
        property string path: ""
        readonly property int kind: lib.kindAt(lib.indexForPath(path))
        title: kind === Library.Section ? i18nc("@title:dialog", "Delete Section")
             : kind === Library.Group ? i18nc("@title:dialog", "Delete Section Group")
             : i18nc("@title:dialog", "Delete Notebook")
        subtitle: i18n("“%1” and everything in it will be moved to the “_trash” folder. Nothing is erased from disk.",
                       lib.nameAt(lib.indexForPath(path)))
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: root.removeNode(path)
    }

    Kirigami.PromptDialog {
        id: sectionDialog
        title: makeGroup ? i18nc("@title:dialog", "New Section Group") : i18nc("@title:dialog", "New Section")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        // notebook or group to add to ("" = where the current page is)
        property string notebookPath: ""
        property bool makeGroup: false
        onClosed: { notebookPath = ""; makeGroup = false }
        onOpened: { sectionName.text = ""; sectionName.forceActiveFocus() }
        onAccepted: {
            if (makeGroup) {
                const where = notebookPath.length > 0 ? lib.indexForPath(notebookPath) : lib.sectionOf(root.currentIndex())
                const g = lib.createGroup(where, sectionName.text)
                if (g.valid) {
                    // a group starts with one section and page, so there's somewhere to write
                    const s = lib.createSection(g, i18n("New Section"))
                    if (s.valid) {
                        root.open(lib.createPage(s, ""))
                        canvas.focusTitle()
                    }
                }
                return
            }
            let nb = notebookPath.length > 0 ? lib.indexForPath(notebookPath) : lib.sectionOf(root.currentIndex())
            if (!nb.valid)
                nb = lib.notebookOf(root.currentIndex())
            if (!nb.valid)
                nb = lib.firstIndex()
            if (!nb.valid)
                nb = lib.createNotebook(i18n("My Notebook"))
            let sec = lib.createSection(nb, sectionName.text)
            if (sec.valid) {
                root.open(lib.createPage(sec, ""))
                canvas.focusTitle()
            }
        }
        QQC2.TextField {
            id: sectionName
            implicitWidth: Kirigami.Units.gridUnit * 18
            placeholderText: sectionDialog.makeGroup ? i18n("Group name") : i18n("Section name")
            onAccepted: sectionDialog.accept()
        }
    }

    Kirigami.PromptDialog {
        id: notebookDialog
        title: i18nc("@title:dialog", "New Notebook")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onOpened: { notebookName.text = ""; notebookName.forceActiveFocus() }
        onAccepted: {
            let nb = lib.createNotebook(notebookName.text)
            if (!nb.valid)
                return
            let sec = lib.createSection(nb, i18n("New Section"))
            root.open(lib.createPage(sec, ""))
            canvas.focusTitle()
        }
        QQC2.TextField {
            id: notebookName
            implicitWidth: Kirigami.Units.gridUnit * 18
            placeholderText: i18n("Notebook name")
            onAccepted: notebookDialog.accept()
        }
    }

    pageStack.initialPage: Kirigami.Page {
        id: mainPage
        padding: 0
        // Full Page: no header (it comes back with the ribbon, over the page, from the strip at the top)
        globalToolBarStyle: root.fullPage ? Kirigami.ApplicationHeaderStyle.None : root.pageStack.globalToolBar.actualStyle
        title: {
            if (root.compact)
                return root.mobileTitles[root.mobileLevel]
            let sec = lib.sectionOf(lib.indexForPath(root.currentPath))
            let nb = lib.notebookOf(sec)
            return sec.valid ? lib.nameAt(nb) + "  ›  " + lib.nameAt(sec) : i18n("Dormer")
        }

        actions: [
            Kirigami.Action {
                // phone layout: up to the pages, then to the notebooks
                text: root.mobileLevel === 2 ? i18nc("@action:button", "Pages") : i18nc("@action:button", "Notebooks")
                icon.source: Icons.get("go-previous"); icon.color: "transparent"
                visible: root.compact && root.mobileLevel > 0
                displayHint: Kirigami.DisplayHint.KeepVisible
                onTriggered: root.mobileUp()
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Back")
                icon.source: Icons.get("go-previous"); icon.color: "transparent"
                // the phone layout's back arrow goes up a level; page history is in the ⋮ menu there
                displayHint: root.compact ? Kirigami.DisplayHint.AlwaysHide : Kirigami.DisplayHint.NoPreference
                visible: nav.back.length > 0
                tooltip: i18n("Back to the page you came from (Alt+Left)")
                onTriggered: nav.goBack()
            },
            Kirigami.Action {
                // built-in sync: shown once signed in; click = sync now, the tooltip tells the state
                text: i18nc("@action:button", "Sync")
                visible: cloudSyncCtl.account !== ""
                icon.source: Icons.get("document-sync"); icon.color: "transparent"
                displayHint: Kirigami.DisplayHint.IconOnly
                enabled: cloudSyncCtl.enabled && cloudSyncCtl.state !== SyncController.Syncing
                tooltip: {
                    switch (cloudSyncCtl.state) {
                    case SyncController.Syncing: return i18n("Syncing with Google Drive…")
                    case SyncController.Off: return i18n("Sync is off (Settings ▸ Sync)")
                    case SyncController.Offline:
                    case SyncController.Error:
                    case SyncController.SignedOut: return cloudSyncCtl.message
                    }
                    return cloudSyncCtl.lastSync.getTime
                        ? i18n("Synced with Google Drive %1. Click to sync now.", cloudSyncCtl.lastSync.toLocaleString(Qt.locale(), Locale.ShortFormat))
                        : i18n("Sync now with Google Drive")
                }
                onTriggered: cloudSyncCtl.syncNow()
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Search")
                icon.source: Icons.get("search"); icon.color: "transparent"
                shortcut: "Ctrl+E"
                tooltip: i18n("Search all notebooks (Ctrl+E)")
                onTriggered: searchPopup.start(canvas.findTerm)
            },
            Kirigami.Action {
                text: i18nc("@action:button", "New Page")
                // shown in the header only if enabled in Settings; the shortcut is on its copy in root.menuCommands
                visible: settings.headerNewButtons
                icon.source: Icons.get("document-new"); icon.color: "transparent"
                onTriggered: root.newPage(false)
            },
            Kirigami.Action {
                text: i18nc("@action:button", "New Subpage")
                // shown in the header only if enabled in Settings; the shortcut is on its copy in root.menuCommands
                visible: settings.headerNewButtons
                icon.source: Icons.get("format-indent-more"); icon.color: "transparent"
                enabled: lib.kindAt(root.currentIndex()) === Library.Page
                onTriggered: root.newPage(true)
            },
            Kirigami.Action {
                text: i18nc("@action:inmenu", "Go to Page…")
                icon.source: Icons.get("go-jump"); icon.color: "transparent"
                shortcut: "Ctrl+O"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: root.showQuick(false)
            },
            Kirigami.Action {
                text: i18nc("@action:inmenu", "Command Palette…")
                icon.source: Icons.get("system-run"); icon.color: "transparent"
                shortcut: "Ctrl+P"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: root.showQuick(true)
            },
            Kirigami.Action {
                text: i18nc("@action:button", "New Section")
                // shown in the header only if enabled in Settings; the shortcut is on its copy in root.menuCommands
                visible: settings.headerNewButtons
                icon.source: Icons.get("tab-new"); icon.color: "transparent"
                onTriggered: sectionDialog.open()
            },
            Kirigami.Action {
                text: i18nc("@action:inmenu", "Save Page as Template…")
                icon.source: Icons.get("document-save-as-template"); icon.color: "transparent"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                enabled: pageDoc.loaded
                onTriggered: root.askSaveTemplate(pageDoc.path)
            },
            Kirigami.Action {
                id: layoutMenu
                text: i18nc("@action:inmenu", "Sidebar Layout")
                icon.source: Icons.get("view-split-left-right"); icon.color: "transparent"
                displayHint: Kirigami.DisplayHint.AlwaysHide
            },
            Kirigami.Action {
                text: i18nc("@action:inmenu", "Import from OneNote")
                icon.source: Icons.get("document-import"); icon.color: "transparent"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                visible: oneNote.available
                enabled: !oneNote.busy
                Kirigami.Action {
                    text: i18nc("@action:inmenu", "Notebook File…")
                    icon.source: Icons.get("document-open"); icon.color: "transparent"
                    onTriggered: oneNoteFileDialog.open()
                }
                Kirigami.Action {
                    text: i18nc("@action:inmenu", "Notebook Folder…")
                    icon.source: Icons.get("folder-open"); icon.color: "transparent"
                    onTriggered: oneNoteFolderDialog.open()
                }
            },
            Kirigami.Action {
                text: i18nc("@action:inmenu", "Open Closed Notebook…")
                icon.source: Icons.get("folder-notes"); icon.color: "transparent"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                visible: lib.closedList.length > 0
                onTriggered: closedDialog.open()
            },
            Kirigami.Action {
                text: i18nc("@action:inmenu", "Settings…")
                icon.source: Icons.get("configure"); icon.color: "transparent"
                shortcut: StandardKey.Preferences
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: root.pageStack.layers.push(Qt.createComponent("Dormer", "SettingsPage"), { app: root })
            },
            Kirigami.Action {
                // the whole library; each notebook's own folder is on its right-click menu
                text: i18nc("@action:button", "Open Library Folder")
                visible: Qt.platform.os !== "android"
                icon.source: Icons.get("folder-open"); icon.color: "transparent"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: Qt.openUrlExternally("file://" + lib.rootPath)
            },
            Kirigami.Action {
                // hide / show the whole ribbon (tab names too); last in the list so it sits right before the ⋮ menu.
                // Clicking the ribbon's open tab folds just its tools.
                text: canvas.ribbon.hidden ? i18nc("@action:button", "Show Ribbon") : i18nc("@action:button", "Hide Ribbon")
                icon.source: Icons.get(canvas.ribbon.hidden ? "arrow-down" : "arrow-up"); icon.color: "transparent"
                visible: canvas.ribbonOutside
                displayHint: Kirigami.DisplayHint.IconOnly | Kirigami.DisplayHint.KeepVisible
                tooltip: canvas.ribbon.hidden ? i18n("Show the ribbon (Ctrl+Shift+R)")
                                              : i18n("Hide the ribbon for more room (Ctrl+Shift+R). Clicking the open tab folds just the tools.")
                onTriggered: canvas.ribbon.hidden ? canvas.ribbon.showRibbon() : canvas.ribbon.hidden = true
            }
        ]

        // Full Page: OneNote's thin bar at the top of the window. Resting the pointer on it (or clicking it) brings
        // the title and the ribbon back over the page.
        Rectangle {
            id: revealStrip
            objectName: "revealStrip"
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: root.fullPage ? Math.round(Kirigami.Units.smallSpacing * 2.5) : 0
            visible: root.fullPage
            Kirigami.Theme.colorSet: Kirigami.Theme.Header
            Kirigami.Theme.inherit: false
            color: stripHover.hovered ? Qt.alpha(Kirigami.Theme.highlightColor, 0.35) : Kirigami.Theme.backgroundColor
            Behavior on color { ColorAnimation { duration: Kirigami.Units.shortDuration } }
            Kirigami.Separator { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } }
            // the "put your mouse here" grip
            Row {
                anchors.centerIn: parent
                spacing: 3
                Repeater {
                    model: 3
                    Rectangle {
                        width: 4; height: 4; radius: 2
                        color: stripHover.hovered ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                    }
                }
            }
            HoverHandler { id: stripHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.chromeRevealed = true }
            TapHandler {
                acceptedButtons: Qt.RightButton
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                onTapped: revealMenu.popup()
            }
            QQC2.Menu {
                id: revealMenu
                Repeater {
                    model: root.fullPageReveals
                    QQC2.MenuItem {
                        required property var modelData
                        text: modelData.label
                        checkable: true
                        checked: settings.fullPageReveal === modelData.key
                        onTriggered: { settings.fullPageReveal = modelData.key; checked = Qt.binding(() => settings.fullPageReveal === modelData.key) }
                    }
                }
            }
            QQC2.ToolTip.visible: stripHover.hovered && !root.chromeRevealed
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            QQC2.ToolTip.text: i18n("Show the ribbon (F11 leaves Full Page)")
        }
        Timer {
            id: chromeRevealTimer
            interval: 120
            running: root.fullPage && stripHover.hovered && !root.chromeRevealed
            onTriggered: root.chromeRevealed = true
        }
        Timer {
            id: chromeConcealTimer
            interval: 600
            running: root.fullPage && root.chromeRevealed && !stripHover.hovered && !chromeHover.hovered
            repeat: true
            onTriggered: if (!root.anyPopupOpen()) root.chromeRevealed = false
        }

        // Window chrome: in Full Page the header's title and buttons live here, over the page, with the ribbon.
        Item {
            id: chrome
            objectName: "fullPageChrome"
            anchors { left: parent.left; right: parent.right }
            z: 50
            height: focusHeader.height + ribbonHost.height
            y: !root.fullPage || root.chromeRevealed ? 0 : -height
            // (no visible binding: hidden children would report zero height; it is simply above the window)
            Behavior on y {
                enabled: root.fullPage
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }
            HoverHandler { id: chromeHover; enabled: root.fullPage }
            QQC2.ToolBar {
                id: focusHeader
                objectName: "fullPageHeader"
                anchors { left: parent.left; right: parent.right; top: parent.top }
                visible: root.fullPage
                height: visible ? implicitHeight : 0
                position: QQC2.ToolBar.Header
                Kirigami.Theme.colorSet: Kirigami.Theme.Header
                Kirigami.Theme.inherit: false
                contentItem: RowLayout {
                    spacing: Kirigami.Units.smallSpacing
                    Kirigami.Heading {
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.fillWidth: true
                        level: 1
                        elide: Text.ElideRight
                        text: mainPage.title
                    }
                    Kirigami.ActionToolBar {
                        Layout.fillWidth: true
                        alignment: Qt.AlignRight
                        actions: root.fullPage ? mainPage.actions : []
                    }
                }
            }
            // The ribbon (owned by the canvas) sits here, across the whole window, under the notebook › section title.
            Item {
                id: ribbonHost
                objectName: "ribbonHost"
                anchors { left: parent.left; right: parent.right; top: focusHeader.bottom }
                height: canvas.ribbonOutside && canvas.ribbon.visible ? canvas.ribbon.height : 0
            }
            // a soft edge where the chrome hangs over the page
            Rectangle {
                anchors { left: parent.left; right: parent.right; top: parent.bottom }
                visible: root.fullPage && !root.revealPushes
                height: Kirigami.Units.smallSpacing
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.18) }
                    GradientStop { position: 1; color: "transparent" }
                }
            }
        }
        Loader {
            id: layoutLoader
            // under the chrome; in Full Page under the strip, and pushed down while the chrome is out (push mode)
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; top: parent.top
                      topMargin: !root.fullPage ? chrome.height
                               : root.revealPushes ? Math.max(revealStrip.height, chrome.y + chrome.height)
                               : revealStrip.height }
            sourceComponent: root.compact ? (root.focusMode ? focusLayout : phoneLayout)
                           : !root.navShown ? focusLayout : root.layoutComponent(settings.layout)
            onLoaded: if (item.select) item.select(root.currentIndex())
        }

        // One canvas, re-parented into whichever layout is active.
        PageCanvas {
            id: canvas
            app: root
            ribbonHost: ribbonHost
            document: history.open && history.file.length > 0 ? previewDoc : pageDoc
            topComponent: history.open && settings.historyStyle === "timeline" ? historyTimelineComp : null
            sideComponent: history.open && settings.historyStyle === "panel" ? historyPanelComp
                         : root.tagsOpen ? tagsPanelComp : root.linksOpen ? linksPanelComp : null
            readOnlyText: history.file.length > 0
                ? i18n("Viewing the version from %1 (read-only). Restore it to bring it back.", history.label(history.timeOf(history.file)))
                : ""
            patterns: root.pagePatterns
            spacings: root.pageSpacings
            papers: root.pagePapers
            defaults: root.pageDefaults
            onMakeDefault: (bg) => root.setPageDefaults(bg)
            onSearchEverywhere: (term) => searchPopup.start(term)
            parent: layoutLoader.item ? layoutLoader.item.canvasSlot : null
            anchors.fill: parent
        }
    }

    Instantiator {
        model: root.layouts
        delegate: Kirigami.Action {
            required property var modelData
            text: modelData.label
            checkable: true
            checked: settings.layout === modelData.key && !root.focusMode
            QQC2.ActionGroup.group: layoutGroup
            onTriggered: { root.focusMode = false; settings.layout = modelData.key }
        }
        onObjectAdded: (index, object) => layoutMenu.children.push(object)
    }
    QQC2.ActionGroup { id: layoutGroup }

    // Commands that the ⋮ menu no longer lists (the ribbon, right-click menus and page lists have them). They keep
    // their shortcuts and still show up in the command palette (Ctrl+P).
    property list<QtObject> menuCommands: [
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Sync This Notebook Now")
        icon.source: Icons.get("document-sync"); icon.color: "transparent"
        shortcut: "Shift+F9"
        enabled: cloudSyncCtl.available && cloudSyncCtl.account !== "" && cloudSyncCtl.enabled
                 && cloudSyncCtl.state !== SyncController.Syncing
        onTriggered: cloudSyncCtl.syncNow()
    },
    Kirigami.Action {
        text: root.navShown ? i18nc("@action:button", "Hide Notebooks") : i18nc("@action:button", "Show Notebooks")
        icon.source: Icons.get("folder-notes"); icon.color: "transparent"
        shortcut: "Ctrl+Shift+F11"
        enabled: !root.compact
        onTriggered: root.toggleNav()
    },
    Kirigami.Action {
        text: root.focusMode ? i18nc("@action:button", "Leave Full Page View") : i18nc("@action:button", "Full Page View")
        icon.source: Icons.get(root.focusMode ? "view-restore" : "view-fullscreen"); icon.color: "transparent"
        shortcut: "F11"
        onTriggered: root.focusMode = !root.focusMode
    },
    Kirigami.Action {
        text: i18nc("@action:button", "New Page")
        icon.source: Icons.get("document-new"); icon.color: "transparent"
        shortcut: StandardKey.New
        onTriggered: root.newPage(false)
    },
    Kirigami.Action {
        text: i18nc("@action:button", "New Subpage")
        icon.source: Icons.get("format-indent-more"); icon.color: "transparent"
        shortcut: "Ctrl+Shift+N"
        enabled: lib.kindAt(root.currentIndex()) === Library.Page
        onTriggered: root.newPage(true)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "New Page from Template…")
        icon.source: Icons.get("document-new-from-template"); icon.color: "transparent"
        shortcut: "Ctrl+Alt+N"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        onTriggered: root.newPageFromTemplate(false)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Today's Daily Note")
        icon.source: Icons.get("view-calendar-day"); icon.color: "transparent"
        shortcut: "Ctrl+Shift+D"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        onTriggered: root.openDaily("")
    },
    Kirigami.Action {
        text: i18nc("@action:button", "New Section")
        icon.source: Icons.get("tab-new"); icon.color: "transparent"
        shortcut: "Ctrl+T"
        onTriggered: sectionDialog.open()
    },
    Kirigami.Action {
        text: i18nc("@action:button", "New Notebook")
        icon.source: Icons.get("folder-new"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        onTriggered: notebookDialog.open()
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Rename Page…")
        icon.source: Icons.get("edit-rename"); icon.color: "transparent"
        shortcut: "F2"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.askRename(pageDoc.path)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Tidy Notebook…")
        icon.source: Icons.get("edit-clear-all"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: root.currentNotebookPath.length > 0
        onTriggered: root.askTidy(root.currentNotebookPath)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Sort Pages…")
        icon.source: Icons.get("view-sort-ascending"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: root.currentSectionPath.length > 0
        onTriggered: root.showSortMenu(root.currentSectionPath, null)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Copy Link to Page")
        icon.source: Icons.get("insert-link"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.copyItemLink(pageDoc.path)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Delete Page")
        icon.source: Icons.get("edit-delete"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.askRemove(pageDoc.path)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Move Page Up")
        icon.source: Icons.get("go-up"); icon.color: "transparent"
        shortcut: "Alt+Shift+Up"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.movePage(pageDoc.path, -1)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Move Page Down")
        icon.source: Icons.get("go-down"); icon.color: "transparent"
        shortcut: "Alt+Shift+Down"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.movePage(pageDoc.path, +1)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Make Subpage")
        icon.source: Icons.get("format-indent-more"); icon.color: "transparent"
        shortcut: "Ctrl+Alt+]"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.setPageLevel(pageDoc.path, +1)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Promote Subpage")
        icon.source: Icons.get("format-indent-less"); icon.color: "transparent"
        shortcut: "Ctrl+Alt+["
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: root.setPageLevel(pageDoc.path, -1)
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Page History…")
        icon.source: Icons.get("view-history"); icon.color: "transparent"
        shortcut: "Ctrl+Shift+H"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: history.open ? history.close() : history.show()
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Move Page to Section…")
        icon.source: Icons.get("go-jump"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        enabled: pageDoc.loaded
        onTriggered: { moveDialog.path = pageDoc.path; moveDialog.open() }
    },
    Kirigami.Action {
        text: i18nc("@action:inmenu", "Trash…")
        icon.source: Icons.get("user-trash"); icon.color: "transparent"
        displayHint: Kirigami.DisplayHint.AlwaysHide
        onTriggered: trashDialog.open()
    }
    ]

    // ---- layout presets ----
    Component {
        id: treeLayout
        QQC2.SplitView {
            property alias canvasSlot: slot
            function select(index) { sidebar.select(index) }
            Sidebar {
                id: sidebar
                library: lib
                QQC2.SplitView.preferredWidth: settings.sidebarWidth
                QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 10
                onWidthChanged: if (width > 0) settings.sidebarWidth = width
                onActivated: (index) => root.open(index)
                onContextRequested: (path) => root.showNodeMenu(path)
                Component.onCompleted: expandAll()
            }
            Item { id: slot; QQC2.SplitView.fillWidth: true }
        }
    }

    Component {
        id: tabsLayout
        // Notebooks | Pages | section tabs over the page. Notebooks fold into a thin strip.
        QQC2.SplitView {
            property alias canvasSlot: slot
            CollapsedRail {
                showText: settings.railNames
                visible: settings.tabsNotebooksCollapsed
                text: lib.nameAt(lib.indexForPath(root.currentNotebookPath))
                toolTip: i18n("Show notebooks")
                QQC2.SplitView.minimumWidth: implicitWidth
                QQC2.SplitView.maximumWidth: implicitWidth
                onExpandRequested: settings.tabsNotebooksCollapsed = false
            }
            NavList {
                visible: !settings.tabsNotebooksCollapsed
                library: lib
                dnd: dragCtl
                acceptSections: true // drop a section tab here to move it to that notebook
                dragKind: "notebook"
                reorderable: true
                onDropped: (path, beforePath) => root.moveNotebook(path, beforePath)
                heading: i18n("Notebooks")
                collapseText: i18n("Hide notebooks")
                currentPath: root.currentNotebookPath
                addText: i18n("Notebook")
                QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 10
                QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 6
                onActivated: (path) => root.open(lib.indexForPath(path))
                onContextRequested: (path) => root.showNodeMenu(path)
                onAddRequested: notebookDialog.open()
                onCollapseRequested: settings.tabsNotebooksCollapsed = true
            }
            NavList {
                library: lib
                dnd: dragCtl
                heading: i18n("Pages")
                parentPath: root.currentSectionPath
                flatten: true
                collapsedIds: root.collapsedPageIds
                onFoldToggled: (id) => root.toggleFold(id)
                reorderable: true
                onDropped: (path, beforePath) => root.dropPage(path, beforePath)
                currentPath: pageDoc.path
                addText: i18n("Add page")
                QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 12
                QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 7
                onActivated: (path) => root.open(lib.indexForPath(path))
                onContextRequested: (path) => root.showNodeMenu(path)
                onAddRequested: root.newPage(false)
                sortable: root.currentSectionPath.length > 0
                sortLabel: root.currentSortLabel
                onSortRequested: (button) => root.showSortMenu(root.currentSectionPath, button)
            }
            ColumnLayout {
                spacing: 0
                QQC2.SplitView.fillWidth: true
                SectionTabs {
                    Layout.fillWidth: true
                    library: lib
                    notebookPath: root.currentNotebookPath
                    currentPath: root.currentSectionPath
                    onActivated: (path) => root.open(lib.indexForPath(path))
                    onContextRequested: (path) => root.showNodeMenu(path)
                    onAddRequested: sectionDialog.open()
                    dnd: dragCtl
                    onMovedNear: (path, refPath, where) => root.moveContainer(path, refPath, where)
                }
                Item { id: slot; Layout.fillWidth: true; Layout.fillHeight: true }
            }
        }
    }

    Component {
        id: panesLayout
        // Two panes: notebooks with their sections folding out underneath | pages of the section | page.
        // Each pane folds into a thin strip with its own button.
        QQC2.SplitView {
            property alias canvasSlot: slot
            CollapsedRail {
                showText: settings.railNames
                objectName: "notebooksRail"
                visible: settings.panesNotebooksCollapsed
                text: {
                    const n = lib.nameAt(lib.indexForPath(root.currentNotebookPath))
                    const s = lib.nameAt(lib.indexForPath(root.currentSectionPath))
                    return s.length > 0 ? n + "  ›  " + s : n
                }
                toolTip: i18n("Show notebooks")
                QQC2.SplitView.minimumWidth: implicitWidth
                QQC2.SplitView.maximumWidth: implicitWidth
                onExpandRequested: settings.panesNotebooksCollapsed = false
            }
            NotebookTree {
                visible: !settings.panesNotebooksCollapsed
                library: lib
                dnd: dragCtl
                currentNotebookPath: root.currentNotebookPath
                currentSectionPath: root.currentSectionPath
                expandedJson: settings.panesExpanded
                onExpandedJsonChanged: settings.panesExpanded = expandedJson
                collapseText: i18n("Hide notebooks")
                QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 11
                QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 7
                onSectionActivated: (path) => root.open(lib.indexForPath(path))
                onContextRequested: (path) => root.showNodeMenu(path)
                onAddNotebookRequested: notebookDialog.open()
                onAddSectionRequested: (where) => { sectionDialog.notebookPath = where; sectionDialog.open() }
                onAddGroupRequested: (where) => { sectionDialog.notebookPath = where; sectionDialog.makeGroup = true; sectionDialog.open() }
                onCollapseRequested: settings.panesNotebooksCollapsed = true
            }
            CollapsedRail {
                showText: settings.railNames
                objectName: "pagesRail"
                visible: settings.panesListsCollapsed
                text: pageDoc.title
                toolTip: i18n("Show pages")
                QQC2.SplitView.minimumWidth: implicitWidth
                QQC2.SplitView.maximumWidth: implicitWidth
                onExpandRequested: settings.panesListsCollapsed = false
            }
            NavList {
                visible: !settings.panesListsCollapsed
                library: lib
                dnd: dragCtl
                heading: lib.nameAt(lib.indexForPath(root.currentSectionPath)) || i18n("Pages")
                collapseText: i18n("Hide pages")
                parentPath: root.currentSectionPath
                flatten: true
                collapsedIds: root.collapsedPageIds
                onFoldToggled: (id) => root.toggleFold(id)
                reorderable: true
                onDropped: (path, beforePath) => root.dropPage(path, beforePath)
                currentPath: pageDoc.path
                addText: i18n("Page")
                QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 11
                QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 6
                onActivated: (path) => root.open(lib.indexForPath(path))
                onContextRequested: (path) => root.showNodeMenu(path)
                onAddRequested: root.newPage(false)
                onCollapseRequested: settings.panesListsCollapsed = true
                sortable: root.currentSectionPath.length > 0
                sortLabel: root.currentSortLabel
                onSortRequested: (button) => root.showSortMenu(root.currentSectionPath, button)
            }
            Item { id: slot; QQC2.SplitView.fillWidth: true }
        }
    }

    Component {
        id: phoneLayout
        // Phones and narrow windows: one pane at a time. Notebooks with their sections › the section's pages ›
        // the page. root.mobileLevel picks the pane; the header's back arrow and Android's Back key go up.
        // Touch scrolls the lists (drag-reordering is mouse/pen only); long-press opens the item menu.
        StackLayout {
            property alias canvasSlot: slot
            currentIndex: root.mobileLevel
            NotebookTree {
                library: lib
                dnd: dragCtl
                showHeading: false
                currentNotebookPath: root.currentNotebookPath
                currentSectionPath: root.currentSectionPath
                expandedJson: settings.panesExpanded
                onExpandedJsonChanged: settings.panesExpanded = expandedJson
                onSectionActivated: (path) => { root.open(lib.indexForPath(path)); root.mobileLevel = 1 }
                onContextRequested: (path) => root.showNodeMenu(path)
                onAddNotebookRequested: notebookDialog.open()
                onAddSectionRequested: (where) => { sectionDialog.notebookPath = where; sectionDialog.open() }
                onAddGroupRequested: (where) => { sectionDialog.notebookPath = where; sectionDialog.makeGroup = true; sectionDialog.open() }
            }
            NavList {
                library: lib
                dnd: dragCtl
                heading: i18n("Pages")
                parentPath: root.currentSectionPath
                flatten: true
                collapsedIds: root.collapsedPageIds
                onFoldToggled: (id) => root.toggleFold(id)
                reorderable: true
                onDropped: (path, beforePath) => root.dropPage(path, beforePath)
                currentPath: pageDoc.path
                addText: i18n("Page")
                onActivated: (path) => { root.open(lib.indexForPath(path)); root.mobileLevel = 2 }
                onContextRequested: (path) => root.showNodeMenu(path)
                onAddRequested: { root.newPage(false); root.mobileLevel = 2 }
                sortable: root.currentSectionPath.length > 0
                sortLabel: root.currentSortLabel
                onSortRequested: (button) => root.showSortMenu(root.currentSectionPath, button)
            }
            Item { id: slot }
        }
    }

    // ---- smoke test (DORMER_SMOKE_OPEN_ALL=1): visit every page, also with the find bar on, then quit ----
    Timer {
        id: smoke
        property var pages: []
        property int at: 0
        interval: 250
        repeat: true
        function collect(parent) {
            for (let r = 0; r < lib.rowCount(parent); ++r) {
                const idx = lib.index(r, 0, parent)
                if (lib.kindAt(idx) === Library.Page)
                    pages.push(lib.pathAt(idx))
                collect(idx)
            }
        }
        onTriggered: {
            if (at >= pages.length * 2) {
                stop()
                console.warn("SMOKE done", pages.length, "pages")
                Qt.quit()
                return
            }
            if (at === pages.length)
                canvas.showFind("a") // second round with highlighters attached
            root.open(lib.indexForPath(pages[at % pages.length]))
            ++at
        }
    }

    Component.onCompleted: {
        disableKirigamiBackShortcuts()
        if (settings.alwaysOnTop)
            Qt.callLater(() => root.setAlwaysOnTop(true))
        if (Qt.application.arguments.indexOf("--import") >= 0) {
            const a = Qt.application.arguments
            Qt.callLater(() => root.importOneNoteFrom(a[a.indexOf("--import") + 1]))
        }
        if (typeof smokeOpenAll !== "undefined" && smokeOpenAll) {
            Qt.callLater(() => { smoke.collect(lib.index(-1, -1)); smoke.start() })
        }
        if (!lib.environmentOverride && settings.libraryPath.length > 0)
            lib.rootPath = settings.libraryPath
        lib.ensureStarterContent()
        let idx = lib.indexForPath(settings.lastPath)
        if (!idx.valid)
            idx = lib.firstPage(lib.firstIndex())
        open(idx)
    }
}