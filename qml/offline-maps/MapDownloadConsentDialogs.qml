import QtQuick
import Osmlin

Item {
    id: consentDialogs
    required property MapDownloads downloads

    Connections {
        target: consentDialogs.downloads
        function onMeteredDownloadConfirmationRequested() { meteredDownloadDialog.open() }
        function onLowSpaceDownloadConfirmationRequested() { lowSpaceDownloadDialog.open() }
    }

    DownloadConfirmationDialog {
        id: lowSpaceDownloadDialog
        objectName: "lowSpaceDownloadDialog"
        title: qsTranslate("Main", "Storage almost full")
        message: qsTranslate("Main", "This download may leave less than 10 MB of free space.")
        cancelObjectName: "cancelLowSpaceMapDownload"
        confirmObjectName: "confirmLowSpaceMapDownload"
        onAccepted: consentDialogs.downloads?.confirmLowSpaceDownload(true)
        onClosed: consentDialogs.downloads?.confirmLowSpaceDownload(false)
    }

    DownloadConfirmationDialog {
        id: meteredDownloadDialog
        objectName: "meteredDownloadDialog"
        title: qsTranslate("Main", "Download on a metered connection?")
        message: qsTranslate("Main", "Map downloads may use a large amount of data.")
        cancelObjectName: "cancelMeteredMapDownload"
        confirmObjectName: "confirmMeteredMapDownload"
        onAccepted: consentDialogs.downloads?.confirmMeteredDownload(true)
        onClosed: consentDialogs.downloads?.confirmMeteredDownload(false)
    }
}
