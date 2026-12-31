pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "TrackDuration.js" as TrackDuration
import "FocusVisibility.js" as FocusVisibility

QQC.Dialog {
    id: dialog
    readonly property var durationFormats: [qsTr("%1 h %2 min"), qsTr("%1 min %2 s"), qsTr("%1 s")]
    objectName: "recordingDialog"

    required property TrackRecorder recorder
    property LiveMonitoring liveMonitoring
    property bool canStart: true
    property ApplicationProfiles profiles
    property bool confirmDiscard: false
    property bool intervalExpanded: false
    readonly property bool startSheet: parent.width < Kirigami.Units.gridUnit * 36
        && canStart && recorder?.state === TrackRecorder.Idle
    readonly property var intervalValues: [0, 1, 2, 3, 5, 10, 15, 20, 30, 60, 90, 120, 180, 300]

    signal editWaypoint(var waypoint)

    parent: QQC.Overlay.overlay
    margins: startSheet ? 0 : -1
    width: startSheet ? parent.width
        : Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, parent.height)
    x: (parent.width - width) / 2
    y: startSheet ? parent.height - height : (parent.height - height) / 2
    modal: true
    title: qsTr("Trip recording")
    onClosed: {
        confirmDiscard = false
        intervalExpanded = false
    }

    function intervalText(seconds: int): string {
        return seconds === 0 ? qsTr("Continuously")
            : seconds > 90 ? qsTr("%1 min").arg(seconds / 60) : qsTr("%1 s").arg(seconds)
    }

    footer: Loader {
        sourceComponent: dialog.startSheet ? startActions : closeActions
    }

    Component {
        id: startActions
        RowLayout {
            QQC.Button {
                objectName: "cancelRecordingStart"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }
            QQC.Button {
                objectName: "toggleRecording"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                text: qsTr("Start")
                highlighted: true
                onClicked: dialog.recorder.start()
            }
            QQC.Button {
                objectName: "recordingOptions"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                text: qsTr("Settings")
                onClicked: options.open()
            }
        }
    }

    Component {
        id: closeActions
        QQC.DialogButtonBox {
            standardButtons: QQC.Dialog.Close
            onRejected: dialog.reject()
        }
    }

    contentItem: Flickable {
        id: recordingScroll
        objectName: "recordingDialogScroll"
        contentWidth: width
        contentHeight: recordingContent.implicitHeight
        implicitHeight: contentHeight
        implicitWidth: recordingContent.implicitWidth
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        QQC.ScrollBar.vertical: QQC.ScrollBar {}
    }

    ColumnLayout {
        id: recordingContent
        parent: recordingScroll.contentItem
        width: recordingScroll.width

        QQC.SwitchDelegate {
            id: showOnMap
            objectName: "showRecordingOnMap"
            Layout.fillWidth: true
            Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
            visible: dialog.startSheet
            text: qsTr("Show on map")
            checked: dialog.recorder?.shown ?? false
            Rectangle {
                parent: showOnMap.indicator
                anchors.fill: parent
                radius: height / 2
                color: "transparent"
                border.color: showOnMap.palette.buttonText
                visible: showOnMap.enabled && !showOnMap.checked
                Accessible.ignored: true
            }
            onToggled: {
                dialog.recorder.shown = checked
                checked = Qt.binding(() => dialog.recorder.shown)
            }
        }
        Kirigami.Separator {
            Layout.fillWidth: true
            visible: dialog.startSheet
        }
        QQC.ItemDelegate {
            objectName: "expandRecordingInterval"
            Layout.fillWidth: true
            Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
            visible: dialog.startSheet
            text: qsTr("Logging interval: %1").arg(dialog.intervalText(dialog.recorder?.interval ?? 0))
            Accessible.description: dialog.intervalExpanded ? qsTr("Expanded") : qsTr("Collapsed")
            icon.name: dialog.intervalExpanded ? "go-up" : "go-down"
            onClicked: dialog.intervalExpanded = !dialog.intervalExpanded
        }
        QQC.Slider {
            objectName: "startRecordingInterval"
            Layout.fillWidth: true
            visible: dialog.startSheet && dialog.intervalExpanded
            from: 0
            to: dialog.intervalValues.length - 1
            stepSize: 1
            snapMode: QQC.Slider.SnapAlways
            value: dialog.intervalValues.findIndex(seconds => seconds >= (dialog.recorder?.interval ?? 0))
            Accessible.name: qsTr("Logging interval")
            Accessible.description: dialog.intervalText(dialog.intervalValues[Math.round(value)])
            onMoved: dialog.recorder.setOptions(dialog.intervalValues[Math.round(value)],
                dialog.recorder.minimumDistance, dialog.recorder.maximumAccuracy, dialog.recorder.minimumSpeed)
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: dialog.startSheet && dialog.intervalExpanded
            text: qsTr("The logging interval sets how often osmlin requests the current position.")
            wrapMode: Text.Wrap
        }
        QQC.Label {
            objectName: "recordingStatus"
            Layout.fillWidth: true
            visible: !dialog.startSheet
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
                text: TrackDuration.format(dialog.durationFormats, dialog.recorder ? dialog.recorder.duration : 0)
            }
            QQC.Label {
                objectName: "recordingPointCount"
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: {
                    if (dialog.recorder?.segmentPending)
                        return qsTr("Next fix starts a new segment")
                    const count = dialog.recorder?.pointCount ?? 0
                    return count === 1 ? qsTr("1 point recorded") : qsTr("%Ln points recorded", "", count)
                }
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
                objectName: dialog.startSheet ? "" : "toggleRecording"
                visible: !dialog.startSheet && !dialog.confirmDiscard && dialog.recorder !== null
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
                objectName: dialog.startSheet ? "" : "recordingOptions"
                visible: !dialog.startSheet && !dialog.confirmDiscard && dialog.recorder !== null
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
        required property Item label
        textRole: "label"
        valueRole: "value"
        model: values.map(value => ({value: value, label: choice.formatValue(value)}))
        Layout.fillWidth: true
        onActiveFocusChanged: FocusVisibility.reveal(settingsScroll, choice, label)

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
        monitoring: dialog.liveMonitoring
    }

    QQC.Dialog {
        id: options
        objectName: "recordingOptionsDialog"
        parent: dialog.parent
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        width: Math.min(dialog.width, parent.width - Kirigami.Units.largeSpacing * 2)
        height: Math.min(implicitHeight, parent.height - Kirigami.Units.largeSpacing * 2)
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
        contentItem: Flickable {
            id: settingsScroll
            objectName: "recordingSettingsScroll"
            contentWidth: width
            contentHeight: settingsRows.implicitHeight
            implicitHeight: contentHeight
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            interactive: contentHeight > height
            clip: true
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
        }
        ColumnLayout {
            id: settingsRows
            parent: settingsScroll.contentItem
            width: settingsScroll.width
            QQC.Label { id: intervalLabel; text: qsTr("Recording interval") }
            RecordingChoice {
                id: interval
                objectName: "recordingInterval"
                label: intervalLabel
                Accessible.name: qsTr("Recording interval")
                values: dialog.intervalValues
                formatValue: value => dialog.intervalText(value)
            }
            QQC.Label { id: distanceLabel; text: qsTr("Minimum distance") }
            RecordingChoice {
                id: minimumDistance
                label: distanceLabel
                Accessible.name: qsTr("Minimum distance")
                values: [0, 2, 5, 10, 20, 30, 50]
                formatValue: value => value === 0 ? qsTr("Off") : UnitFormatter.distance(value,
                    dialog.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
            }
            QQC.Label { id: accuracyLabel; text: qsTr("Required GPS accuracy") }
            RecordingChoice {
                id: accuracy
                label: accuracyLabel
                Accessible.name: qsTr("Required GPS accuracy")
                values: [0, 1, 2, 5, 10, 15, 20, 50, 100]
                formatValue: value => value === 0 ? qsTr("Off") : UnitFormatter.distance(value,
                    dialog.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
            }
            QQC.Label { id: speedLabel; objectName: "recordingSpeedLabel"; text: qsTr("Minimum speed") }
            RecordingChoice {
                id: speed
                objectName: "recordingMinimumSpeed"
                label: speedLabel
                Accessible.name: qsTr("Minimum speed")
                values: [0, -1, 1, 2, 3, 4, 5, 6, 7]
                formatValue: value => value === 0 ? qsTr("Off")
                    : value < 0 ? qsTr("When moving") : UnitFormatter.speed(value / 3.6,
                        dialog.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour, true)
            }
            QQC.Label { id: activityLabel; text: qsTr("Preselected activity") }
            QQC.Button {
                id: activityButton
                objectName: "recordingActivity"
                Layout.fillWidth: true
                text: activityPicker.catalog.find(entry => entry.id === options.selectedActivity)?.label
                      ?? qsTr("None")
                Accessible.name: qsTr("Preselected activity: %1").arg(text)
                onActiveFocusChanged: FocusVisibility.reveal(settingsScroll, activityButton, activityLabel)
                onClicked: activityPicker.open()
            }
        }
    }
}
