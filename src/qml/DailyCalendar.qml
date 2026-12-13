// SPDX-License-Identifier: GPL-3.0-or-later
// A month calendar for daily notes: days with a note are marked; clicking a day opens (or makes) its note.
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Popup {
    id: cal
    // dates (yyyy-MM-dd) that have a note, and the one being shown
    property var dates: []
    property string current: ""
    property int month: new Date().getMonth()
    property int year: new Date().getFullYear()
    signal picked(string iso)

    padding: Kirigami.Units.largeSpacing
    // stay inside the window (moves left/up when opened near an edge)
    margins: Kirigami.Units.smallSpacing
    focus: true

    function iso(d) {
        return d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0") + "-" + String(d.getDate()).padStart(2, "0")
    }
    function show(isoDate) {
        const d = isoDate ? new Date(isoDate + "T12:00:00") : new Date()
        month = d.getMonth()
        year = d.getFullYear()
        open()
    }
    function step(n) {
        let m = month + n, y = year
        while (m < 0) { m += 12; --y }
        while (m > 11) { m -= 12; ++y }
        month = m
        year = y
    }
    readonly property var dateSet: {
        const s = {}
        for (const d of dates)
            s[d] = true
        return s
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        RowLayout {
            Layout.fillWidth: true
            QQC2.ToolButton {
                icon.source: Icons.get("go-previous"); icon.color: "transparent"
                onClicked: cal.step(-1)
                QQC2.ToolTip.text: i18n("Previous month")
                QQC2.ToolTip.visible: hovered
            }
            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                font.bold: true
                text: Qt.locale().standaloneMonthName(cal.month) + " " + cal.year
            }
            QQC2.ToolButton {
                icon.source: Icons.get("go-next"); icon.color: "transparent"
                onClicked: cal.step(1)
                QQC2.ToolTip.text: i18n("Next month")
                QQC2.ToolTip.visible: hovered
            }
        }
        QQC2.DayOfWeekRow {
            Layout.fillWidth: true
            locale: Qt.locale()
            delegate: QQC2.Label {
                required property string shortName
                text: shortName
                horizontalAlignment: Text.AlignHCenter
                opacity: 0.6
                font: Kirigami.Theme.smallFont
            }
        }
        QQC2.MonthGrid {
            id: grid
            objectName: "dailyCalendarGrid"
            Layout.fillWidth: true
            month: cal.month
            year: cal.year
            locale: Qt.locale()
            delegate: Rectangle {
                id: day
                required property var model
                // the year/month/day roles, not model.date: a JS Date at UTC midnight is the day before west of UTC
                readonly property string iso: model.year + "-" + String(model.month + 1).padStart(2, "0") + "-" + String(model.day).padStart(2, "0")
                readonly property bool has: cal.dateSet[iso] === true
                implicitWidth: Kirigami.Units.gridUnit * 2
                implicitHeight: Kirigami.Units.gridUnit * 2
                radius: Kirigami.Units.cornerRadius
                color: iso === cal.current ? Kirigami.Theme.highlightColor
                     : dayHover.hovered ? Qt.alpha(Kirigami.Theme.highlightColor, 0.25) : "transparent"
                border.width: model.today ? 1 : 0
                border.color: Kirigami.Theme.highlightColor
                opacity: model.month === cal.month ? 1 : 0.4
                HoverHandler { id: dayHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { cal.close(); cal.picked(day.iso) } }
                QQC2.Label {
                    anchors.centerIn: parent
                    text: day.model.day
                    font.bold: day.has
                    color: day.iso === cal.current ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                }
                Rectangle {
                    visible: day.has
                    width: 4; height: 4; radius: 2
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 3
                    color: day.iso === cal.current ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.highlightColor
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            QQC2.Label {
                Layout.fillWidth: true
                text: i18np("%1 note", "%1 notes", cal.dates.length)
                opacity: 0.6
                font: Kirigami.Theme.smallFont
            }
            QQC2.Button {
                text: i18n("Today")
                onClicked: { cal.close(); cal.picked(cal.iso(new Date())) }
            }
        }
    }
}