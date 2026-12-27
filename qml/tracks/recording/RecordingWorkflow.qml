pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: workflow

    required property TrackRecorder recorder
    property LiveMonitoring liveMonitoring
    property ApplicationProfiles profiles
    property BundledPlugins plugins
    required property bool drawerIsMenu
    required property url drawerIcon

    readonly property bool pluginActive: !plugins || plugins.activeIds.includes("osmand.monitoring")
    readonly property bool canStart: recorder !== null && pluginActive
    readonly property bool available: recorder !== null
                                      && (canStart || recorder.state !== TrackRecorder.Idle)
    readonly property alias action: recordAction

    signal editWaypoint(var waypoint)

    function open(): void {
        recordingDialog.open()
    }

    Kirigami.Action {
        id: recordAction
        objectName: "recordAction"
        text: qsTr("Trip recording")
        icon.name: workflow.drawerIsMenu ? "media-record" : ""
        icon.source: workflow.drawerIcon
        visible: workflow.available
        onTriggered: workflow.open()
    }

    RecordingDialog {
        id: recordingDialog
        recorder: workflow.recorder
        liveMonitoring: workflow.liveMonitoring
        canStart: workflow.pluginActive
        profiles: workflow.profiles
        onEditWaypoint: point => workflow.editWaypoint(point)
    }
}
