// SPDX-License-Identifier: GPL-3.0-or-later
// Ribbon font size box, like OneNote's: shows the size in use at the caret, headings included (blank when the
// selection mixes sizes). Type any size from 1 to 400 pt (halves allowed) and press Enter, or pick one from the list.
// Ctrl+Shift+> / Ctrl+Shift+< in a text box step through the same list (TextFormatter.stepFontSize).
import QtQuick
import Dormer
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RibbonCombo {
    id: sizeButton
    property real size: 0               // points in use at the caret / over the selection; 0 = several
    signal picked(real size)

    readonly property var sizes: TextFormatter.fontSizes()
    function label(s) { return String(Math.round(s * 10) / 10) }

    tip: i18n("Font Size")
    tipText: i18n("Font Size (Ctrl+Shift+> bigger, Ctrl+Shift+< smaller)")
    iconSource: Icons.get("preferences-desktop-font")
    value: size > 0 ? label(size) : ""
    implicitWidth: Kirigami.Units.gridUnit * 4
    Layout.preferredWidth: implicitWidth
    popupWidth: Math.max(width, Kirigami.Units.gridUnit * 4)
    popupRows: 12

    model: ListModel { id: rows }
    Component.onCompleted: {
        for (const s of sizes)
            rows.append({ label: label(s), family: "", section: "", sample: "", sampleFamily: "", starred: false })
    }
    currentRow: function() {
        for (let i = 0; i < sizes.length; ++i)
            if (Math.abs(sizes[i] - size) < 0.05)
                return i
        return -1
    }
    onEntered: (t) => {
        const v = Number(t.replace(",", ".").replace(/\s*pt$/i, ""))
        if (!isFinite(v) || v < 1 || v > 400) {
            contentItem.text = value // not a size: keep what was there
            done()
            return
        }
        picked(Math.round(v * 2) / 2)
    }
    onChosen: (row) => picked(sizes[row])
}
