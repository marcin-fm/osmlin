import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Item {
    id: picker

    property string action: ""
    required property var profiles
    required property var planner
    required property var canonicalize

    signal dismissPlaceRequested()
    signal selected(string action, int routeIndex)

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
