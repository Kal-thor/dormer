// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick
import QtCore

QtObject {
    readonly property Settings prefs: Settings {
        category: "Appearance"
        property string family: "chisel"
        property string accentMode: "system"
        property string customAccent: "#de8642"
    }
    readonly property SystemPalette colors: SystemPalette {}
    readonly property var families: ["chisel", "ink", "block", "onenote"]
    readonly property bool oneNote: families[index] === "onenote"
    readonly property bool canTint: !oneNote && families[index] !== "ink"
    readonly property int index: Math.max(0, families.indexOf(prefs.family))
    readonly property string mode: colors.window.hslLightness < 0.5 ? "dark" : "light"
    readonly property var accents: [
        { key: "system", label: qsTr("System accent"), value: colors.highlight },
        { key: "teal", label: qsTr("Original teal"), value: mode === "dark" ? "#7ed9cf" : "#00766f" },
        { key: "gold", label: qsTr("Gold"), value: mode === "dark" ? "#f4bd53" : "#976000" },
        { key: "blue", label: qsTr("Blue"), value: mode === "dark" ? "#70bfff" : "#1565bc" },
        { key: "violet", label: qsTr("Violet"), value: mode === "dark" ? "#baa0ff" : "#7146b5" },
        { key: "mono", label: qsTr("Monochrome"), value: mode === "dark" ? "#e5ebf2" : "#273347" },
        { key: "custom", label: qsTr("Custom"), value: prefs.customAccent }
    ]
    readonly property int accentIndex: Math.max(0, accents.findIndex(a => a.key === prefs.accentMode))
    readonly property color accent: oneNote ? (mode === "dark" ? "#ffda35" : "#d89a00") : accents[accentIndex].value
    readonly property string base: accent.toString().slice(-6) + "/"
                                   + families[index] + "/" + mode + "/"

    // Ink shares Chisel’s geometry but needs the two-paint file for a cover tint.
    function cover(name, tint, enabled) {
        if (!enabled || name !== "folder-notes" || !/^#[a-f0-9]{6}$/i.test(tint)) return ""
        return dormerIcons.url(tint.slice(1) + (oneNote ? "/onenote/" : "/chisel/") + mode + "/folder-notes.svg").toString()
    }

    function get(name) {
        if (!name) return ""
        // Commands can hold URLs collected from buttons before a theme change.
        const file = String(name).split("/").pop()
        return dormerIcons.url(base + (file.endsWith(".svg") ? file : file + ".svg")).toString()
    }
}
