pragma ComponentBehavior: Bound
pragma Translator: "TrackOverviewPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "TrackDuration.js" as TrackDuration

QtObject {
    id: workflow
    readonly property var durationFormats: [qsTr("%1 h %2 min"), qsTr("%1 min %2 s"), qsTr("%1 s")]
    required property Tracks tracks
    required property int trackRow
    required property int distanceUnit
    required property bool mapAvailable
    required property real pageWidth
    required property real pageHeight
    property string segmentError: ""
    property var trackIntervals: tracks.intervals(trackRow)
    signal intervalChosen(point location, string title, string description)

    function refresh() { trackIntervals = tracks.intervals(trackRow) }
    function split(choice) {
        splitDialog.segmentChoice = choice
        splitDialog.open()
    }
    function showIntervals() {
        intervalsDialog.forSegment = false
        intervalsDialog.open()
    }

    property QtObject splitDialog: QQC.Dialog {
        id: splitDialog
        objectName: "trackSplitDialog"
        title: qsTr("Split interval")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(workflow.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, workflow.pageHeight - 2 * Kirigami.Units.largeSpacing)
        modal: true
        property var saved: ({})
        property var segmentChoice: null
        onAboutToShow: {
            saved = workflow.tracks.splitOptions(workflow.trackRow)
            splitType.currentIndex = Math.max(0, splitType.indexOfValue(saved.type ?? "no_split"))
            splitInterval.currentIndex = Math.max(0, splitInterval.indexOfValue(saved.interval ?? 0))
        }

        contentItem: QQC.ScrollView {
          clip: true
          contentWidth: availableWidth
          ColumnLayout {
            width: parent.width
            QQC.Label { text: qsTr("Split by") }
            QQC.ComboBox {
                id: splitType
                objectName: "trackSplitType"
                Layout.fillWidth: true
                Accessible.name: qsTr("Split by")
                textRole: "name"
                valueRole: "value"
                model: [
                    { name: qsTr("No split"), value: "no_split" },
                    { name: qsTr("Distance"), value: "distance" },
                     { name: qsTr("Time"), value: "time" },
                     { name: qsTr("Uphill and downhill"), value: "uphill_downhill" }
                ]
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "trackSplitType-" + modelData.value
                    width: splitType.width
                    text: modelData.name
                }
                onActivated: splitInterval.currentIndex = 0
            }
            QQC.Label {
                visible: splitInterval.visible
                text: qsTr("Interval")
            }
            QQC.ComboBox {
                id: splitInterval
                objectName: "trackSplitInterval"
                Layout.fillWidth: true
                Accessible.name: splitType.currentValue === "distance" ? qsTr("Distance interval")
                    : splitType.currentValue === "time" ? qsTr("Time interval") : qsTr("Interval")
                 visible: splitType.currentValue === "distance" || splitType.currentValue === "time"
                textRole: "name"
                valueRole: "value"
                model: {
                    if (!visible)
                        return []
                    const byDistance = splitType.currentValue === "distance"
                    const values = byDistance ? Array.from(UnitFormatter.trackDistanceIntervals(workflow.distanceUnit))
                        : [15, 30, 60, 120, 150, 300, 600, 900, 1800, 3600]
                    const saved = splitDialog.saved
                    if (saved.type === splitType.currentValue && !values.includes(saved.interval)) {
                        values.push(saved.interval)
                        values.sort((a, b) => a - b)
                    }
                    return values.map(value => ({
                        name: byDistance ? UnitFormatter.distance(value, workflow.distanceUnit)
                            : TrackDuration.format(workflow.durationFormats, value),
                        value: value
                    }))
                }
            }
            Kirigami.InlineMessage {
                objectName: "trackSplitError"
                Layout.fillWidth: true
                visible: workflow.tracks.error.length > 0
                text: workflow.tracks.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
          }
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelTrackSplit"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "saveTrackSplit"
                text: qsTr("Apply")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                enabled: !splitDialog.segmentChoice || splitType.currentValue !== "no_split"
                onClicked: {
                    const interval = splitInterval.visible ? splitInterval.currentValue : 0
                    if (splitDialog.segmentChoice) {
                        const result = workflow.tracks.segmentIntervals(workflow.trackRow, splitDialog.segmentChoice,
                                                                   splitType.currentValue, interval)
                        splitDialog.close()
                        if (result.rows !== undefined) {
                            workflow.segmentError = ""
                            intervalsDialog.segmentResults = result
                            intervalsDialog.forSegment = true
                            intervalsDialog.open()
                        } else {
                            workflow.segmentError = qsTr("The track has changed. Reopen it to analyze this segment.")
                        }
                    } else if (workflow.tracks.setSplitOptions(workflow.trackRow, splitType.currentValue, interval)) {
                        workflow.trackIntervals = workflow.tracks.intervals(workflow.trackRow)
                        splitDialog.close()
                    }
                }
            }
        }
    }

    property QtObject intervalsDialog: QQC.Dialog {
        id: intervalsDialog
        objectName: "trackIntervalsDialog"
        title: qsTr("Track intervals")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(workflow.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        standardButtons: QQC.Dialog.Close
        property bool forSegment: false
        property var segmentResults: ({})

        contentItem: ListView {
            id: intervalList
            implicitHeight: Math.min(contentHeight, workflow.pageHeight / 2)
            clip: true
            model: (intervalsDialog.forSegment ? intervalsDialog.segmentResults.rows : workflow.trackIntervals.rows) ?? []
            header: Kirigami.InlineMessage {
                width: intervalList.width
                visible: (intervalsDialog.forSegment ? intervalsDialog.segmentResults.truncated : workflow.trackIntervals.truncated) ?? false
                height: visible ? implicitHeight : 0
                type: Kirigami.MessageType.Warning
                text: qsTr("Only the first %1 intervals are shown.").arg(intervalList.count)
            }
            delegate: Item {
                id: intervalRow
                required property int index
                required property var modelData
                readonly property string title: modelData.title ?? qsTr("Interval %1").arg(index + 1)
                readonly property string details: {
                    const parts = [UnitFormatter.distance(modelData.distance, workflow.distanceUnit)]
                    if (modelData.time > 0)
                        parts.push(TrackDuration.format(workflow.durationFormats, modelData.time))
                    if (modelData.grade !== undefined)
                        parts.push(qsTr("%1%").arg(Number(modelData.grade).toLocaleString(Qt.locale(), 'f', 1)))
                    return parts.join(qsTr(" · "))
                }
                width: intervalList.width
                implicitHeight: control.implicitHeight
                height: implicitHeight
                Loader {
                    id: control
                    width: parent.width
                    sourceComponent: workflow.mapAvailable ? mapAction : resultText
                }
                component ResultLabel: QQC.Label {
                    objectName: "trackInterval-" + intervalRow.index
                    text: qsTr("%1: %2").arg(intervalRow.title).arg(intervalRow.details)
                    wrapMode: Text.Wrap
                }
                Component {
                    id: resultText
                    ResultLabel {
                        padding: Kirigami.Units.largeSpacing
                    }
                }
                Component {
                    id: mapAction
                    QQC.ItemDelegate {
                        objectName: "trackInterval-" + intervalRow.index
                        text: qsTr("%1: %2").arg(intervalRow.title).arg(intervalRow.details)
                        onClicked: {
                            intervalsDialog.close()
                            workflow.intervalChosen(intervalRow.modelData.start, intervalRow.title, intervalRow.details)
                        }
                    }
                }
            }
        }
    }

}
