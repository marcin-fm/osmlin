import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog

    objectName: "backgroundCloseDialog"

    property real maximumDialogWidth
    property bool notificationUnavailable: true
    property bool backgroundNotificationsAvailable: false
    property bool canCancelDownloads: false

    signal hideRequested
    signal stopRequested

    anchors.centerIn: parent
    width: Math.min(maximumDialogWidth, Kirigami.Units.gridUnit * 24)
    modal: true
    title: qsTranslate("Main", "Operations in progress")

    contentItem: ColumnLayout {
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.notificationUnavailable
                ? qsTranslate("Main", "Background notifications are unavailable. Keep the window open or stop the active operations.")
                : qsTranslate("Main", "Navigation, recording or downloads are active. Keep them running in the background?")
        }
        QQC.Button {
            objectName: "keepRunningInBackground"
            text: qsTranslate("Main", "Keep running")
            enabled: !dialog.notificationUnavailable && dialog.backgroundNotificationsAvailable
            onClicked: {
                dialog.close()
                dialog.hideRequested()
            }
        }
        QQC.Button {
            objectName: "stopOperationsAndClose"
            text: qsTranslate("Main", "Stop operations and close")
            enabled: dialog.canCancelDownloads
            onClicked: {
                dialog.close()
                dialog.stopRequested()
            }
        }
        QQC.Button {
            text: qsTranslate("Main", "Keep open")
            onClicked: dialog.close()
        }
    }
}
