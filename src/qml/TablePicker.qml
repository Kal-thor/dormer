// SPDX-License-Identifier: GPL-3.0-or-later
// Table size picker: hover the grid to choose rows × columns, or pick a preset.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Popup {
    id: picker
    signal picked(int rows, int columns)
    // Menu-like API: open below `item`, kept inside the window.
    function popup(item, px, py) {
        const p = item.mapToItem(parent, px, py)
        x = Math.max(0, Math.min(p.x, parent.width - implicitWidth - Kirigami.Units.smallSpacing))
        y = p.y
        open()
    }
    padding: Kirigami.Units.smallSpacing
    modal: false
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    readonly property int maxRows: 8
    readonly property int maxColumns: 8
    property int hoverRows: 0
    property int hoverColumns: 0
    // Quick presets; add one by adding an entry.
    readonly property var presets: [
        { rows: 2, columns: 2, label: i18nc("table preset", "2 × 2") },
        { rows: 3, columns: 3, label: i18nc("table preset", "3 × 3") },
        { rows: 4, columns: 2, label: i18nc("table preset", "Two-column list (4 rows)") },
        { rows: 5, columns: 4, label: i18nc("table preset", "5 × 4 with header row") }
    ]
    onAboutToShow: { hoverRows = 0; hoverColumns = 0 }
    background: Kirigami.ShadowedRectangle {
        color: Kirigami.Theme.backgroundColor
        radius: Kirigami.Units.cornerRadius
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
        shadow.size: Kirigami.Units.gridUnit
        shadow.color: Qt.rgba(0, 0, 0, 0.3)
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            Layout.margins: Kirigami.Units.smallSpacing
            text: picker.hoverRows > 0
                ? i18nc("rows × columns", "%1 × %2 table", picker.hoverRows, picker.hoverColumns)
                : i18n("Insert table")
            font.bold: true
        }
        Grid {
            id: cells
            objectName: "tablePickerGrid"
            Layout.margins: Kirigami.Units.smallSpacing
            columns: picker.maxColumns
            spacing: 3
            Repeater {
                model: picker.maxRows * picker.maxColumns
                delegate: Rectangle {
                    required property int index
                    readonly property int r: Math.floor(index / picker.maxColumns) + 1
                    readonly property int c: index % picker.maxColumns + 1
                    readonly property bool lit: r <= picker.hoverRows && c <= picker.hoverColumns
                    width: Kirigami.Units.gridUnit
                    height: Kirigami.Units.gridUnit * 0.8
                    radius: 2
                    color: lit ? Qt.alpha(Kirigami.Theme.highlightColor, 0.5) : "transparent"
                    border.color: lit ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.35)
                    HoverHandler {
                        onHoveredChanged: if (hovered) { picker.hoverRows = parent.r; picker.hoverColumns = parent.c }
                    }
                    TapHandler {
                        onTapped: {
                            picker.picked(parent.r, parent.c)
                            picker.close()
                        }
                    }
                }
            }
        }
        Kirigami.Separator { Layout.fillWidth: true }
        Repeater {
            model: picker.presets
            delegate: QQC2.ItemDelegate {
                required property var modelData
                Layout.fillWidth: true
                text: modelData.label
                icon.source: Icons.get("insert-table"); icon.color: "transparent"
                onClicked: {
                    picker.picked(modelData.rows, modelData.columns)
                    picker.close()
                }
            }
        }
    }
}