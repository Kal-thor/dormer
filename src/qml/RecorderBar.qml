// SPDX-License-Identifier: GPL-3.0-or-later
// A compact floating recorder: red dot, elapsed mm:ss, Stop and Cancel, and a small camera preview for video.
// It knows nothing about pages: the parent places it, calls start(), and attaches the file from stopped(path)
// (e.g. document.addAttachment(Recorder.toUrl(path), x, y)). Recording itself is the Recorder singleton (C++).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Dormer

QQC2.Pane {
    id: bar
    // "audio" or "video"
    property string kind: "audio"
    // where the file is written (local path or file URL); empty = Recorder.defaultDirectory()
    property string directory: ""
    // start as soon as the bar is created
    property bool autoStart: false
    readonly property bool running: Recorder.recording && ownsRecording
    readonly property bool available: kind === "video" ? Recorder.videoAvailable : Recorder.audioAvailable
    // the recording is finished and complete on disk
    signal stopped(string path)
    signal cancelled()
    // couldn't start, or the recording failed
    signal failed(string message)

    property bool ownsRecording: false
    function start() {
        if (Recorder.recording)
            return false
        ownsRecording = true
        const ok = kind === "video" ? Recorder.startVideo(directory) : Recorder.startAudio(directory)
        if (!ok)
            ownsRecording = false
        return ok
    }
    function stop() {
        if (running)
            Recorder.stop() // stopped(path) follows once the file is written
    }
    function cancel() {
        if (running)
            Recorder.cancel()
        else
            cancelled()
    }
    function formatTime(ms) {
        const s = Math.floor(ms / 1000)
        const mm = Math.floor(s / 60), ss = s % 60
        return (mm < 10 ? "0" : "") + mm + ":" + (ss < 10 ? "0" : "") + ss
    }

    Component.onCompleted: if (autoStart) start()

    Connections {
        target: Recorder
        enabled: bar.ownsRecording
        function onFinished(path) { bar.ownsRecording = false; bar.stopped(path) }
        function onCancelled() { bar.ownsRecording = false; bar.cancelled() }
        function onFailed(message) {
            if (!Recorder.recording)
                bar.ownsRecording = false
            bar.failed(message)
        }
    }

    padding: Kirigami.Units.smallSpacing
    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false
    background: Kirigami.ShadowedRectangle {
        color: Kirigami.Theme.backgroundColor
        radius: Kirigami.Units.cornerRadius
        border.width: 1
        border.color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.2)
        shadow.size: Kirigami.Units.largeSpacing
        shadow.color: Qt.rgba(0, 0, 0, 0.25)
        shadow.yOffset: 2
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        // small camera preview while recording video
        Rectangle {
            visible: bar.kind === "video"
            Layout.fillWidth: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 12
            Layout.preferredHeight: Kirigami.Units.gridUnit * 9
            color: "black"
            radius: Kirigami.Units.cornerRadius
            clip: true
            MediaPreview {
                id: preview
                anchors.fill: parent
                visible: bar.kind === "video"
            }
            QQC2.Label {
                anchors.centerIn: parent
                visible: !preview.hasFrame
                color: "white"
                opacity: 0.7
                text: bar.running ? i18n("Starting camera…") : i18n("Camera")
            }
        }

        RowLayout {
            spacing: Kirigami.Units.smallSpacing

            Rectangle {
                id: dot
                Layout.alignment: Qt.AlignVCenter
                Layout.leftMargin: Kirigami.Units.smallSpacing
                implicitWidth: Kirigami.Units.gridUnit * 0.7
                implicitHeight: implicitWidth
                radius: width / 2
                color: bar.running ? "#e02424" : Kirigami.Theme.disabledTextColor
                SequentialAnimation on opacity {
                    running: bar.running
                    loops: Animation.Infinite
                    onRunningChanged: if (!running) dot.opacity = 1
                    NumberAnimation { to: 0.3; duration: 700; easing.type: Easing.InOutQuad }
                    NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutQuad }
                }
            }
            QQC2.Label {
                objectName: "recorderTime"
                Layout.alignment: Qt.AlignVCenter
                font.features: { "tnum": 1 }
                text: bar.formatTime(bar.running ? Recorder.duration : 0)
            }
            QQC2.Label {
                Layout.alignment: Qt.AlignVCenter
                color: Kirigami.Theme.disabledTextColor
                text: !bar.available ? (bar.kind === "video" ? i18n("No camera") : i18n("No microphone"))
                                     : bar.kind === "video" ? i18n("Video") : i18n("Audio")
            }
            Item { Layout.fillWidth: true }
            QQC2.ToolButton {
                objectName: "recorderStop"
                icon.name: "media-playback-stop"
                text: i18nc("@action:button stop recording", "Stop")
                display: QQC2.AbstractButton.TextBesideIcon
                enabled: bar.running
                onClicked: bar.stop()
                QQC2.ToolTip.text: i18n("Stop and add the recording")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
            QQC2.ToolButton {
                objectName: "recorderCancel"
                icon.name: "dialog-cancel"
                display: QQC2.AbstractButton.IconOnly
                text: i18nc("@action:button", "Discard recording")
                onClicked: bar.cancel()
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}
