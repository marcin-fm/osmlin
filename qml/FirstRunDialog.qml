import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

QQC.Dialog {
    id: dialog
    objectName: "firstRunDialog"

    required property real windowWidth
    required property string locationMessage
    required property bool locating
    required property bool locationTimedOut
    required property bool locationAvailable
    required property bool storageAvailable
    required property bool fileRestoreAvailable
    required property bool cloudRestoreAvailable

    signal locationRequested()
    signal manualRequested()
    signal storageRequested()
    signal fileRestoreRequested()
    signal cloudRestoreRequested()
    signal skipRequested()

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(windowWidth - 64, 400 + leftPadding + rightPadding)
    modal: true
    closePolicy: QQC.Popup.NoAutoClose
    title: qsTranslate("Main", "Get an offline map")

    ColumnLayout {
        width: dialog.availableWidth
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTranslate("Main", "Download a map for offline use, or continue without one.")
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: dialog.locating || dialog.locationTimedOut || dialog.locationMessage.length > 0
            text: dialog.locating ? qsTranslate("Main", "Looking for your location…")
                : dialog.locationTimedOut
                    ? (dialog.locationMessage.length
                        ? qsTranslate("Main", "%1 Choose a region manually.").arg(dialog.locationMessage)
                        : qsTranslate("Main", "Location unavailable. Choose a region manually."))
                : dialog.locationMessage
        }
        QQC.Button {
            objectName: "firstRunLocation"
            Layout.fillWidth: true
            text: qsTranslate("Main", "Find maps near me")
            enabled: dialog.locationAvailable && !dialog.locating
            onClicked: dialog.locationRequested()
        }
        QQC.Button {
            objectName: "firstRunManual"
            Layout.fillWidth: true
            text: qsTranslate("Main", "Choose a region")
            onClicked: dialog.manualRequested()
        }
        QQC.Button {
            objectName: "firstRunStorage"
            Layout.fillWidth: true
            visible: dialog.storageAvailable
            text: qsTranslate("Main", "Choose data storage")
            onClicked: dialog.storageRequested()
        }
        QQC.Button {
            objectName: "firstRunRestoreFile"
            Layout.fillWidth: true
            visible: dialog.fileRestoreAvailable
            text: qsTranslate("Main", "Restore from file")
            onClicked: dialog.fileRestoreRequested()
        }
        QQC.Button {
            objectName: "firstRunRestoreCloud"
            Layout.fillWidth: true
            visible: dialog.cloudRestoreAvailable
            text: qsTranslate("Main", "Restore from OsmAnd Cloud")
            onClicked: dialog.cloudRestoreRequested()
        }
        QQC.Button {
            objectName: "firstRunSkip"
            Layout.fillWidth: true
            text: qsTranslate("Main", "Skip download")
            onClicked: dialog.skipRequested()
        }
    }
}
