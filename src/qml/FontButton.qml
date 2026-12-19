// SPDX-License-Identifier: GPL-3.0-or-later
// Ribbon font box, like OneNote's: shows the font at the caret (blank when the selection mixes fonts). Type a name
// (it completes as you type) and press Enter, or open the list: the default font, recently used fonts, then every
// installed font, each drawn in itself. Picking the default font stores nothing, so the text follows the app's font.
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

    tip: i18n("Font")
    iconSource: Icons.get("preferences-desktop-font")
    value: family
    // the name is drawn in its own font (OneNote-like); while typing, in the font it completes to, if installed
    fieldFamily: typing ? (installed.indexOf(typedFont) >= 0 ? typedFont : "") : family
    property string typedFont: ""
    onTypingChanged: typedFont = ""
    implicitWidth: Kirigami.Units.gridUnit * 10
    Layout.preferredWidth: implicitWidth
    Layout.rightMargin: Kirigami.Units.smallSpacing
    popupWidth: Kirigami.Units.gridUnit * 16
    popupRows: 18
    showSections: true

    Settings {
        id: prefs
        category: "TextStyle"
        property var recentFonts: []
    }
    readonly property var installed: Qt.fontFamilies()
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
        rows.clear()
        rows.append({ label: defaultFamily, family: defaultFamily, section: i18n("Default Font") })
        for (const f of prefs.recentFonts)
            rows.append({ label: f, family: f, section: i18n("Recently Used Fonts") })
        searchFrom = rows.count
        for (const f of installed)
            rows.append({ label: f, family: f, section: i18n("All Fonts") })
    }
    currentRow: function() {
        if (!family)
            return -1
        for (let i = searchFrom; i < rows.count; ++i)
            if (rows.get(i).family === family)
                return i
        return family === defaultFamily ? 0 : -1
    }
    complete: function(t) {
        const l = t.toLowerCase()
        return [defaultFamily].concat(prefs.recentFonts, installed).find(f => f.toLowerCase().startsWith(l)) || ""
    }
    onEdited: (t) => typedFont = canonical(t)
    onEntered: (t) => choose(canonical(t))
    onChosen: (row) => choose(rows.get(row).family)
}
