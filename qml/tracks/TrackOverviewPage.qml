pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "trackOverviewPage"

    required property Tracks tracks
    property OsmGpxUpload osmGpxUpload
    property ApplicationProfiles profiles
    required property int trackRow
    required property bool mapAvailable
    required property bool navigationActive
    property int overviewRevision: 0
    property string segmentError: ""
    readonly property var overview: {
        overviewRevision
        return tracks.overview(trackRow)
    }
    readonly property int distanceUnit: profiles?.distanceUnit ?? UnitFormatter.KilometersMeters
    property var trackIntervals: tracks.intervals(trackRow)
    readonly property var waypointGroups: {
        overviewRevision
        return tracks.waypointGroups(trackRow)
    }
    signal closeRequested
    signal showOnMap
    signal analysisRequested(var analysis)
    signal directionsRequested(int segment, int route)
    signal editRequested(int segment, int route)
    signal waypointChosen(string fileName, var waypoint)
    signal intervalChosen(point location, string title, string description)

    function durationText(seconds: real): string {
        const total = Math.round(seconds)
        const hours = Math.floor(total / 3600)
        const minutes = Math.floor(total % 3600 / 60)
        return hours > 0 ? qsTr("%1 h %2 min").arg(hours).arg(minutes)
            : minutes > 0 ? qsTr("%1 min %2 s").arg(minutes).arg(total % 60)
            : qsTr("%1 s").arg(total)
    }

    function selectPath(segment: int, route: int) {
        if (navigationActive) {
            replaceNavigation.segment = segment
            replaceNavigation.route = route
            replaceNavigation.open()
        } else {
            directionsRequested(segment, route)
        }
    }

    actions: [
        Kirigami.Action {
            objectName: "closeTrackOverviewAction"
            text: qsTr("Back to tracks")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            objectName: "renameTrackAction"
            text: qsTr("Rename")
            icon.name: "document-edit"
            onTriggered: renameDialog.open()
        },
        Kirigami.Action {
            objectName: "changeTrackFolderAction"
            text: qsTr("Change folder")
            icon.name: "folder-move"
            onTriggered: moveDialog.open()
        },
        Kirigami.Action {
            objectName: "editTrackGeometryAction"
            text: qsTr("Edit track")
            icon.name: "draw-polyline"
            enabled: page.mapAvailable && !page.navigationActive
            onTriggered: page.editRequested(-1, -1)
        },
        Kirigami.Action {
            objectName: "uploadTrackToOsmAction"
            text: qsTr("Upload to OpenStreetMap…")
            icon.name: "document-send"
            visible: page.osmGpxUpload?.account.available ?? false
            onTriggered: uploadDialog.choose([page.tracks.fileName(page.trackRow)])
        },
        Kirigami.Action {
            objectName: "deleteTrackAction"
            text: qsTr("Delete")
            icon.name: "edit-delete"
            onTriggered: deleteDialog.open()
        }
    ]

    OsmGpxUploadDialog {
        id: uploadDialog
        uploader: page.osmGpxUpload
    }

    QQC.Dialog {
        id: moveDialog
        objectName: "changeTrackFolderDialog"
        property string moveError: ""
        property string conflictFile: ""
        property string moveDestination: ""
        property string movedFile: ""
        title: conflictFile ? qsTr("Track already exists") : qsTr("Change folder")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        standardButtons: conflictFile ? QQC.Dialog.NoButton : QQC.Dialog.Cancel
        closePolicy: conflictFile ? QQC.Popup.NoAutoClose : QQC.Popup.CloseOnEscape
        onAboutToShow: {
            moveError = ""
            conflictFile = ""
            const file = page.tracks.fileName(page.trackRow)
            const slash = file.lastIndexOf("/")
            const folder = slash < 0 ? "" : file.substring(0, slash)
            destination.currentIndex = Math.max(0, destination.indexOfValue(folder))
        }
        function executeMove(file: string, resolution: int) {
            movedFile = ""
            if (page.tracks.moveTrack(file, moveDestination, resolution)) {
                if (movedFile)
                    page.trackRow = page.tracks.rowForFile(movedFile)
                ++page.overviewRevision
                close()
            } else {
                conflictFile = ""
                moveError = page.tracks.error
            }
        }
        Connections {
            target: page.tracks
            function onTracksRelocated(paths) {
                moveDialog.movedFile = paths[moveDialog.conflictFile] ?? ""
            }
        }
        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: destination
                objectName: "overviewTrackDestination"
                Layout.fillWidth: true
                visible: !moveDialog.conflictFile
                Accessible.name: qsTr("Destination")
                textRole: "label"
                valueRole: "path"
                model: [{ path: "", label: qsTr("Tracks") }].concat(
                    (page.tracks.folders ?? []).map(path => ({ path: path, label: path })))
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: !!moveDialog.conflictFile
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("%1 already exists in the destination. Replace it or keep both files?")
                    .arg(moveDialog.conflictFile.split("/").pop())
            }
            Kirigami.InlineMessage {
                objectName: "overviewTrackMoveError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                visible: moveDialog.moveError.length > 0
                text: moveDialog.moveError
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "confirmOverviewTrackMove"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Move")
                visible: !moveDialog.conflictFile
                onClicked: {
                    const file = page.tracks.fileName(page.trackRow)
                    moveDialog.moveDestination = destination.currentValue
                    moveDialog.moveError = ""
                    moveDialog.conflictFile = file
                    if (!page.tracks.hasMoveConflict(file, moveDialog.moveDestination))
                        moveDialog.executeMove(file, Tracks.RefuseConflict)
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                visible: !!moveDialog.conflictFile
                QQC.Button {
                    objectName: "cancelOverviewTrackConflict"
                    text: qsTr("Cancel")
                    onClicked: moveDialog.close()
                }
                QQC.Button {
                    objectName: "duplicateOverviewTrackMove"
                    text: qsTr("Keep both")
                    onClicked: moveDialog.executeMove(moveDialog.conflictFile, Tracks.DuplicateTrack)
                }
                QQC.Button {
                    objectName: "replaceOverviewTrackMove"
                    text: qsTr("Replace")
                    onClicked: moveDialog.executeMove(moveDialog.conflictFile, Tracks.ReplaceTrack)
                }
            }
        }
    }

    TrackGpsFilterDialog {
        id: gpsFilterDialog
        tracks: page.tracks
    }

    TrackActivityDialog {
        id: activityDialog
        catalog: page.tracks.activityOptions()
        onChosen: activity => {
            if (page.tracks.setActivity(page.tracks.fileName(page.trackRow), activity)) {
                ++page.overviewRevision
                close()
            } else {
                error = page.tracks.error
            }
        }
    }

    QQC.Dialog {
        id: waypointGroupDialog
        objectName: "waypointGroupBatchDialog"
        property string group: ""
        title: qsTr("Edit waypoint group")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        onAboutToShow: {
            groupName.text = group
            groupColor.text = ""
            groupIcon.text = ""
            groupBackground.text = ""
            updateGroupPoints.checked = true
        }
        contentItem: ColumnLayout {
            QQC.Label { text: qsTr("Move waypoints to group") }
            QQC.TextField { id: groupName; objectName: "waypointGroupName"; Layout.fillWidth: true; Accessible.name: qsTr("Waypoint group name") }
            QQC.Label { text: qsTr("Appearance (leave blank to keep)") }
            QQC.TextField { id: groupColor; objectName: "waypointGroupColor"; Layout.fillWidth: true; placeholderText: qsTr("Color, e.g. #e6a530"); Accessible.name: qsTr("Waypoint color, leave blank to keep") }
            QQC.TextField { id: groupIcon; objectName: "waypointGroupIcon"; Layout.fillWidth: true; placeholderText: qsTr("Icon"); Accessible.name: qsTr("Waypoint icon, leave blank to keep") }
            QQC.TextField { id: groupBackground; objectName: "waypointGroupBackground"; Layout.fillWidth: true; placeholderText: qsTr("Background"); Accessible.name: qsTr("Waypoint background, leave blank to keep") }
            QQC.CheckBox {
                id: updateGroupPoints
                objectName: "updateWaypointGroupPoints"
                Layout.fillWidth: true
                text: qsTr("Apply appearance to existing waypoints")
                checked: true
            }
            Kirigami.InlineMessage {
                objectName: "waypointGroupError"
                Layout.fillWidth: true
                visible: page.tracks.error.length > 0
                text: page.tracks.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "applyWaypointGroupBatch"
                text: qsTr("Apply")
                onClicked: {
                    const changes = { category: groupName.text }
                    if (groupColor.text.length) changes.color = groupColor.text
                    if (groupIcon.text.length) changes.icon = groupIcon.text
                    if (groupBackground.text.length) changes.background = groupBackground.text
                    changes.updatePointsAppearance = updateGroupPoints.checked
                    if (page.tracks.updateWaypointGroup(page.tracks.fileName(page.trackRow), waypointGroupDialog.group, changes)) {
                        ++page.overviewRevision
                        waypointGroupDialog.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: appearanceDialog
        property string unsupportedColoring: ""
        property bool coloringChanged: false
        title: qsTr("Track appearance")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        onAboutToShow: {
            const appearance = page.tracks.appearance(page.trackRow)
            trackArrows.checked = appearance.showArrows ?? false
            trackLineStyle.currentIndex = Math.max(0, trackLineStyle.indexOfValue(appearance.lineStyle ?? "solid"))
            trackEndpoints.checked = appearance.showStartFinish ?? true
            track3d.currentIndex = Math.max(0, track3d.indexOfValue(appearance.visualization ?? ""))
            track3dLine.currentIndex = Math.max(0, track3dLine.indexOfValue(appearance.linePosition ?? "top"))
            track3dWall.currentIndex = Math.max(0, track3dWall.indexOfValue(appearance.wallColor ?? "none"))
            track3dHeight.value = appearance.fixedHeight ?? 1000
            track3dScale.value = Math.round((appearance.exaggeration ?? 1) * 10)
            trackColoring.currentIndex = Math.max(0, trackColoring.indexOfValue(appearance.coloring ?? ""))
            trackPalette.currentIndex = Math.max(0, trackPalette.indexOfValue(appearance.gradientPalette ?? ""))
            appearanceDialog.unsupportedColoring = appearance.unsupportedColoring ?? ""
            appearanceDialog.coloringChanged = false
            trackColor.currentIndex = Math.max(0, trackColor.indexOfValue(appearance.color ?? ""))
            const width = appearance.width ?? ""
            const preset = trackWidth.indexOfValue(width)
            trackWidth.currentIndex = preset >= 0 ? preset : trackWidth.count - 1
            customWidth.value = preset >= 0 ? 6 : Number(width)
        }

        contentItem: QQC.ScrollView {
          objectName: "trackAppearanceScroll"
          implicitHeight: Math.min(page.height * 0.72, appearanceContent.implicitHeight)
          clip: true
          ColumnLayout {
            id: appearanceContent
            width: parent.width
            QQC.Label { text: qsTr("Coloring") }
            Kirigami.InlineMessage {
                objectName: "unsupportedTrackColoring"
                Layout.fillWidth: true
                visible: appearanceDialog.unsupportedColoring.length > 0 && !appearanceDialog.coloringChanged
                text: qsTr("This track uses an unsupported route-info coloring. It will be retained unless you choose another coloring.")
                type: Kirigami.MessageType.Warning
            }
            QQC.ComboBox {
                id: trackColoring
                objectName: "trackColoring"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track coloring")
                textRole: "name"
                valueRole: "value"
                model: [
                    { name: qsTr("Solid color"), value: "" },
                    { name: qsTr("Speed"), value: "speed" },
                    { name: qsTr("Elevation"), value: "elevation" },
                    { name: qsTr("Slope"), value: "slope" },
                    { name: qsTr("Surface"), value: "routeInfo_surface" },
                    { name: qsTr("Road type"), value: "routeInfo_roadClass" },
                    { name: qsTr("Smoothness"), value: "routeInfo_smoothness" },
                    { name: qsTr("Surface firmness"), value: "routeInfo_tracktype" },
                    { name: qsTr("Winter and ice roads"), value: "routeInfo_winter_ice_road" }
                ]
                onActivated: {
                    appearanceDialog.coloringChanged = true
                    if (currentValue !== "")
                        trackLineStyle.currentIndex = 0
                }
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "trackColoring-" + modelData.value
                    width: trackColoring.width
                    text: modelData.name
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: trackColoring.currentValue === "speed"
                wrapMode: Text.WordWrap
                text: qsTr("Speed is colored green to red. Points without speed are gray.")
            }
            QQC.Label {
                visible: trackPalette.visible
                text: qsTr("Gradient palette")
            }
            QQC.ComboBox {
                id: trackPalette
                objectName: "trackGradientPalette"
                Layout.fillWidth: true
                visible: trackColoring.currentValue === "speed" || trackColoring.currentValue === "elevation"
                    || trackColoring.currentValue === "slope"
                Accessible.name: qsTr("Track gradient palette")
                textRole: "name"
                valueRole: "value"
                model: page.tracks.gradientPalettes(trackColoring.currentValue ?? "")
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "trackGradientPalette-" + modelData.value
                    width: trackPalette.width
                    text: modelData.name
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: trackColoring.currentValue === "elevation"
                wrapMode: Text.WordWrap
                text: qsTr("Elevation is colored green to red. Points without elevation are gray.")
            }
            QQC.Label { text: qsTr("Color") }
            QQC.ComboBox {
                id: trackColor
                objectName: "trackColor"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track color")
                textRole: "name"
                valueRole: "value"
                // The default solid palette from OsmAnd's DefaultColors.
                model: [
                    { name: qsTr("Original"), value: "" },
                    { name: qsTr("Dark yellow"), value: "#eecc22" },
                    { name: qsTr("Red"), value: "#d00d0d" },
                    { name: qsTr("Orange"), value: "#ff5020" },
                    { name: qsTr("Yellow"), value: "#eeee10" },
                    { name: qsTr("Light green"), value: "#88e030" },
                    { name: qsTr("Green"), value: "#00842b" },
                    { name: qsTr("Light blue"), value: "#10c0f0" },
                    { name: qsTr("Blue"), value: "#1010a0" },
                    { name: qsTr("Purple"), value: "#a71de1" },
                    { name: qsTr("Pink"), value: "#e044bb" },
                    { name: qsTr("Brown"), value: "#8e2512" },
                    { name: qsTr("Black"), value: "#000001" }
                ]
            }
            QQC.Label { text: qsTr("Width") }
            QQC.ComboBox {
                id: trackWidth
                objectName: "trackWidth"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track width")
                textRole: "name"
                valueRole: "value"
                model: [
                    { name: qsTr("Original"), value: "" },
                    { name: qsTr("Thin"), value: "thin" },
                    { name: qsTr("Medium"), value: "medium" },
                    { name: qsTr("Bold"), value: "bold" },
                    { name: qsTr("Custom"), value: "custom" }
                ]
            }
            QQC.SpinBox {
                id: customWidth
                objectName: "customTrackWidth"
                Layout.fillWidth: true
                Accessible.name: qsTr("Custom track width")
                visible: trackWidth.currentValue === "custom"
                from: 1
                to: 24
                editable: true
            }
            QQC.ComboBox {
                id: trackLineStyle
                objectName: "trackLineStyle"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track line style")
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Line: Solid"), value: "solid" },
                    { name: qsTr("Line: Dashed"), value: "dashed" },
                    { name: qsTr("Line: Dotted"), value: "dotted" }
                ]
                onActivated: {
                    if (currentValue !== "solid")
                        trackColoring.currentIndex = 0
                }
            }
            QQC.CheckBox {
                id: trackArrows
                objectName: "trackShowArrows"
                text: qsTr("Direction arrows")
            }
            QQC.CheckBox {
                id: trackEndpoints
                objectName: "trackShowStartFinish"
                text: qsTr("Start and finish icons")
            }
            QQC.ComboBox {
                id: track3d
                objectName: "track3dVisualization"
                Accessible.name: qsTr("Track 3D visualization")
                Layout.fillWidth: true
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "track3dVisualization-" + modelData.value
                    width: track3d.width
                    text: modelData.name
                }
                model: [
                    { name: qsTr("3D: None"), value: "" },
                    { name: qsTr("3D: Altitude"), value: "altitude" },
                    { name: qsTr("3D: Speed"), value: "speed" },
                    { name: qsTr("3D: Heart rate"), value: "heart_rate" },
                    { name: qsTr("3D: Bicycle cadence"), value: "cadence" },
                    { name: qsTr("3D: Bicycle power"), value: "power" },
                    { name: qsTr("3D: Temperature"), value: "temperature" },
                    { name: qsTr("3D: Sensor speed"), value: "sensor_speed" },
                    { name: qsTr("3D: Fixed height"), value: "fixed_height" }
                ]
            }
            QQC.ComboBox {
                id: track3dLine
                objectName: "track3dLine"
                Accessible.name: qsTr("Track 3D line position")
                Layout.fillWidth: true
                visible: track3d.currentValue !== ""
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Line: Top"), value: "top" },
                    { name: qsTr("Line: Bottom"), value: "bottom" },
                    { name: qsTr("Line: Top and bottom"), value: "top_bottom" }
                ]
            }
            QQC.ComboBox {
                id: track3dWall
                objectName: "track3dWall"
                Accessible.name: qsTr("Track 3D wall color")
                Layout.fillWidth: true
                visible: track3d.currentValue !== ""
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "track3dWall-" + modelData.value
                    width: track3dWall.width
                    text: modelData.name
                }
                model: [
                    { name: qsTr("Wall: None"), value: "none" },
                    { name: qsTr("Wall: Solid"), value: "solid" },
                    { name: qsTr("Wall: Upward gradient"), value: "upward_gradient" },
                    { name: qsTr("Wall: Downward gradient"), value: "downward_gradient" },
                    { name: qsTr("Wall: Altitude"), value: "altitude" },
                    { name: qsTr("Wall: Speed"), value: "speed" },
                    { name: qsTr("Wall: Slope"), value: "slope" }
                ]
            }
            QQC.SpinBox {
                id: track3dHeight
                objectName: "track3dHeight"
                visible: track3d.currentValue === "fixed_height"
                from: 1; to: 10000; editable: true
                Accessible.name: qsTr("Wall height in meters")
            }
            QQC.SpinBox {
                id: track3dScale
                objectName: "track3dScale"
                visible: track3d.currentValue !== "" && track3d.currentValue !== "fixed_height"
                from: 1; to: 100; editable: true
                Accessible.name: qsTr("Vertical exaggeration in tenths")
            }
            Kirigami.InlineMessage {
                objectName: "trackAppearanceError"
                Layout.fillWidth: true
                visible: page.tracks.error.length > 0
                text: page.tracks.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "saveTrackAppearance"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Apply")
                onClicked: {
                    const width = trackWidth.currentValue === "custom" ? String(customWidth.value)
                        : trackWidth.currentValue
                    const changes = { color: trackColor.currentValue, width: width,
                                                          lineStyle: trackLineStyle.currentValue,
                                                         showArrows: trackArrows.checked,
                                                         showStartFinish: trackEndpoints.checked,
                                                         visualization: track3d.currentValue,
                                                         linePosition: track3dLine.currentValue,
                                                         wallColor: track3dWall.currentValue,
                                                         fixedHeight: track3dHeight.value,
                                                         exaggeration: track3dScale.value / 10 }
                    if (!appearanceDialog.unsupportedColoring || appearanceDialog.coloringChanged)
                        changes.coloring = trackColoring.currentValue
                    if (trackPalette.visible)
                        changes.gradientPalette = trackPalette.currentValue ?? ""
                    if (page.tracks.setBatchAppearance([page.tracks.fileName(page.trackRow)], changes))
                        appearanceDialog.close()
                }
            }
          }
        }
    }

    QQC.Dialog {
        id: splitDialog
        objectName: "trackSplitDialog"
        title: qsTr("Split interval")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        property var saved: ({})
        property var segmentChoice: null
        onAboutToShow: {
            saved = page.tracks.splitOptions(page.trackRow)
            splitType.currentIndex = Math.max(0, splitType.indexOfValue(saved.type ?? "no_split"))
            splitInterval.currentIndex = Math.max(0, splitInterval.indexOfValue(saved.interval ?? 0))
        }

        contentItem: ColumnLayout {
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
                    const values = byDistance ? Array.from(UnitFormatter.trackDistanceIntervals(page.distanceUnit))
                        : [15, 30, 60, 120, 150, 300, 600, 900, 1800, 3600]
                    const saved = splitDialog.saved
                    if (saved.type === splitType.currentValue && !values.includes(saved.interval)) {
                        values.push(saved.interval)
                        values.sort((a, b) => a - b)
                    }
                    return values.map(value => ({
                        name: byDistance ? UnitFormatter.distance(value, page.distanceUnit)
                            : page.durationText(value),
                        value: value
                    }))
                }
            }
            Kirigami.InlineMessage {
                objectName: "trackSplitError"
                Layout.fillWidth: true
                visible: page.tracks.error.length > 0
                text: page.tracks.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "saveTrackSplit"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Apply")
                enabled: !splitDialog.segmentChoice || splitType.currentValue !== "no_split"
                onClicked: {
                    const interval = splitInterval.visible ? splitInterval.currentValue : 0
                    if (splitDialog.segmentChoice) {
                        const result = page.tracks.segmentIntervals(page.trackRow, splitDialog.segmentChoice,
                                                                   splitType.currentValue, interval)
                        splitDialog.close()
                        if (result.rows !== undefined) {
                            page.segmentError = ""
                            intervalsDialog.segmentResults = result
                            intervalsDialog.forSegment = true
                            intervalsDialog.open()
                        } else {
                            page.segmentError = qsTr("The track has changed. Reopen it to analyze this segment.")
                        }
                    } else if (page.tracks.setSplitOptions(page.trackRow, splitType.currentValue, interval)) {
                        page.trackIntervals = page.tracks.intervals(page.trackRow)
                        splitDialog.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: intervalsDialog
        objectName: "trackIntervalsDialog"
        title: qsTr("Track intervals")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        standardButtons: QQC.Dialog.Close
        property bool forSegment: false
        property var segmentResults: ({})

        contentItem: ListView {
            id: intervalList
            implicitHeight: Math.min(contentHeight, page.height / 2)
            clip: true
            model: (intervalsDialog.forSegment ? intervalsDialog.segmentResults.rows : page.trackIntervals.rows) ?? []
            header: Kirigami.InlineMessage {
                width: intervalList.width
                visible: (intervalsDialog.forSegment ? intervalsDialog.segmentResults.truncated : page.trackIntervals.truncated) ?? false
                height: visible ? implicitHeight : 0
                type: Kirigami.MessageType.Warning
                text: qsTr("Only the first %1 intervals are shown.").arg(intervalList.count)
            }
            delegate: QQC.ItemDelegate {
                required property int index
                required property var modelData
                readonly property string title: modelData.title ?? qsTr("Interval %1").arg(index + 1)
                readonly property string details: {
                    const parts = [UnitFormatter.distance(modelData.distance, page.distanceUnit)]
                    if (modelData.time > 0)
                        parts.push(page.durationText(modelData.time))
                    if (modelData.grade !== undefined)
                        parts.push(qsTr("%1%").arg(Number(modelData.grade).toLocaleString(Qt.locale(), 'f', 1)))
                    return parts.join(qsTr(" · "))
                }
                objectName: "trackInterval-" + index
                width: intervalList.width
                enabled: page.mapAvailable
                text: qsTr("%1: %2").arg(title).arg(details)
                onClicked: {
                    intervalsDialog.close()
                    page.intervalChosen(modelData.start, title, details)
                }
            }
        }
    }

    QQC.Dialog {
        id: deleteSegmentDialog
        objectName: "deleteSegmentDialog"
        property var choice
        property string fileName
        title: qsTr("Delete segment?")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        Component.onCompleted: standardButton(QQC.Dialog.Yes).objectName = "confirmDeleteTrackSegment"
        contentItem: QQC.Label {
            text: qsTr("Delete %1?").arg(deleteSegmentDialog.choice?.label ?? "")
            wrapMode: Text.Wrap
        }
        onAccepted: {
            if (page.tracks.removeSegment(fileName, choice)) {
                ++page.overviewRevision
                page.trackIntervals = page.tracks.intervals(page.trackRow)
            }
        }
    }

    QQC.Dialog {
        id: choosePath
        objectName: "chooseTrackPath"
        title: qsTr("Select track segment")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        standardButtons: QQC.Dialog.Cancel

        contentItem: ListView {
            id: paths
            implicitHeight: Math.min(contentHeight, page.height / 2)
            clip: true
            model: page.overview.navigationChoices
            header: QQC.ItemDelegate {
                text: qsTr("Entire track")
                width: paths.width
                onClicked: {
                    choosePath.close()
                    page.selectPath(-1, -1)
                }
            }
            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "trackPathOption-" + modelData.segment + "-" + modelData.route
                text: modelData.label
                width: paths.width
                onClicked: {
                    choosePath.close()
                    page.selectPath(modelData.segment, modelData.route)
                }
            }
        }
    }

    QQC.Dialog {
        id: replaceNavigation
        title: qsTr("Stop current navigation?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        property int segment: -1
        property int route: -1
        onAccepted: page.directionsRequested(segment, route)
    }

    QQC.Dialog {
        id: renameDialog
        objectName: "renameTrackDialog"
        title: qsTr("Rename track")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel

        onAboutToShow: newName.text = page.title
        onOpened: {
            newName.forceActiveFocus()
            newName.selectAll()
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: newName
                objectName: "newTrackName"
                Layout.fillWidth: true
                Accessible.name: qsTr("New track name")
                onAccepted: renameButton.clicked()
            }
            Kirigami.InlineMessage {
                objectName: "renameTrackError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: page.tracks.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                id: renameButton
                objectName: "confirmTrackRename"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Rename")
                onClicked: {
                    const name = page.tracks.renameTrack(page.trackRow, newName.text)
                    if (name.length > 0) {
                        page.title = name
                        renameDialog.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: deleteDialog
        objectName: "deleteTrackDialog"
        title: qsTr("Delete track?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel

        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Delete %1 from your saved tracks?").arg(page.title)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Kirigami.InlineMessage {
                objectName: "deleteTrackError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: page.tracks.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "confirmTrackDelete"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Delete")
                onClicked: {
                    if (page.tracks.removeTrack(page.trackRow)) {
                        deleteDialog.close()
                        page.closeRequested()
                    }
                }
            }
        }
    }

    ListView {
        model: page.overview.waypoints
        clip: true

        header: ColumnLayout {
            width: ListView.view.width
            spacing: Kirigami.Units.largeSpacing

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 2
                text: qsTr("Overview")
            }

            QQC.Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.overview.description || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2

                QQC.Label { text: qsTr("Distance") }
                QQC.Label {
                    objectName: "trackDistance"
                    Layout.fillWidth: true
                    text: UnitFormatter.distance(page.overview.distance || 0, page.distanceUnit)
                }
                QQC.Label {
                    visible: duration.visible
                    text: qsTr("Duration")
                }
                QQC.Label {
                    id: duration
                    objectName: "trackDuration"
                    visible: page.overview.duration > 0
                    text: page.durationText(page.overview.duration || 0)
                }
                QQC.Label { text: qsTr("Track points") }
                QQC.Label { text: page.overview.points ?? 0 }
                QQC.Label {
                    visible: elevation.visible
                    text: qsTr("Elevation")
                }
                QQC.Label {
                    id: elevation
                    visible: page.overview.hasElevation ?? false
                    text: visible ? UnitFormatter.altitudeRange(page.overview.minElevation, page.overview.maxElevation,
                        page.profiles?.altitudeUnit ?? UnitFormatter.Meters) : ""
                }
            }

            QQC.ItemDelegate {
                objectName: "editTrackActivity"
                Layout.fillWidth: true
                text: qsTr("Activity: %1").arg(page.overview.activity || qsTr("None"))
                onClicked: {
                    activityDialog.currentActivity = page.tracks.activity(page.trackRow)
                    activityDialog.open()
                }
            }

            QQC.Switch {
                objectName: "joinTrackSegments"
                Layout.fillWidth: true
                visible: page.overview.canJoinSegments ?? false
                text: qsTr("Join segments")
                checked: page.overview.joinSegments ?? false
                onToggled: {
                    if (page.tracks.setJoinSegments(page.trackRow, checked)) {
                        ++page.overviewRevision
                        page.trackIntervals = page.tracks.intervals(page.trackRow)
                    } else {
                        checked = Qt.binding(() => page.overview.joinSegments ?? false)
                    }
                }
            }

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 3
                visible: (page.overview.segmentChoices?.length ?? 0) > 0
                text: qsTr("Segments")
            }
            Kirigami.InlineMessage {
                objectName: "trackSegmentAnalysisError"
                Layout.fillWidth: true
                visible: page.segmentError.length > 0
                text: page.segmentError
                type: Kirigami.MessageType.Warning
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Repeater {
                model: page.overview.segmentChoices ?? []
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    QQC.ItemDelegate {
                        objectName: "deleteTrackSegment-" + modelData.segment
                        Layout.fillWidth: true
                        text: qsTr("Delete %1").arg(modelData.label)
                        onClicked: {
                            deleteSegmentDialog.choice = modelData
                            deleteSegmentDialog.fileName = page.tracks.fileName(page.trackRow)
                            deleteSegmentDialog.open()
                        }
                    }
                    QQC.ItemDelegate {
                        objectName: "analyzeTrackSegment-" + modelData.segment
                        text: qsTr("Analyze")
                        Accessible.name: qsTr("Analyze %1").arg(modelData.label)
                        onClicked: {
                            const analysis = page.tracks.segmentChart(page.trackRow, modelData)
                            if (analysis.elevation?.length || analysis.speed?.length) {
                                page.segmentError = ""
                                page.analysisRequested(analysis)
                            } else {
                                page.segmentError = analysis.distance === undefined
                                    ? qsTr("The track has changed. Reopen it to analyze this segment.")
                                    : qsTr("This segment has no elevation or speed data to chart.")
                            }
                        }
                    }
                    QQC.ItemDelegate {
                        objectName: "splitTrackSegment-" + modelData.segment
                        text: qsTr("Split")
                        Accessible.name: qsTr("Split %1").arg(modelData.label)
                        onClicked: {
                            splitDialog.segmentChoice = modelData
                            splitDialog.open()
                        }
                    }
                }
            }

            QQC.Button {
                objectName: "openTrackAnalysis"
                Layout.fillWidth: true
                visible: page.overview.hasCharts ?? false
                text: qsTr("Analyze track")
                icon.name: "office-chart-line"
                onClicked: {
                    const analysis = page.tracks.chart(page.trackRow)
                    if (analysis.elevation?.length || analysis.speed?.length)
                        page.analysisRequested(analysis)
                }
            }

            QQC.Button {
                objectName: "openTrackGpsFilter"
                Layout.fillWidth: true
                visible: page.overview.hasGpsTrack ?? false
                text: qsTr("GPS filter")
                icon.name: "view-filter"
                onClicked: gpsFilterDialog.start(page.tracks.fileName(page.trackRow), page.tracks.name(page.trackRow))
            }

            QQC.Button {
                objectName: "trackSplit"
                Layout.fillWidth: true
                visible: (page.overview.navigationChoices?.length ?? 0) > 0
                text: qsTr("Split interval")
                icon.name: "edit-cut"
                onClicked: {
                    splitDialog.segmentChoice = null
                    splitDialog.open()
                }
            }
            QQC.Button {
                objectName: "openTrackIntervals"
                Layout.fillWidth: true
                visible: (page.trackIntervals.rows?.length ?? 0) > 0
                text: qsTr("Track intervals (%1)").arg(page.trackIntervals.rows?.length ?? 0)
                onClicked: {
                    intervalsDialog.forSegment = false
                    intervalsDialog.open()
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: page.trackIntervals.rows !== undefined && !page.trackIntervals.rows.length
                text: qsTr("There are no intervals for this split.")
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "showTrackOnMap"
                Layout.fillWidth: true
                enabled: page.mapAvailable
                text: qsTr("Show on map")
                icon.name: "map-globe"
                onClicked: page.showOnMap()
            }
            QQC.Button {
                objectName: "trackAppearance"
                Layout.fillWidth: true
                text: qsTr("Appearance")
                icon.name: "preferences-desktop-color"
                onClicked: appearanceDialog.open()
            }
            QQC.Button {
                objectName: "trackDirections"
                Layout.fillWidth: true
                visible: (page.overview.navigationChoices?.length ?? 0) > 0
                enabled: page.mapAvailable
                text: qsTr("Directions")
                icon.name: "document-open"
                onClicked: {
                    if (page.overview.hasMultiplePaths)
                        choosePath.open()
                    else
                        page.selectPath(-1, -1)
                }
            }
            Kirigami.Heading {
                Layout.fillWidth: true
                level: 3
                visible: (page.overview.waypoints?.length ?? 0) > 0
                text: qsTr("Waypoints")
            }
            Repeater {
                model: page.waypointGroups
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    QQC.Switch {
                        objectName: "waypointGroupVisibility"
                        Layout.fillWidth: true
                        text: (modelData.name || qsTr("Favorites")) + " (" + modelData.count + ")"
                        checked: modelData.visible
                        onToggled: {
                            if (page.tracks.setWaypointGroupVisible(page.tracks.fileName(page.trackRow), modelData.name, checked))
                                ++page.overviewRevision
                            else
                                checked = Qt.binding(() => modelData.visible)
                        }
                    }
                    QQC.Button {
                        objectName: "editWaypointGroup"
                        text: qsTr("Edit")
                        onClicked: {
                            waypointGroupDialog.group = modelData.name
                            waypointGroupDialog.open()
                        }
                    }
                }
            }
        }

        delegate: QQC.ItemDelegate {
            required property var modelData
            objectName: "trackWaypoint"
            width: ListView.view.width
            enabled: page.mapAvailable
            text: modelData.name || qsTr("Waypoint")
            onClicked: page.waypointChosen(page.tracks.fileName(page.trackRow), modelData)
        }
    }
}
