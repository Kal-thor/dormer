// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick
import QtCore

QtObject {
    readonly property Settings prefs: Settings {
        category: "Appearance"
        property string family: "chisel"
    }
    readonly property SystemPalette colors: SystemPalette {}
    readonly property var families: ["chisel", "ink", "block"]
    readonly property int index: Math.max(0, families.indexOf(prefs.family))
    readonly property string mode: colors.window.hslLightness < 0.5 ? "dark" : "light"
    readonly property string base: "qrc:/ui-icons/" + families[index] + "/" + mode + "/"

    function get(name) {
        if (!name) return ""
        // Commands can hold URLs collected from buttons before a theme change.
        const file = String(name).split("/").pop()
        return base + (file.endsWith(".svg") ? file : file + ".svg")
    }
}
