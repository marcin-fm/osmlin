import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: picker
    objectName: "quickActionPointPicker"

    property string action: ""
    required property var profiles
    required property var planner
    required property var canonicalize
    required property var mapView
    required property var favorites
    required property var markers
    required property var tracks
    required property var placeActions

    signal dismissPlaceRequested()
    signal selected(string action, int routeIndex)
    signal notificationRequested(string message)

    function executeSelection(selectedAction, index) {
        if (selectedAction === "add.favorite" || selectedAction === "gpx.add") {
            placeActions.create(selectedAction)
            return
        }
        if (selectedAction === "add.marker") {
            if (markers && !markers.add("", mapView.center))
                notificationRequested(markers.error)
            return
        }
        if (index > 0 && !planner.hasDestination && planner.state !== RoutePlanner.PickDestination)
            mapView.routeToPlace(mapView.center)
        else if (!planner.quickActionPoint(mapView.center, index))
            notificationRequested(qsTranslate("Main", "This route cannot be changed right now."))
    }

    onSelected: (selectedAction, index) => executeSelection(selectedAction, index)

    function dispatchQuickAction(actionId, originalId, manualLocation) {
        if (actionId === "add.favorite" || actionId === "add.marker" || actionId === "gpx.add") {
            if ((originalId === "add.favorite" && favorites) || (originalId === "add.marker" && markers)
                    || (originalId === "gpx.add" && tracks)) {
                begin(originalId, manualLocation)
                return true
            }
            return false
        }
        if (actionId === "nav.directions" || actionId === "nav.destination.replace"
                || actionId === "nav.destination.add" || actionId === "nav.intermediate.add") {
            begin(originalId, manualLocation)
            return true
        }
        return false
    }

    function begin(actionId, manualLocation) {
        action = actionId
        dismissPlaceRequested()
        if (actionId === "add.favorite" || actionId === "add.marker" || actionId === "gpx.add") {
            if (profiles?.savedQuickActionOptions(actionId).manual === false)
                apply()
        } else if (manualLocation === false || (manualLocation === undefined && profiles
                                                && !profiles.navigationQuickActionManual(actionId))) {
            apply()
        }
    }

    function apply() {
        const selectedAction = action
        const index = selectedAction === "add.favorite" || selectedAction === "add.marker"
                      || selectedAction === "gpx.add" ? -1
                      : ["nav.directions", "nav.destination.replace", "nav.destination.add", "nav.intermediate.add"]
                        .indexOf(canonicalize(selectedAction))
        action = ""
        if (index >= 0 || selectedAction === "add.favorite" || selectedAction === "add.marker"
                || selectedAction === "gpx.add")
            selected(selectedAction, index)
    }

    QQC.Label {
        anchors.centerIn: parent
        visible: picker.action !== ""
        text: "+"
        font.pixelSize: 36
    }
    RowLayout {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.largeSpacing
        visible: picker.action !== ""
        QQC.Button {
            objectName: "navigationPointCancel"
            text: qsTranslate("Main", "Cancel")
            onClicked: picker.action = ""
        }
        QQC.Button {
            objectName: "navigationPointConfirm"
            text: qsTranslate("Main", "Select location")
            enabled: picker.action === "add.favorite" || picker.action === "add.marker"
                     || picker.action === "gpx.add"
                     || (!picker.planner.followingTrack
                         && (!picker.planner.publicTransport
                             || ["nav.directions", "nav.destination.replace"].includes(
                                 picker.canonicalize(picker.action))))
            onClicked: picker.apply()
        }
    }
}
