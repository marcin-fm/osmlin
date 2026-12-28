import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

QtObject {
    id: owner
    objectName: "backgroundOperations"

    property var planner
    property var recorder
    property var downloads
    property var notifications
    property bool windowVisible: false
    property bool windowActive: false
    property var dialogParent
    property real windowWidth
    property bool notificationUnavailable: true
    property bool quitAfterCancellation: false
    property bool quitConfirmed: false
    readonly property bool busy: (planner && (planner.guiding || planner.guidancePaused))
        || (recorder !== null && recorder.state !== TrackRecorder.Idle)
        || (downloads !== null && downloads.activity.length > 0)

    signal showRequested()
    signal closeRequested()
    signal hideRequested()
    signal messageRequested(string message)
    signal openRequested(string operation)

    onBusyChanged: {
        if (!busy && !windowVisible)
            showRequested()
    }

    function acceptClose(restartForStorage) {
        if (restartForStorage || quitConfirmed)
            return true
        const accepted = !quitAfterCancellation && !busy
        if (!accepted && !quitAfterCancellation)
            closeDialog.open()
        return accepted
    }

    property BackgroundCloseDialog closeDialog: BackgroundCloseDialog {
        parent: owner.dialogParent
        maximumDialogWidth: owner.windowWidth - 2 * Kirigami.Units.largeSpacing
        notificationUnavailable: owner.notificationUnavailable
        backgroundNotificationsAvailable: owner.notifications !== null
        canCancelDownloads: !owner.downloads || !owner.downloads.activity.length || owner.downloads.canCancel
        onHideRequested: owner.hideRequested()
        onStopRequested: owner.stopAndClose()
    }

    function stopAndClose() {
        if (planner.guiding || planner.guidancePaused) planner.stopGuidance()
        if (recorder && recorder.state === TrackRecorder.Recording) recorder.pause()
        if (downloads && downloads.activity.length) {
            quitAfterCancellation = true
            downloads.cancel()
        } else {
            quitConfirmed = true
            closeRequested()
        }
    }

    function updateNotifications() {
        if (!notifications)
            return
        if (planner.guiding || planner.guidancePaused) {
            notifications.update("navigation", qsTranslate("Main", "Navigation"),
                planner.guidancePaused ? qsTranslate("Main", "Paused") : (planner.guidance || planner.summary),
                ["default", qsTranslate("Main", "Open"), "stop", qsTranslate("Main", "Stop"),
                 planner.guidancePaused ? "resume" : "pause",
                 planner.guidancePaused ? qsTranslate("Main", "Resume") : qsTranslate("Main", "Pause")])
        } else {
            notifications.remove("navigation")
        }
        if (recorder && recorder.state !== TrackRecorder.Idle) {
            let actions = ["default", qsTranslate("Main", "Open"), recorder.state === TrackRecorder.Recording ? "pause" : "resume",
                           recorder.state === TrackRecorder.Recording ? qsTranslate("Main", "Pause") : qsTranslate("Main", "Resume")]
            if (recorder.canSave)
                actions = actions.concat(["save", qsTranslate("Main", "Save")])
            notifications.update("recording", qsTranslate("Main", "Trip recording"),
                (recorder.state === TrackRecorder.Recording ? qsTranslate("Main", "Recording") : qsTranslate("Main", "Paused"))
                    + " • " + qsTranslate("Main", "%n point(s)", "", recorder.pointCount), actions)
        } else {
            notifications.remove("recording")
        }
        if (downloads && downloads.activity.length) {
            let actions = ["default", qsTranslate("Main", "Open")]
            if (downloads.canCancel)
                actions = actions.concat(["cancel", qsTranslate("Main", "Cancel")])
            notifications.update("download", qsTranslate("Main", "Downloads"), downloads.activity, actions,
                                           downloads.progress < 0 ? -1 : Math.round(downloads.progress * 100))
        } else {
            notifications.remove("download")
        }
    }

    property Connections plannerConnections: Connections {
        target: owner.planner
        function onGuidanceChanged() { owner.updateNotifications() }
        function onNavigationChanged() { owner.updateNotifications() }
        function onRouteChanged() { owner.updateNotifications() }
        function onIntermediateArrived() { owner.messageRequested(qsTranslate("Main", "Intermediate destination reached.")) }
        function onRerouteFailed(message) { owner.messageRequested(qsTranslate("Main", "Error calculating route: %1").arg(message)) }
    }
    property Connections recorderConnections: Connections {
        target: owner.recorder
        function onStateChanged() { owner.updateNotifications() }
        function onPointsChanged() { owner.updateNotifications() }
        function onErrorChanged() {
            if (owner.recorder.error.length && !owner.windowVisible)
                owner.showRequested()
        }
    }
    property Connections downloadConnections: Connections {
        target: owner.downloads
        function onTransferFinished(error) {
            if (owner.notifications && !owner.quitAfterCancellation && (!owner.windowVisible || !owner.windowActive))
                owner.notifications.showResult(
                    error.length ? qsTranslate("Main", "Download failed") : qsTranslate("Main", "Download complete"), error)
        }
        function onStateChanged() {
            owner.updateNotifications()
            if (owner.downloads.error.length && !owner.windowVisible)
                owner.showRequested()
            if (owner.quitAfterCancellation && !owner.downloads.activity.length) {
                owner.quitAfterCancellation = false
                if (owner.downloads.error.length) {
                    owner.showRequested()
                    owner.messageRequested(owner.downloads.error)
                } else {
                    owner.quitConfirmed = true
                    owner.closeRequested()
                }
            }
        }
    }
    property Connections notificationConnections: Connections {
        target: owner.notifications
        function onAvailable() { owner.notificationUnavailable = false }
        function onUnavailable(message) {
            owner.notificationUnavailable = true
            if (!owner.windowVisible) {
                owner.showRequested()
                owner.messageRequested(qsTranslate("Main", "Background notifications are unavailable: %1").arg(message))
            }
        }
        function onAction(operation, action) {
            if (action === "default") {
                owner.openRequested(operation)
            } else if (operation === "navigation") {
                if (action === "stop") owner.planner.stopGuidance()
                else if (action === "pause") owner.planner.pauseGuidance()
                else if (action === "resume") owner.planner.startGuidance()
            } else if (operation === "recording") {
                if (action === "pause") owner.recorder.pause()
                else if (action === "resume") owner.recorder.start()
                else if (action === "save" && !owner.recorder.saveAndContinue()) owner.showRequested()
            } else if (operation === "download" && action === "cancel") {
                owner.downloads.cancel()
            }
        }
    }
}
