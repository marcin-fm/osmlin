import QtQuick
import QtQuick.Controls as QQC
import Osmlin

QQC.Dialog {
    id: actions

    required property var planner
    required property var profiles
    signal routePlannerRequested()
    signal notificationRequested(string message)

    objectName: "stopNavigationQuickAction"
    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    title: qsTranslate("Main", "Stop navigation?")
    standardButtons: QQC.Dialog.Yes | QQC.Dialog.No
    onAccepted: planner.clear()

    function runName(id) {
        if (id === "nav.autozoom")
            return planner.autoZoomScale === RoutePlanner.ZoomOff
                ? qsTranslate("Main", "Turn on auto zoom") : qsTranslate("Main", "Turn off auto zoom")
        if (id === "nav.resumepause")
            return planner.guiding ? qsTranslate("Main", "Pause navigation") : qsTranslate("Main", "Resume navigation")
        if (id === "nav.startstop")
            return planner.guiding || planner.guidancePaused
                ? qsTranslate("Main", "Stop navigation") : qsTranslate("Main", "Start navigation")
        return undefined
    }

    function actionEnabled(id) {
        if (id === "nav.resumepause")
            return planner.state === RoutePlanner.Ready && !planner.publicTransport
        if (id === "nav.destination.remove")
            return planner.state === RoutePlanner.Ready
        return true
    }

    function run(id, confirmStop) {
        switch (id) {
        case "nav.autozoom":
            planner.toggleQuickActionAutoZoom()
            return true
        case "nav.destination.remove":
            if (!planner.quickActionRemoveNext())
                notificationRequested(qsTranslate("Main", "This route cannot be changed right now."))
            return true
        case "nav.startstop":
            if (planner.guiding || planner.guidancePaused) {
                if (confirmStop === true || (confirmStop === undefined && profiles
                                             && profiles.navigationQuickActionConfirmStop()))
                    actions.open()
                else
                    planner.clear()
            } else if (planner.state === RoutePlanner.Ready && !planner.publicTransport) {
                planner.startGuidance()
            } else if (planner.state === RoutePlanner.Idle) {
                routePlannerRequested()
            }
            return true
        case "nav.resumepause":
            if (planner.guiding)
                planner.pauseGuidance()
            else if (planner.state === RoutePlanner.Ready && !planner.publicTransport)
                planner.startGuidance()
            return true
        }
        return false
    }
}
