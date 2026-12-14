pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtMultimedia
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "mediaCaptureDialog"

    required property MediaCapture capture
    property point location
    enum Mode { Audio, Photo, Video }
    property int mode: MediaCaptureDialog.Audio
    readonly property bool photo: mode === MediaCaptureDialog.Photo
    readonly property bool video: mode === MediaCaptureDialog.Video

    function showFor(captureMode: int, targetLocation: point) {
        mode = captureMode
        location = targetLocation
        open()
    }

    title: photo ? qsTr("Take photo note") : video ? qsTr("Record video note") : qsTr("Record audio note")
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    modal: true
    closePolicy: capture?.state === MediaCapture.Idle ? QQC.Popup.CloseOnEscape : QQC.Popup.NoAutoClose
    onClosed: capture?.discard()

    Connections {
        target: dialog.capture
        function onSaved(id) { dialog.close() }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: {
                switch (dialog.capture?.state) {
                case MediaCapture.Starting: return qsTr("Starting microphone…")
                case MediaCapture.StartingPhoto: return qsTr("Waiting for camera permission…")
                case MediaCapture.StartingVideo: return qsTr("Starting camera and microphone…")
                case MediaCapture.Recording: {
                    const seconds = Math.floor(dialog.capture.duration / 1000)
                    return qsTr("Recording · %1:%2").arg(Math.floor(seconds / 60))
                        .arg(String(seconds % 60).padStart(2, "0"))
                }
                case MediaCapture.Finishing: return qsTr("Finishing recording…")
                case MediaCapture.PhotoPreview: return qsTr("Frame the photo and tap the shutter.")
                case MediaCapture.TakingPhoto: return qsTr("Taking photo…")
                case MediaCapture.ReviewingPhoto: return qsTr("Save this photo at the selected map location?")
                default: return qsTr("The note will be saved at the selected map location.")
                }
            }
        }

        VideoOutput {
            id: preview
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(dialog.availableWidth * 0.75, dialog.parent.height * 0.5)
            fillMode: VideoOutput.PreserveAspectFit
            visible: dialog.photo && (dialog.capture?.state === MediaCapture.PhotoPreview
                || dialog.capture?.state === MediaCapture.TakingPhoto)
                || dialog.video && (dialog.capture?.state === MediaCapture.StartingVideo
                    || dialog.capture?.state === MediaCapture.Recording)
        }

        Image {
            Layout.fillWidth: true
            Layout.preferredHeight: preview.Layout.preferredHeight
            fillMode: Image.PreserveAspectFit
            source: visible ? dialog.capture.photoPreview : ""
            sourceSize: Qt.size(800, 800)
            cache: false
            visible: dialog.photo && dialog.capture?.state === MediaCapture.ReviewingPhoto
        }

        Kirigami.InlineMessage {
            objectName: "mediaCaptureError"
            Layout.fillWidth: true
            text: dialog.capture?.error ?? ""
            type: Kirigami.MessageType.Error
            visible: text.length > 0
        }

        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "startAudioNote"
                text: qsTr("Start recording")
                icon.name: "media-record"
                visible: !dialog.photo && !dialog.video && dialog.capture?.state === MediaCapture.Idle
                onClicked: dialog.capture.startAudio(dialog.location)
            }
            QQC.Button {
                objectName: "saveAudioNote"
                text: qsTr("Stop and save")
                icon.name: "media-playback-stop"
                visible: !dialog.photo && dialog.capture?.state === MediaCapture.Recording
                enabled: visible && dialog.capture.duration > 0
                onClicked: dialog.capture.save()
            }
            QQC.Button {
                objectName: "startVideoNote"
                text: qsTr("Record video")
                icon.name: "camera-video"
                visible: dialog.video && dialog.capture?.state === MediaCapture.Idle
                onClicked: dialog.capture.startVideo(dialog.location, preview.videoSink)
            }
            QQC.Button {
                objectName: "startPhotoNote"
                text: qsTr("Start camera")
                icon.name: "camera-photo"
                visible: dialog.photo && dialog.capture?.state === MediaCapture.Idle
                onClicked: dialog.capture.startPhoto(dialog.location, preview.videoSink)
            }
            QQC.Button {
                objectName: "takePhotoNote"
                text: qsTr("Take photo")
                icon.name: "camera-photo"
                visible: dialog.photo && dialog.capture?.state === MediaCapture.PhotoPreview
                enabled: visible && dialog.capture.photoReady
                onClicked: dialog.capture.takePhoto()
            }
            QQC.Button {
                objectName: "savePhotoNote"
                text: qsTr("Save photo")
                icon.name: "document-save"
                visible: dialog.photo && dialog.capture?.state === MediaCapture.ReviewingPhoto
                onClicked: dialog.capture.save()
            }
            QQC.Button {
                objectName: "cancelAudioNote"
                readonly property bool inProgress: dialog.capture?.state !== MediaCapture.Idle
                text: inProgress ? qsTr("Discard") : qsTr("Close")
                enabled: dialog.capture?.state !== MediaCapture.Finishing
                onClicked: {
                    if (inProgress)
                        dialog.capture.discard()
                    dialog.close()
                }
            }
        }
    }
}
