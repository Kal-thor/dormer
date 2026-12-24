// SPDX-License-Identifier: GPL-3.0-or-later
// OneNote-style ribbon combo box (the font and font size boxes): an editable field showing the value at the caret,
// plus an arrow that drops down a list. The arrow and the list never take focus, so the text box keeps its
// selection. Clicking into the field does take it: type (with inline completion through `complete`), Up/Down walk the
// list, Enter or Tab applies (`entered`), Esc goes back to the text (`done`).
import QtQuick
import Dormer
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Control {
    id: combo
    property string value: ""            // shown while the field isn't being typed in
    property bool active: true
    property alias model: list.model     // ListModel of { label, family, section, sample, sampleFamily, starred }
    property bool showSections: false
    property real popupWidth: width
    property int popupRows: 14
    property int searchFrom: 0           // typing scrolls the list to the first match at or after this row
    property var complete: null          // function(typed) -> completed text, or ""
    property var currentRow: null        // function() -> row to highlight when the list opens
    property var beforeOpen: null        // function(): refill the model
    property string tip: ""              // the command palette's name for it
    property string tipText: tip
    property url iconSource: ""
    signal entered(string text)          // typed, then Enter / Tab
    signal chosen(int row)               // clicked in the list
    signal done()                        // nothing to apply: back to the text box
    signal edited(string text)           // the field's text changed while typing (after completion)
    property bool starrable: false       // rows get a star (role `starred`) that emits starToggled, without picking
    signal starToggled(int row)
    // add / take away a row above the ones in view without the list jumping (the list stays open)
    function insertRow(row, data) {
        const top = list.indexAt(0, list.contentY + 1)
        list.model.insert(row, data)
        if (list.currentIndex >= row)
            list.currentIndex += 1
        if (popup.visible && top >= 0 && row <= top)
            list.contentY += Kirigami.Units.gridUnit * 1.6
    }
    function removeRow(row) {
        const top = list.indexAt(0, list.contentY + 1)
        list.model.remove(row)
        if (list.currentIndex > row)
            list.currentIndex -= 1
        else if (list.currentIndex === row)
            list.currentIndex = -1
        if (popup.visible && row < top)
            list.contentY -= Kirigami.Units.gridUnit * 1.6
    }

    // the command palette lists ribbon buttons (checkable + clicked + icon); running this one opens the list
    readonly property bool checkable: false
    readonly property string text: ""
    readonly property QtObject icon: QtObject { property url source: combo.iconSource }
    signal clicked()
    onClicked: {
        armed = true
        field.forceActiveFocus()
        openList()
    }

    readonly property bool typing: field.activeFocus
    // set on the press that moves the focus into the field: the text box loses it first, and `active` (= the text
    // box has the focus) going false before field.activeFocus reports true would disable the field mid-click
    property bool armed: false
    enabled: active || armed || typing || popup.visible
    padding: 0
    // a fixed height that fits the ribbon row; the desktop TextField's own padding would clip the text there
    implicitHeight: Math.round(Kirigami.Units.gridUnit * 1.7)
    Layout.preferredHeight: implicitHeight
    property string fieldFamily: ""      // the field's text is drawn in this font ("" = the theme's)
    Layout.alignment: Qt.AlignVCenter
    hoverEnabled: true
    QQC2.ToolTip.text: tipText
    QQC2.ToolTip.visible: hovered && !popup.visible && !typing
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

    readonly property bool listOpen: popup.visible
    function closeList() { popup.close() }
    function openList() {
        if (beforeOpen)
            beforeOpen()
        list.currentIndex = currentRow ? currentRow() : -1
        popup.open()
        if (list.currentIndex >= 0)
            list.positionViewAtIndex(list.currentIndex, ListView.Center)
    }
    function pick(row) {
        popup.close()
        chosen(row)
    }
    function typedPart() {
        return field.selectionEnd === field.text.length && field.selectionStart < field.selectionEnd
            ? field.text.substring(0, field.selectionStart) : field.text
    }
    function follow() {
        if (!popup.visible)
            return
        const t = typedPart().trim().toLowerCase()
        if (!t)
            return
        for (let i = searchFrom; i < list.count; ++i) {
            if (list.model.get(i).label.toLowerCase().startsWith(t)) {
                list.currentIndex = i
                list.positionViewAtIndex(i, ListView.Beginning)
                return
            }
        }
    }
    function walk(by) {
        if (!popup.visible) {
            openList()
            return
        }
        if (list.count === 0)
            return
        list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex < 0 ? 0 : list.currentIndex + by))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
        field.text = list.model.get(list.currentIndex).label
        field.selectAll()
        edited(field.text)
    }

    contentItem: QQC2.TextField {
        id: field
        leftPadding: Kirigami.Units.smallSpacing * 2
        rightPadding: arrow.width + Kirigami.Units.smallSpacing
        topPadding: 0
        bottomPadding: 0
        verticalAlignment: TextInput.AlignVCenter
        // a box with a visible edge in every style and on every background (Fusion's field is borderless on cards)
        background: Rectangle {
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            radius: Kirigami.Units.cornerRadius / 2
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: field.activeFocus || popup.visible ? Kirigami.Theme.highlightColor
                        : combo.hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.45) : Qt.alpha(Kirigami.Theme.textColor, 0.22)
        }
        font.family: combo.fieldFamily || Kirigami.Theme.defaultFont.family
        font.pointSize: Kirigami.Theme.defaultFont.pointSize
        selectByMouse: true
        property bool noComplete: false
        Accessible.name: combo.tip
        onPressed: combo.armed = true
        // a long name shows from its start, not its end
        onTextChanged: if (!activeFocus) cursorPosition = 0
        onActiveFocusChanged: {
            if (activeFocus)
                Qt.callLater(field.selectAll)
            else
                combo.armed = false
        }
        Keys.onPressed: (event) => {
            noComplete = event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete
            const plain = !(event.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))
            if ((event.key === Qt.Key_Down || event.key === Qt.Key_Up) && (plain || event.modifiers & Qt.AltModifier)) {
                if (event.modifiers & Qt.AltModifier)
                    popup.visible ? popup.close() : combo.openList()
                else
                    combo.walk(event.key === Qt.Key_Down ? 1 : -1)
                event.accepted = true
            } else if ((event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp) && popup.visible) {
                combo.walk((event.key === Qt.Key_PageDown ? 1 : -1) * (combo.popupRows - 1))
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) {
                const t = field.text.trim()
                popup.close()
                if (t.length > 0)
                    combo.entered(t)
                else
                    combo.done()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape) {
                if (popup.visible) {
                    popup.close()
                } else {
                    field.text = combo.value
                    combo.done()
                }
                event.accepted = true
            }
        }
        onTextEdited: {
            const t = text
            if (!noComplete && combo.complete && cursorPosition === t.length && t.length > 0) {
                const full = combo.complete(t)
                if (full && full.length > t.length && full.toLowerCase().startsWith(t.toLowerCase())) {
                    text = full
                    select(text.length, t.length) // the completed tail is selected; typing on replaces it
                }
            }
            combo.follow()
            combo.edited(text)
        }
    }
    // the value at the caret, except while the user is typing a new one
    Binding {
        target: field
        property: "text"
        value: combo.value
        when: !field.activeFocus
        restoreMode: Binding.RestoreNone
    }

    MouseArea {
        id: arrow
        z: 1
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 1
        width: Kirigami.Units.gridUnit
        hoverEnabled: true
        cursorShape: Qt.ArrowCursor
        onPressed: popup.visible ? popup.close() : combo.openList()
        Rectangle {
            anchors.fill: parent
            radius: Kirigami.Units.cornerRadius / 2
            color: Kirigami.Theme.hoverColor
            opacity: arrow.containsMouse || popup.visible ? 0.35 : 0
        }
        Kirigami.Icon {
            anchors.centerIn: parent
            source: Icons.get("arrow-down")
            implicitWidth: Kirigami.Units.iconSizes.small / 2 + 2
            implicitHeight: implicitWidth
            opacity: combo.enabled ? 1 : 0.5
        }
    }

    QQC2.Popup {
        id: popup
        y: combo.height
        width: combo.popupWidth
        height: Math.min(list.contentHeight, Kirigami.Units.gridUnit * 1.6 * combo.popupRows) + topPadding + bottomPadding
        focus: false
        margins: Kirigami.Units.smallSpacing // stays inside the window
        padding: 1
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent
        contentItem: ListView {
            id: list
            clip: true
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            QQC2.ScrollBar.vertical: QQC2.ScrollBar { id: vbar }
            section.property: combo.showSections ? "section" : ""
            section.delegate: Kirigami.ListSectionHeader {
                required property string section
                width: ListView.view.width - (vbar.visible ? vbar.width : 0)
                text: section
            }
            delegate: QQC2.ItemDelegate {
                id: row
                required property int index
                required property string label
                required property string family       // the label is drawn in it ("" = the UI font)
                required property string sample       // shown on the right, in sampleFamily (a script or symbols)
                required property string sampleFamily
                required property bool starred
                width: ListView.view.width - (vbar.visible ? vbar.width : 0)
                // one row height for every font (some fonts have very tall line spacing)
                implicitHeight: Kirigami.Units.gridUnit * 1.6
                height: implicitHeight
                topPadding: 0
                bottomPadding: 0
                clip: true
                focusPolicy: Qt.NoFocus
                highlighted: ListView.isCurrentItem
                text: label
                Accessible.name: label
                readonly property color ink: highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                contentItem: RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: Text.AlignVCenter
                        text: row.label
                        elide: Text.ElideRight
                        color: row.ink
                        font.family: row.family || Kirigami.Theme.defaultFont.family
                        font.pointSize: Kirigami.Theme.defaultFont.pointSize
                    }
                    QQC2.Label {
                        visible: row.sample.length > 0
                        Layout.fillHeight: true
                        verticalAlignment: Text.AlignVCenter
                        Layout.maximumWidth: Kirigami.Units.gridUnit * 6
                        text: row.sample
                        elide: Text.ElideRight
                        color: row.ink
                        opacity: 0.75
                        font.family: row.sampleFamily || Kirigami.Theme.defaultFont.family
                        font.pointSize: Kirigami.Theme.defaultFont.pointSize
                    }
                    // favourite: a filled star stays; an empty one shows while the pointer is on the row
                    QQC2.ToolButton {
                        id: star
                        visible: combo.starrable
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 1.3
                        Layout.preferredHeight: Kirigami.Units.gridUnit * 1.3
                        focusPolicy: Qt.NoFocus
                        padding: 0
                        opacity: row.starred || row.hovered || star.hovered ? 1 : 0
                        contentItem: QQC2.Label {
                            text: row.starred ? "\u2605" : "\u2606"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.family: Kirigami.Theme.defaultFont.family
                            font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.15
                            color: row.starred ? Kirigami.Theme.neutralTextColor : row.ink
                        }
                        Accessible.name: row.starred ? i18n("Remove from Favourites") : i18n("Add to Favourites")
                        QQC2.ToolTip.text: Accessible.name
                        QQC2.ToolTip.visible: star.hovered
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        onClicked: combo.starToggled(row.index)
                    }
                }
                onClicked: combo.pick(index)
            }
        }
    }
}
