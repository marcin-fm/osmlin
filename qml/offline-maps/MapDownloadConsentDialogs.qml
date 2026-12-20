import QtQuick
import Osmlin

Item {
    id: consentDialogs
    required property MapDownloads downloads
    property var meteredPresentations: []
    property var lowSpacePresentations: []

    Connections {
        target: consentDialogs.downloads
        function onMeteredDownloadConfirmationRequested(presentation) {
            meteredPresentations = meteredPresentations.concat([presentation])
            if (!meteredDownloadDialog.opened && meteredPresentations.length === 1) {
                meteredDownloadDialog.presentation = presentation
                meteredDownloadDialog.open()
            }
        }
        function onLowSpaceDownloadConfirmationRequested(presentation) {
            lowSpacePresentations = lowSpacePresentations.concat([presentation])
            if (!lowSpaceDownloadDialog.opened && lowSpacePresentations.length === 1) {
                lowSpaceDownloadDialog.presentation = presentation
                lowSpaceDownloadDialog.open()
            }
        }
    }

    DownloadConfirmationDialog {
        id: lowSpaceDownloadDialog
        objectName: "lowSpaceDownloadDialog"
        title: qsTranslate("Main", "Storage almost full")
        message: qsTranslate("Main", "This download may leave less than 10 MB of free space.")
        cancelObjectName: "cancelLowSpaceMapDownload"
        confirmObjectName: "confirmLowSpaceMapDownload"
        property double presentation: 0
        onAccepted: consentDialogs.downloads?.confirmLowSpaceDownload(presentation, true)
        onClosed: {
            consentDialogs.downloads?.confirmLowSpaceDownload(presentation, false)
            lowSpacePresentations = lowSpacePresentations.slice(1)
            if (lowSpacePresentations.length) {
                presentation = lowSpacePresentations[0]
                open()
            }
        }
    }

    DownloadConfirmationDialog {
        id: meteredDownloadDialog
        objectName: "meteredDownloadDialog"
        title: qsTranslate("Main", "Download on a metered connection?")
        message: qsTranslate("Main", "Map downloads may use a large amount of data.")
        cancelObjectName: "cancelMeteredMapDownload"
        confirmObjectName: "confirmMeteredMapDownload"
        property double presentation: 0
        onAccepted: consentDialogs.downloads?.confirmMeteredDownload(presentation, true)
        onClosed: {
            consentDialogs.downloads?.confirmMeteredDownload(presentation, false)
            meteredPresentations = meteredPresentations.slice(1)
            if (meteredPresentations.length) {
                presentation = meteredPresentations[0]
                open()
            }
        }
    }
}
