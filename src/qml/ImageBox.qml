// SPDX-License-Identifier: GPL-3.0-or-later
// A picture on the page: drag anywhere on it to move, corner handle to resize (keeps the shape; Shift = free).
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import Dormer

Item {
    id: img

    required property var page
    required property string objId
    required property string kind
    required property real posX
    required property real posY
    required property real boxWidth
    required property real boxHeight
    required property int zOrder
    required property url imageUrl
    // file printout page: {file, group, page}, else empty
    required property var printout
    readonly property bool isPrintout: printout && printout.page > 0
    // with a pen or highlighter, the ink goes on top: the picture mustn't take the drag
    readonly property bool typing: page.tool === undefined || page.tool === "none"

    readonly property bool dragActive: dragger.active
    readonly property bool chrome: hover.hovered || img.activeFocus || dragger.active || resizing
    property bool resizing: false
    property real resizeW: 0
    property real resizeH: 0
    readonly property real minSize: Kirigami.Units.gridUnit * 2

    objectName: "imageBox:" + objId
    x: posX + resizeShift.x
    y: posY + resizeShift.y
    // resizing a turned picture: keep its turned top-left corner where it was
    property real resizeStartW: 0
    property real resizeStartH: 0
    readonly property point resizeShift: resizing && objRot !== 0
        ? page.turnShift(objRot, resizeStartW, resizeStartH, width, height) : Qt.point(0, 0)
    // lasso drag/resize preview (the move itself is saved on release)
    // turned about its centre ("rot" in the page file) plus the lasso's live turn; then the lasso drag offset
    required property real objRot
    transform: [
        Rotation {
            origin.x: img.width * img.scale / 2
            origin.y: img.height * img.scale / 2
            angle: img.objRot + (img.page.lassoRotation ? img.page.lassoRotation(img.objId) : 0)
        },
        Translate {
            readonly property point d: img.page.lassoOffset ? img.page.lassoOffset(img.objId, img.posX, img.posY) : Qt.point(0, 0)
            x: d.x
            y: d.y
        }
    ]
    z: zOrder + (img.activeFocus ? 100000 : 0)
    readonly property real lassoK: page.lassoScale ? page.lassoScale(objId) : 1
    width: (resizing ? resizeW : boxWidth) * lassoK
    height: (resizing ? resizeH : boxHeight) * lassoK

    function remove() { page.document.removeObject(objId) }
    function resetSize() {
        const s = picture.sourceSize
        if (s.width > 0)
            page.document.resizeObject(objId, s.width, s.height)
    }

    Keys.onDeletePressed: remove()
    Keys.onBackPressed: remove()
    Keys.onEscapePressed: page.forceActiveFocus()

    HoverHandler { id: hover; cursorShape: img.isPrintout ? Qt.IBeamCursor : Qt.SizeAllCursor }

    Image {
        id: picture
        objectName: "picture"
        anchors.fill: parent
        source: img.imageUrl
        fillMode: Image.Stretch
        asynchronous: true
        smooth: true
        mipmap: true
        autoTransform: true
        // decode near the shown size, not the camera's full resolution
        sourceSize.width: Math.min(2048, Math.max(256, img.boxWidth * 2))
    }

    // missing or unreadable asset: keep the frame so it can still be moved/deleted
    Rectangle {
        anchors.fill: parent
        visible: picture.status === Image.Error
        color: Qt.alpha(Kirigami.Theme.textColor, 0.06)
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
        Kirigami.Icon {
            anchors.centerIn: parent
            width: Kirigami.Units.iconSizes.medium
            height: width
            source: Icons.get("image-missing")
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -1
        color: "transparent"
        border.width: img.activeFocus ? 2 : 1
        border.color: img.activeFocus
            ? Kirigami.Theme.highlightColor
            : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.35)
        visible: img.chrome
    }

    DragHandler {
        id: dragger
        enabled: img.typing
        target: img
        xAxis.minimum: 0
        yAxis.minimum: 0
        onActiveChanged: {
            if (active) {
                img.forceActiveFocus()
                return
            }
            img.page.document.moveObject(img.objId, img.x, img.y)
            img.x = Qt.binding(() => img.posX + img.resizeShift.x)
            img.y = Qt.binding(() => img.posY + img.resizeShift.y)
        }
    }
    TapHandler {
        enabled: img.typing
        acceptedButtons: Qt.LeftButton
        // printout pages are paper: a click starts a note there (drag still moves the page)
        onTapped: (point) => {
            if (img.isPrintout) {
                const p = img.mapToItem(img.parent, point.position.x, point.position.y)
                img.page.startTextAt(p.x, p.y)
            } else {
                img.forceActiveFocus()
            }
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        // touch taps ignore acceptedButtons, so without this every tap opened the menu
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        onTapped: {
            img.forceActiveFocus()
            menu.popup()
        }
    }
    // touch: long-press for the same menu
    TapHandler {
        acceptedDevices: PointerDevice.TouchScreen
        onLongPressed: { img.forceActiveFocus(); menu.popup() }
    }

    QQC2.Menu {
        id: menu
        QQC2.MenuItem {
            visible: img.isPrintout
            height: visible ? implicitHeight : 0
            text: i18nc("@action:inmenu", "Open the PDF")
            icon.source: Icons.get("application-pdf"); icon.color: "transparent"
            onTriggered: Qt.openUrlExternally(img.page.document.resolveLink(img.printout.file))
        }
        QQC2.MenuItem {
            visible: img.isPrintout
            height: visible ? implicitHeight : 0
            text: i18nc("@action:inmenu", "Delete Printout (All Pages)")
            icon.source: Icons.get("edit-delete"); icon.color: "transparent"
            onTriggered: img.page.document.removeObjects(img.page.document.printoutObjects(img.objId))
        }
        QQC2.MenuSeparator { visible: img.isPrintout; height: visible ? implicitHeight : 0 }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Original Size")
            icon.source: Icons.get("zoom-original"); icon.color: "transparent"
            onTriggered: img.resetSize()
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Duplicate")
            icon.source: Icons.get("edit-copy"); icon.color: "transparent"
            onTriggered: img.page.document.duplicateObject(img.objId)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Bring to Front")
            icon.source: Icons.get("go-top"); icon.color: "transparent"
            onTriggered: img.page.document.bringToFront(img.objId)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Send to Back")
            icon.source: Icons.get("go-bottom"); icon.color: "transparent"
            onTriggered: img.page.document.sendToBack(img.objId)
        }
        QQC2.MenuItem {
            text: i18nc("@action:inmenu", "Open in Image Viewer")
            icon.source: Icons.get("document-open"); icon.color: "transparent"
            visible: Qt.platform.os !== "android"
            onTriggered: Qt.openUrlExternally(img.imageUrl)
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: img.isPrintout ? i18nc("@action:inmenu", "Delete This Page") : i18nc("@action:inmenu", "Delete Picture")
            icon.source: Icons.get("edit-delete"); icon.color: "transparent"
            onTriggered: img.remove()
        }
    }

    // Bottom-right handle: resize, keeping the picture's shape unless Shift is held.
    Rectangle {
        id: handle
        objectName: "resizeHandle"
        width: Kirigami.Units.gridUnit * 0.8
        height: width
        radius: 2
        x: parent.width - width / 2
        y: parent.height - height / 2
        visible: img.chrome
        color: Kirigami.Theme.highlightColor
        border.color: Kirigami.Theme.backgroundColor

        MouseArea {
            anchors.fill: parent
            anchors.margins: -Kirigami.Units.smallSpacing
            cursorShape: Qt.SizeFDiagCursor
            property point start
            property real startW
            property real startH
            onPressed: (mouse) => {
                start = mapToItem(img.parent, mouse.x, mouse.y)
                startW = img.width
                startH = img.height
                img.resizeStartW = startW
                img.resizeStartH = startH
                img.resizeW = startW
                img.resizeH = startH
                img.resizing = true
                img.forceActiveFocus()
            }
            onPositionChanged: (mouse) => {
                if (!pressed)
                    return
                const p = mapToItem(img.parent, mouse.x, mouse.y)
                const d = img.page.alongTurn(img.objRot, p.x - start.x, p.y - start.y) // along the picture's own sides
                const w = Math.max(img.minSize, startW + d.x)
                if (mouse.modifiers & Qt.ShiftModifier) {
                    img.resizeW = w
                    img.resizeH = Math.max(img.minSize, startH + d.y)
                } else {
                    img.resizeW = w
                    img.resizeH = Math.max(img.minSize, w * startH / startW)
                }
            }
            onCanceled: img.resizing = false
            onReleased: {
                if (img.objRot !== 0)
                    img.page.document.resizeObjectAt(img.objId, Math.round(img.resizeW), Math.round(img.resizeH), img.x, img.y)
                else
                    img.page.document.resizeObject(img.objId, Math.round(img.resizeW), Math.round(img.resizeH))
                img.resizing = false
            }
        }
    }
}