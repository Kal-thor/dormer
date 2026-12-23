// SPDX-License-Identifier: GPL-3.0-or-later
// Ribbon font box, like OneNote's: shows the font at the caret (blank when the selection mixes fonts). Type a name
// (it completes as you type) and press Enter, or open the list: the default font, recently used fonts, all fonts
// (each name drawn in itself), then fonts for other languages and symbols, named in the UI font with a sample in their
// own script beside them (FontCatalog), since their names would otherwise all look alike. Picking the default font
// stores nothing, so the text follows the app's font.
import QtQuick
import Dormer
import QtQuick.Layouts
import QtCore
import org.kde.kirigami as Kirigami

RibbonCombo {
    id: fontButton
    property string family: ""          // in use at the caret / over the selection; "" = several
    property string defaultFamily: Kirigami.Theme.defaultFont.family
    signal picked(string family)        // "" = the default font
    property bool showOther: true       // list fonts for other languages and symbols (Settings ▸ Text)

    tip: i18n("Font")
    iconSource: Icons.get("preferences-desktop-font")
    value: family
    // the name is drawn in its own font (OneNote-like) when that font has Latin letters; while typing, in the font
    // it completes to
    readonly property string shownFont: typing ? typedFont : family
    fieldFamily: drawable(shownFont) ? shownFont : ""
    property string typedFont: ""
    onTypingChanged: typedFont = ""
    implicitWidth: Kirigami.Units.gridUnit * 10
    Layout.preferredWidth: implicitWidth
    Layout.rightMargin: Kirigami.Units.smallSpacing
    popupWidth: Kirigami.Units.gridUnit * 18
    popupRows: 18
    showSections: true

    Settings {
        id: prefs
        category: "TextStyle"
        property var recentFonts: []
    }
    readonly property var installed: Qt.fontFamilies()
    // family -> { group, ownLatin, sample }, filled the first time the list opens or a name is typed
    property var catalog: ({})
    function loadCatalog() {
        if (Object.keys(catalog).length > 0)
            return
        let c = {}
        for (const f of FontCatalog.fonts())
            c[f.family] = f
        catalog = c
    }
    function drawable(f) {
        if (!f || installed.indexOf(f) < 0)
            return false
        const c = catalog[f]
        return c === undefined || c.ownLatin
    }
    function row(f, section) {
        const c = catalog[f]
        const own = c === undefined || c.ownLatin
        return { label: f, family: own ? f : "", section: section, sample: c ? c.sample : "", sampleFamily: f }
    }
    function remember(f) {
        if (!f || f === defaultFamily)
            return
        prefs.recentFonts = [f].concat(prefs.recentFonts.filter(x => x !== f)).slice(0, 6)
    }
    function choose(f) {
        remember(f)
        picked(f === defaultFamily ? "" : f)
    }
    // a typed name in the installed spelling, if there is one (OneNote also takes fonts that aren't installed)
    function canonical(t) {
        const l = t.toLowerCase()
        return installed.find(f => f.toLowerCase() === l) || t
    }

    model: ListModel { id: rows }
    beforeOpen: function() {
        loadCatalog()
        rows.clear()
        rows.append(row(defaultFamily, i18n("Default Font")))
        for (const f of prefs.recentFonts)
            rows.append(row(f, i18n("Recently Used Fonts")))
        searchFrom = rows.count
        const all = FontCatalog.fonts()
        for (const f of all)
            if (f.group === "main")
                rows.append(row(f.family, i18n("All Fonts")))
        if (showOther)
            for (const f of all)
                if (f.group !== "main")
                    rows.append(row(f.family, i18n("Other Languages and Symbols")))
    }
    currentRow: function() {
        if (!family)
            return -1
        for (let i = searchFrom; i < rows.count; ++i)
            if (rows.get(i).label === family)
                return i
        return family === defaultFamily ? 0 : -1
    }
    // completes over the fonts the list shows (a hidden font is still taken when its whole name is typed)
    complete: function(t) {
        const l = t.toLowerCase()
        loadCatalog()
        const listed = installed.filter(f => showOther || !catalog[f] || catalog[f].group === "main")
        return [defaultFamily].concat(prefs.recentFonts, listed).find(f => f.toLowerCase().startsWith(l)) || ""
    }
    onEdited: (t) => { loadCatalog(); typedFont = canonical(t) }
    onEntered: (t) => choose(canonical(t))
    onChosen: (r) => choose(rows.get(r).label)
}
