// SPDX-License-Identifier: GPL-3.0-or-later
// A miniature of a page made from a template (title, text boxes, tables, pictures at their real places).
import QtQuick
import org.kde.kirigami as Kirigami

Item {
    id: prev
    // {title, objects, background} as Library.templatePreview() returns it; {} draws an empty page
    property var page: ({})
    // folder the template's "_assets/…" pictures are relative to
    property string assetsRoot: ""
    // page units shown across the card
    property real pageWidth: 840
    clip: true

    Rectangle {
        anchors.fill: parent
        color: Kirigami.Theme.backgroundColor
        border.color: Kirigami.Theme.disabledTextColor
        border.width: 1
        radius: Kirigami.Units.cornerRadius
    }

    Item {
        id: content
        width: prev.pageWidth
        height: prev.height / scale
        scale: prev.width / prev.pageWidth
        transformOrigin: Item.TopLeft

        Text {
            x: 48; y: 26
            width: 600
            elide: Text.ElideRight
            text: prev.page.title || ""
            font.pixelSize: 34
            color: Kirigami.Theme.textColor
        }
        Rectangle {
            x: 48; y: 82
            width: 600; height: 2
            color: Kirigami.Theme.disabledTextColor
            opacity: 0.6
        }

        Repeater {
            model: prev.page.objects || []
            delegate: Item {
                id: obj
                required property var modelData
                x: modelData.x || 0
                y: modelData.y || 0
                width: modelData.w > 0 ? modelData.w : 420
                height: modelData.h > 0 ? modelData.h : 200

                Text {
                    visible: obj.modelData.type === "text"
                    width: parent.width
                    textFormat: Text.MarkdownText
                    text: visible ? obj.modelData.md || "" : ""
                    wrapMode: Text.Wrap
                    font.pixelSize: 17
                    color: Kirigami.Theme.textColor
                }
                Image {
                    visible: obj.modelData.type === "image"
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    source: visible && obj.modelData.src ? "file://" + prev.assetsRoot + "/" + obj.modelData.src : ""
                }
                Grid {
                    visible: obj.modelData.type === "table"
                    readonly property var cols: obj.modelData.cols || []
                    columns: Math.max(1, cols.length)
                    spacing: -1
                    Repeater {
                        model: obj.modelData.type === "table" ? [].concat(...(obj.modelData.rows || [])) : []
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: parent.cols[index % parent.columns] || 120
                            height: 30
                            color: index < parent.columns ? Qt.alpha(Kirigami.Theme.textColor, 0.08) : "transparent"
                            border.color: Kirigami.Theme.disabledTextColor
                            Text {
                                anchors.fill: parent
                                anchors.margins: 6
                                text: parent.modelData
                                elide: Text.ElideRight
                                font.pixelSize: 15
                                color: Kirigami.Theme.textColor
                            }
                        }
                    }
                }
            }
        }
    }
}
