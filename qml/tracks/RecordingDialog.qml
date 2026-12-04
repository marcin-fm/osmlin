pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "recordingDialog"

    required property TrackRecorder recorder
    property LiveMonitoring liveMonitoring
    property bool canStart: true
    property ApplicationProfiles profiles
    property bool confirmDiscard: false

    signal editWaypoint(var waypoint)

    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2,
                    Kirigami.Units.gridUnit * 22)
    modal: true
    title: qsTr("Trip recording")
    standardButtons: QQC.Dialog.Close
    onClosed: confirmDiscard = false

    function durationText(seconds: real): string {
        const total = Math.round(seconds)
        const hours = Math.floor(total / 3600)
        const minutes = Math.floor(total % 3600 / 60)
        return hours > 0 ? qsTr("%1 h %2 min").arg(hours).arg(minutes)
            : minutes > 0 ? qsTr("%1 min %2 s").arg(minutes).arg(total % 60)
            : qsTr("%1 s").arg(total)
    }

    contentItem: ColumnLayout {
        QQC.Label {
            objectName: "recordingStatus"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.confirmDiscard ? qsTr("Discard the unfinished recording?")
                : !dialog.recorder || dialog.recorder.state === TrackRecorder.Idle
                    ? qsTr("Ready to record")
                : dialog.recorder.state === TrackRecorder.Paused ? qsTr("Paused")
                : dialog.recorder.pointCount === 0 ? qsTr("Waiting for a GPS fix…") : qsTr("Recording")
        }
        GridLayout {
            Layout.fillWidth: true
            visible: !dialog.confirmDiscard && dialog.recorder !== null
                     && dialog.recorder.state !== TrackRecorder.Idle
            columns: 2

            QQC.Label { text: qsTr("Distance") }
            QQC.Label {
                objectName: "recordingDistance"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: dialog.recorder ? UnitFormatter.distance(dialog.recorder.distance,
                    dialog.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters) : ""
            }
            QQC.Label { text: qsTr("Duration") }
            QQC.Label {
                objectName: "recordingDuration"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: dialog.durationText(dialog.recorder ? dialog.recorder.duration : 0)
            }
            QQC.Label {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: dialog.recorder && dialog.recorder.segmentPending ? qsTr("Next fix starts a new segment")
                    : qsTr("%n point(s) recorded", "", dialog.recorder ? dialog.recorder.pointCount : 0)
            }
        }
        Kirigami.InlineMessage {
            objectName: "recordingError"
            Layout.fillWidth: true
            visible: text.length > 0
            type: Kirigami.MessageType.Error
            text: dialog.recorder ? dialog.recorder.error : ""
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !dialog.confirmDiscard && recordedWaypoint.count > 0

            QQC.ComboBox {
                id: recordedWaypoint
                objectName: "recordedWaypointPicker"
                Layout.fillWidth: true
                model: dialog.recorder?.waypoints.map(point => point.name || qsTr("Unnamed waypoint")) ?? []
                Accessible.name: qsTr("Recording waypoint")
            }
            QQC.Button {
                objectName: "editRecordedWaypoint"
                text: qsTr("Edit waypoint")
                enabled: recordedWaypoint.currentIndex >= 0
                onClicked: {
                    const point = dialog.recorder.waypoints[recordedWaypoint.currentIndex]
                    dialog.close()
                    dialog.editWaypoint(point)
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: childrenRect.height
            spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "toggleRecording"
                visible: !dialog.confirmDiscard && dialog.recorder !== null
                         && (dialog.canStart || dialog.recorder.state === TrackRecorder.Recording)
                text: !dialog.recorder || dialog.recorder.state === TrackRecorder.Idle
                      ? qsTr("Start") : (dialog.recorder.state === TrackRecorder.Recording
                          ? qsTr("Pause") : qsTr("Resume"))
                onClicked: {
                    if (dialog.recorder.state === TrackRecorder.Recording)
                        dialog.recorder.pause()
                    else
                        dialog.recorder.start()
                }
            }
            QQC.Button {
                objectName: "saveRecording"
                visible: !dialog.confirmDiscard && dialog.recorder !== null
                         && dialog.recorder.state !== TrackRecorder.Idle
                enabled: dialog.recorder !== null && dialog.recorder.canSave
                text: qsTr("Finish and save")
                onClicked: {
                    if (dialog.recorder.finish())
                        dialog.close()
                }
            }
            QQC.Button {
                objectName: "nextRecordingSegment"
                visible: !dialog.confirmDiscard && dialog.recorder !== null
                         && dialog.recorder.state !== TrackRecorder.Idle
                enabled: dialog.recorder !== null && dialog.recorder.pointCount > 0 && !dialog.recorder.segmentPending
                text: qsTr("Start new segment")
                onClicked: dialog.recorder.startNewSegment()
            }
            QQC.Button {
                objectName: "continueRecording"
                visible: dialog.canStart && !dialog.confirmDiscard && dialog.recorder !== null
                         && dialog.recorder.state === TrackRecorder.Recording
                enabled: dialog.recorder !== null && dialog.recorder.canSave
                text: qsTr("Save and continue")
                onClicked: dialog.recorder.saveAndContinue()
            }
            QQC.Button {
                objectName: "recordingOptions"
                visible: !dialog.confirmDiscard && dialog.recorder !== null
                text: qsTr("Settings")
                onClicked: options.open()
            }
            QQC.Button {
                objectName: "liveMonitoringOptions"
                visible: !dialog.confirmDiscard && dialog.canStart && dialog.liveMonitoring !== null
                text: qsTr("Live monitoring")
                onClicked: liveOptions.open()
            }
            QQC.Button {
                visible: dialog.confirmDiscard || (dialog.recorder !== null
                         && dialog.recorder.state !== TrackRecorder.Idle)
                text: dialog.confirmDiscard ? qsTr("Discard recording") : qsTr("Discard…")
                onClicked: {
                    if (!dialog.confirmDiscard) {
                        dialog.confirmDiscard = true
                    } else {
                        dialog.recorder.discard()
                        dialog.confirmDiscard = false
                        if (!dialog.recorder.error.length)
                            dialog.close()
                    }
                }
            }
            QQC.Button {
                visible: dialog.confirmDiscard
                text: qsTr("Keep recording")
                onClicked: dialog.confirmDiscard = false
            }
        }
    }

    component RecordingChoice: QQC.ComboBox {
        id: choice
        required property var values
        required property var formatValue
        textRole: "label"
        valueRole: "value"
        model: values.map(value => ({value: value, label: choice.formatValue(value)}))
        Layout.fillWidth: true

        function selectValue(value: int) {
            currentIndex = indexOfValue(value)
        }
    }

    TrackActivityDialog {
        id: activityPicker
        catalog: dialog.recorder?.activityOptions() ?? []
        currentActivity: options.selectedActivity
        onChosen: activity => {
            options.selectedActivity = activity
            close()
        }
    }

    LiveMonitoringDialog {
        id: liveOptions
        parent: dialog.parent
        width: dialog.width
        monitoring: dialog.liveMonitoring
    }

    QQC.Dialog {
        id: options
        objectName: "recordingOptionsDialog"
        parent: dialog.parent
        anchors.centerIn: parent
        width: dialog.width
        modal: true
        title: qsTr("Recording settings")
        property string selectedActivity
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.Dialog.Cancel
            QQC.Button {
                objectName: "applyRecordingOptions"
                text: qsTr("Apply")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
        onAboutToShow: {
            interval.selectValue(dialog.recorder.interval)
            minimumDistance.selectValue(dialog.recorder.minimumDistance)
            accuracy.selectValue(dialog.recorder.maximumAccuracy)
            speed.selectValue(dialog.recorder.minimumSpeed)
            selectedActivity = dialog.recorder.activity
        }
        onAccepted: {
            if (dialog.recorder.setOptions(interval.currentValue, minimumDistance.currentValue,
                                           accuracy.currentValue, speed.currentValue))
                dialog.recorder.setActivity(selectedActivity)
        }
        contentItem: ColumnLayout {
            QQC.Label { text: qsTr("Recording interval") }
            RecordingChoice {
                id: interval
                objectName: "recordingInterval"
                Accessible.name: qsTr("Recording interval")
                values: [0, 1, 2, 3, 5, 10, 15, 20, 30, 60, 90, 120, 180, 300]
                formatValue: value => value === 0 ? qsTr("Continuously")
                    : value > 90 ? qsTr("%1 min").arg(value / 60) : qsTr("%1 s").arg(value)
            }
            QQC.Label { text: qsTr("Minimum distance") }
            RecordingChoice {
                id: minimumDistance
                Accessible.name: qsTr("Minimum distance")
                values: [0, 2, 5, 10, 20, 30, 50]
                formatValue: value => value === 0 ? qsTr("Off") : UnitFormatter.distance(value,
                    dialog.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
            }
            QQC.Label { text: qsTr("Required GPS accuracy") }
            RecordingChoice {
                id: accuracy
                Accessible.name: qsTr("Required GPS accuracy")
                values: [0, 1, 2, 5, 10, 15, 20, 50, 100]
                formatValue: value => value === 0 ? qsTr("Off") : UnitFormatter.distance(value,
                    dialog.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
            }
            QQC.Label { text: qsTr("Minimum speed") }
            RecordingChoice {
                id: speed
                Accessible.name: qsTr("Minimum speed")
                values: [0, -1, 1, 2, 3, 4, 5, 6, 7]
                formatValue: value => value === 0 ? qsTr("Off")
                    : value < 0 ? qsTr("When moving") : UnitFormatter.speed(value / 3.6,
                        dialog.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour, true)
            }
            QQC.Label { text: qsTr("Preselected activity") }
            QQC.Button {
                objectName: "recordingActivity"
                Layout.fillWidth: true
                text: activityPicker.catalog.find(entry => entry.id === options.selectedActivity)?.label
                      ?? qsTr("None")
                Accessible.name: qsTr("Preselected activity: %1").arg(text)
                onClicked: activityPicker.open()
            }
        }
    }
}
