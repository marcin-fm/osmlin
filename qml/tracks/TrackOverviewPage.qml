pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "TrackDuration.js" as TrackDuration

Kirigami.ScrollablePage {
    id: page
    readonly property var durationFormats: [qsTr("%1 h %2 min"), qsTr("%1 min %2 s"), qsTr("%1 s")]
    objectName: "trackOverviewPage"

    required property Tracks tracks
    property OsmGpxUpload osmGpxUpload
    property ApplicationProfiles profiles
    required property int trackRow
    required property string entryIdentity
    required property bool mapAvailable
    required property bool navigationActive
    property bool returnsToArticle: false
    property int overviewRevision: 0
    function currentOverview(row, revision) {
        return tracks.overview(row)
    }
    readonly property var overview: currentOverview(trackRow, overviewRevision)
    readonly property int distanceUnit: profiles?.distanceUnit ?? UnitFormatter.KilometersMeters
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
            text: page.returnsToArticle ? qsTr("Back to article") : qsTr("Back to tracks")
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
            enabled: page.mapAvailable && !page.navigationActive && (page.overview.points ?? 0) > 0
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

    TrackOverviewMoveDialog {
        id: moveDialog
        tracks: page.tracks
        trackRow: page.trackRow
        pageWidth: page.width
        onMoved: file => {
            if (file)
                page.trackRow = page.tracks.rowForFile(file)
            ++page.overviewRevision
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
        height: Math.min(implicitHeight, Math.max(0, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing))
        modal: true
        standardButtons: QQC.Dialog.Cancel
        onAboutToShow: {
            groupName.text = group
            groupColor.text = ""
            groupIcon.text = ""
            groupBackground.text = ""
            updateGroupPoints.checked = true
        }
        function reveal(item) {
            Qt.callLater(() => {
                if (!item.activeFocus)
                    return
                const top = item.mapToItem(groupContents, 0, 0).y
                const bottom = top + item.height
                groupScroll.contentY = Math.max(0, Math.min(
                    top < groupScroll.contentY ? top
                    : bottom > groupScroll.contentY + groupScroll.height ? bottom - groupScroll.height
                    : groupScroll.contentY, Math.max(0, groupScroll.contentHeight - groupScroll.height)))
            })
        }
        contentItem: Flickable {
            id: groupScroll
            objectName: "waypointGroupScroll"
            clip: true
            implicitHeight: groupContents.implicitHeight
            contentWidth: width
            contentHeight: groupContents.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
            ColumnLayout {
                id: groupContents
                width: groupScroll.width
                QQC.Label { text: qsTr("Move waypoints to group") }
                QQC.TextField { id: groupName; objectName: "waypointGroupName"; Layout.fillWidth: true; Accessible.name: qsTr("Waypoint group name"); onActiveFocusChanged: if (activeFocus) waypointGroupDialog.reveal(this) }
                QQC.Label { text: qsTr("Appearance (leave blank to keep)") }
                QQC.TextField { id: groupColor; objectName: "waypointGroupColor"; Layout.fillWidth: true; placeholderText: qsTr("Color, e.g. #e6a530"); Accessible.name: qsTr("Waypoint color, leave blank to keep"); onActiveFocusChanged: if (activeFocus) waypointGroupDialog.reveal(this) }
                QQC.TextField { id: groupIcon; objectName: "waypointGroupIcon"; Layout.fillWidth: true; placeholderText: qsTr("Icon"); Accessible.name: qsTr("Waypoint icon, leave blank to keep"); onActiveFocusChanged: if (activeFocus) waypointGroupDialog.reveal(this) }
                QQC.TextField { id: groupBackground; objectName: "waypointGroupBackground"; Layout.fillWidth: true; placeholderText: qsTr("Background"); Accessible.name: qsTr("Waypoint background, leave blank to keep"); onActiveFocusChanged: if (activeFocus) waypointGroupDialog.reveal(this) }
                QQC.CheckBox {
                    id: updateGroupPoints
                    objectName: "updateWaypointGroupPoints"
                    Layout.fillWidth: true
                    text: qsTr("Apply appearance to existing waypoints")
                    checked: true
                    onActiveFocusChanged: if (activeFocus) waypointGroupDialog.reveal(this)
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
                    onActiveFocusChanged: if (activeFocus) waypointGroupDialog.reveal(this)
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
    }

    TrackAppearanceDialog {
        id: appearanceDialog
        tracks: page.tracks
        trackRow: page.trackRow
        pageWidth: page.width
    }

    TrackIntervalWorkflow {
        id: intervalWorkflow
        tracks: page.tracks
        trackRow: page.trackRow
        distanceUnit: page.distanceUnit
        mapAvailable: page.mapAvailable
        pageWidth: page.width
        pageHeight: page.height
        onIntervalChosen: (location, title, description) => page.intervalChosen(location, title, description)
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
                intervalWorkflow.refresh()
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
        property string entryIdentity: ""
        property string renameError: ""
        title: qsTr("Rename track")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel

        onAboutToShow: {
            entryIdentity = page.entryIdentity
            renameError = ""
            newName.text = page.title
        }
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
                onTextEdited: renameDialog.renameError = ""
                onAccepted: renameButton.clicked()
            }
            Kirigami.InlineMessage {
                objectName: "renameTrackError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: renameDialog.renameError
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                id: renameButton
                objectName: "confirmTrackRename"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Rename")
                onClicked: {
                    const previousError = page.tracks.error
                    const name = page.tracks.renameTrackForIdentity(renameDialog.entryIdentity, newName.text)
                    const operationError = page.tracks.error
                    renameDialog.renameError = name.length === 0 ? operationError : ""
                    if (name.length === 0 || operationError.length === 0)
                        page.tracks.restoreErrorIfUnchanged(operationError, previousError)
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
        property string entryIdentity: ""
        title: qsTr("Delete track?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        onAboutToShow: entryIdentity = page.entryIdentity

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
                    if (page.tracks.removeTrackForIdentity(deleteDialog.entryIdentity)) {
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
                    text: TrackDuration.format(page.durationFormats, page.overview.duration || 0)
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
                        intervalWorkflow.refresh()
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
                visible: intervalWorkflow.segmentError.length > 0
                text: intervalWorkflow.segmentError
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
                                intervalWorkflow.segmentError = ""
                                page.analysisRequested(analysis)
                            } else {
                                intervalWorkflow.segmentError = analysis.distance === undefined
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
                            intervalWorkflow.split(modelData)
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
                    intervalWorkflow.split(null)
                }
            }
            QQC.Button {
                objectName: "openTrackIntervals"
                Layout.fillWidth: true
                visible: (intervalWorkflow.trackIntervals.rows?.length ?? 0) > 0
                text: qsTr("Track intervals (%1)").arg(intervalWorkflow.trackIntervals.rows?.length ?? 0)
                onClicked: {
                    intervalWorkflow.showIntervals()
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: intervalWorkflow.trackIntervals.rows !== undefined && !intervalWorkflow.trackIntervals.rows.length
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
