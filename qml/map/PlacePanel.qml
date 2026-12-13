pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Pane {
    id: panel
    objectName: "placePanel"

    height: {
        if (!parent)
            return implicitHeight
        if (detailsExpanded && !partialDetails)
            return parent.height
        if (partialDetails)
            return Math.round(parent.height * 0.75)
        return Math.min(implicitHeight, parent.height)
    }

    required property bool favoritesAvailable
    required property bool markersAvailable
    required property bool routeStopsAvailable
    required property bool roadAvoidanceAvailable
    property bool compactLayout: false
    property ApplicationProfiles profiles: null
    property bool measurementAvailable: false
    property bool parkingAvailable: false
    property bool audioNoteAvailable: false
    property bool trackWaypointsAvailable: false
    property string waypointFile
    property var trackWaypoint: ({})
    property bool osmNotesAvailable: false
    property bool osmPoiEditsAvailable: false
    property var osmPoi: ({})
    property bool parkedHere: false
    property bool parkingReminderAvailable: false
    property string parkingDetails
    property double parkingNow: Date.now()
    property point location
    property string placeName
    property string placeAddress
    property string navigationAddress
    property string detail
    property int mapZoom: 15
    property bool saved: false
    property bool wikipedia: false
    property bool historical: false
    property bool opened: false
    property bool detailsExpanded: false
    property bool fullDetails: false
    readonly property alias actionsSheetVisible: actionsSheet.visible
    readonly property bool partialDetails: compactLayout && detailsExpanded && !fullDetails
    readonly property bool fullDetailsVisible: detailsExpanded && !partialDetails
    property bool coordinatesExpanded: false

    signal closed
    signal copyRequested(string formatted)
    signal favoriteRequested
    signal searchNearbyRequested(point location)
    signal markerRequested
    signal directionsFromRequested
    signal directionsToRequested
    signal routeStopPositionRequested(point location, int position)
    signal avoidRoadRequested
    signal measureRequested
    signal wikipediaRequested
    signal parkingRequested
    signal parkingReminderRequested
    signal audioNoteRequested
    signal trackWaypointRequested
    signal photoNoteRequested
    signal videoNoteRequested
    signal osmNoteRequested
    signal osmPoiRequested
    signal osmPoiDeletionRequested

    visible: opened

    onOpenedChanged: {
        if (opened)
            parkingNow = Date.now()
        else
            actionsSheet.close()
    }
    onCompactLayoutChanged: {
        actionsSheet.close()
        detailsExpanded = false
    }

    onDetailsExpandedChanged: {
        placeDetails.contentY = 0
        if (!detailsExpanded) {
            fullDetails = false
            coordinatesExpanded = false
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: panel.opened && panel.parkedHere
        onTriggered: panel.parkingNow = Date.now()
    }

    readonly property string primaryCoordinateId: profiles ? profiles.coordinateFormatIds[0] : ""
    readonly property string primaryCoordinates: profiles ? profiles.formatCoordinates(primaryCoordinateId, location) : ""
    readonly property string coordinateSummary: profiles ? primaryCoordinates || "—"
        : qsTr("%1, %2").arg(location.y.toFixed(6)).arg(location.x.toFixed(6))
    readonly property bool canCopyCoordinates: !profiles || primaryCoordinates.length > 0
    readonly property string shareLatitude: location.y.toFixed(5)
    readonly property string shareLongitude: location.x.toFixed(5)
    readonly property string shareGeoUrl: {
        const coordinates = shareLatitude + "," + shareLongitude
        let url = "geo:" + coordinates + "?z=" + mapZoom
        if (placeName.trim().length)
            url += "&q=" + encodeURIComponent(coordinates + "(" + placeName + ")")
                .replace(/\(/g, "%28").replace(/\)/g, "%29")
        return url
    }
    readonly property string shareMapUrl: "https://osmand.net/map?pin=" + shareLatitude + "," + shareLongitude
                                           + "#" + mapZoom + "/" + shareLatitude + "/" + shareLongitude
    readonly property string shareMessage: (placeName.length ? placeName + "\n" : "")
                                          + (placeAddress.length && placeAddress !== placeName ? placeAddress + "\n" : "")
                                          + qsTr("Location") + ": " + shareGeoUrl + "\n" + shareMapUrl

    function copyPrimaryCoordinates() {
        copyRequested(primaryCoordinateId === "builtin:ddd" ? "" : primaryCoordinates)
    }

    function show(coordinates: point, name: string, description: string, favorite: bool) {
        detailsExpanded = false
        coordinatesExpanded = false
        placeDetails.contentY = 0
        actionsSheet.close()
        shareDialog.close()
        contactDialog.close()
        insertStopDialog.close()
        location = coordinates
        placeName = name
        placeAddress = ""
        navigationAddress = ""
        detail = description
        saved = favorite
        wikipedia = false
        historical = false
        osmPoi = ({})
        waypointFile = ""
        trackWaypoint = ({})
        opened = true
    }

    function dismiss() {
        if (opened) {
            detailsExpanded = false
            coordinatesExpanded = false
            shareDialog.close()
            contactDialog.close()
            insertStopDialog.close()
            opened = false
            closed()
        }
    }

    QQC.Dialog {
        id: shareDialog
        objectName: "sharePlaceDialog"
        title: qsTr("Share location")
        modal: true
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                        Kirigami.Units.gridUnit * 24)
        standardButtons: QQC.Dialog.Close
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                text: panel.shareMessage
                wrapMode: Text.WrapAnywhere
            }
            QQC.Button {
                objectName: "copyPlaceShareMessage"
                text: qsTr("Copy message")
                onClicked: {
                    panel.copyRequested(panel.shareMessage)
                    shareDialog.close()
                }
            }
            QQC.Button {
                objectName: "copyPlaceName"
                visible: panel.placeName.trim().length > 0
                text: qsTr("Copy name")
                onClicked: {
                    panel.copyRequested(panel.placeName)
                    shareDialog.close()
                }
            }
            QQC.Button {
                objectName: "copyPlaceAddress"
                visible: panel.placeAddress.trim().length > 0
                text: qsTr("Copy address")
                onClicked: {
                    panel.copyRequested(panel.placeAddress)
                    shareDialog.close()
                }
            }
            QQC.Button {
                objectName: "copyPlaceShareCoordinates"
                text: qsTr("Copy coordinates")
                enabled: panel.canCopyCoordinates
                onClicked: {
                    panel.copyPrimaryCoordinates()
                    shareDialog.close()
                }
            }
            QQC.Button {
                objectName: "copyPlaceGeoLink"
                text: qsTr("Copy geo link")
                onClicked: {
                    panel.copyRequested(panel.shareGeoUrl)
                    shareDialog.close()
                }
            }
            QQC.Button {
                objectName: "copyPlaceMapLink"
                text: qsTr("Copy map link")
                onClicked: {
                    panel.copyRequested(panel.shareMapUrl)
                    shareDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: contactDialog
        objectName: "poiContactChoices"
        title: qsTr("Choose contact")
        modal: true
        width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                        Kirigami.Units.gridUnit * 24)
        standardButtons: QQC.Dialog.Cancel
        property var choices: []
        contentItem: ColumnLayout {
            Repeater {
                model: contactDialog.choices
                delegate: QQC.Button {
                    required property var modelData
                    Layout.fillWidth: true
                    text: modelData.text
                    enabled: (modelData.url ?? "").length > 0
                    onClicked: {
                        contactDialog.close()
                        Qt.openUrlExternally(modelData.url)
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: insertStopDialog
        objectName: "insertStopDialog"
        title: qsTr("Add destination")
        modal: true
        width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                        Kirigami.Units.gridUnit * 24)
        standardButtons: QQC.Dialog.Cancel
        property point selectedLocation
        contentItem: ColumnLayout {
            QQC.Button {
                objectName: "insertFirstStop"
                text: qsTr("Add as first intermediate destination")
                onClicked: {
                    panel.routeStopPositionRequested(insertStopDialog.selectedLocation, 0)
                    insertStopDialog.close()
                }
            }
            QQC.Button {
                objectName: "insertLastStop"
                text: qsTr("Add as last intermediate destination")
                onClicked: {
                    panel.routeStopPositionRequested(insertStopDialog.selectedLocation, 1)
                    insertStopDialog.close()
                }
            }
            QQC.Button {
                objectName: "insertSubsequentDestination"
                text: qsTr("Keep and add destination")
                onClicked: {
                    panel.routeStopPositionRequested(insertStopDialog.selectedLocation, 2)
                    insertStopDialog.close()
                }
            }
        }
    }

    component PlaceAction: QQC.Action {
        property bool available: true
        required property string glyph
    }

    PlaceAction {
        id: from
        objectName: "routeFromPlace"
        glyph: "place-from.svg"
        text: qsTr("Directions from")
        icon.name: "go-up"
        onTriggered: panel.directionsFromRequested()
    }
    PlaceAction {
        id: nearby
        objectName: "searchNearbyPlace"
        glyph: ""
        icon.name: "edit-find"
        text: qsTr("Search nearby")
        onTriggered: panel.searchNearbyRequested(panel.location)
    }
    PlaceAction {
        id: waypoint
        objectName: "saveWaypointAtPlace"
        glyph: panel.trackWaypoint.index !== undefined || panel.trackWaypoint.id !== undefined
            ? "place-edit.svg" : "place-waypoint.svg"
        text: panel.trackWaypoint.index !== undefined || panel.trackWaypoint.id !== undefined
            ? qsTr("Edit waypoint") : qsTr("Add waypoint")
        icon.name: "pin"
        available: panel.trackWaypoint.index !== undefined || panel.trackWaypoint.id !== undefined
            || panel.trackWaypointsAvailable
        onTriggered: panel.trackWaypointRequested()
    }
    PlaceAction {
        id: measure
        objectName: "measureFromPlace"
        glyph: "place-measure.svg"
        text: qsTr("Measure distance")
        icon.name: "measure"
        available: panel.measurementAvailable
        onTriggered: panel.measureRequested()
    }
    PlaceAction {
        id: avoid
        objectName: "avoidRoadAtPlace"
        glyph: "place-avoid.svg"
        text: qsTr("Avoid this road")
        icon.name: "dialog-warning"
        available: panel.roadAvoidanceAvailable
        onTriggered: panel.avoidRoadRequested()
    }
    PlaceAction {
        id: stop
        objectName: "addRouteStop"
        glyph: "place-stop.svg"
        text: qsTr("Add route stop")
        icon.name: "routeplanning"
        available: panel.routeStopsAvailable
        onTriggered: {
            insertStopDialog.selectedLocation = panel.location
            insertStopDialog.open()
        }
    }
    PlaceAction {
        id: parking
        objectName: "parkingPlace"
        glyph: "place-parking.svg"
        text: panel.parkedHere ? qsTr("Remove parking") : qsTr("Set parking position")
        icon.name: "flag"
        available: panel.parkingAvailable
        onTriggered: panel.parkingRequested()
    }
    PlaceAction {
        id: audio
        objectName: "recordAudioNoteAtPlace"
        glyph: "place-audio.svg"
        text: qsTr("Record audio note")
        icon.name: "media-record"
        available: panel.audioNoteAvailable
        onTriggered: panel.audioNoteRequested()
    }
    PlaceAction {
        id: photo
        objectName: "takePhotoNoteAtPlace"
        glyph: "place-photo.svg"
        text: qsTr("Take photo note")
        icon.name: "camera-photo"
        available: panel.audioNoteAvailable
        onTriggered: panel.photoNoteRequested()
    }
    PlaceAction {
        id: video
        objectName: "recordVideoNoteAtPlace"
        glyph: "place-video.svg"
        text: qsTr("Record video note")
        icon.name: "camera-video"
        available: panel.audioNoteAvailable
        onTriggered: panel.videoNoteRequested()
    }
    PlaceAction {
        id: note
        objectName: "addOsmNote"
        glyph: "place-note.svg"
        text: qsTr("Open an OSM note")
        icon.name: "document-new"
        available: panel.osmNotesAvailable
        onTriggered: panel.osmNoteRequested()
    }
    PlaceAction {
        id: editPoi
        objectName: "editOsmPoi"
        glyph: "place-edit.svg"
        text: panel.osmPoi.id ? qsTr("Edit POI") : qsTr("Add POI")
        icon.name: "document-edit"
        available: panel.osmPoiEditsAvailable && (!!panel.osmPoi.id || !panel.placeName.length)
        onTriggered: panel.osmPoiRequested()
    }
    PlaceAction {
        id: deletePoi
        objectName: "deleteOsmPoi"
        glyph: "place-delete.svg"
        text: qsTr("Delete POI…")
        icon.name: "edit-delete"
        available: panel.osmPoiEditsAvailable && !!panel.osmPoi.id
        onTriggered: panel.osmPoiDeletionRequested()
    }

    readonly property list<PlaceAction> secondaryActions: [from, nearby, waypoint, measure, avoid, stop,
                                                          parking, audio, photo, video, note, editPoi, deletePoi]
    readonly property list<PlaceAction> desktopActions: [waypoint, audio, photo, video, note, editPoi,
                                                        deletePoi, measure, from, nearby, stop, avoid]

    QQC.Popup {
        id: actionsSheet
        objectName: "placeActionsSheet"
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        padding: 0
        modal: true
        focus: true
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        onAboutToShow: actionScroll.contentY = 0

        background: Rectangle {
            color: Kirigami.Theme.backgroundColor
        }

        contentItem: ColumnLayout {
            spacing: 0

            Flickable {
                id: actionScroll
                objectName: "placeActionsScroll"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(tiles.implicitHeight, actionsSheet.parent.height * 0.65)
                clip: true
                contentWidth: width
                contentHeight: tiles.implicitHeight
                flickableDirection: Flickable.VerticalFlick
                boundsBehavior: Flickable.StopAtBounds
                QQC.ScrollBar.vertical: QQC.ScrollBar {}

                Grid {
                    id: tiles
                    width: actionScroll.width
                    columns: 3
                    layoutDirection: Qt.application.layoutDirection

                    Repeater {
                        model: panel.compactLayout ? panel.secondaryActions : null
                        delegate: QQC.Button {
                            id: tile
                            required property PlaceAction modelData
                            objectName: modelData.objectName
                            visible: modelData.available
                            text: modelData.text
                            enabled: modelData.enabled
                            flat: true
                            width: tiles.width / tiles.columns
                            height: Math.max(108, implicitContentHeight + topPadding + bottomPadding)
                            padding: 8
                            topPadding: 16
                            bottomPadding: 16
                            onClicked: {
                                actionsSheet.close()
                                modelData.trigger()
                            }
                            contentItem: ColumnLayout {
                                spacing: 10
                                Kirigami.Icon {
                                    source: tile.modelData.glyph.length ? Qt.resolvedUrl(tile.modelData.glyph) : tile.modelData.icon.name
                                    isMask: true
                                    color: Qt.alpha(tile.palette.buttonText, 0.72)
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 24
                                    Layout.preferredHeight: 24
                                }
                                QQC.Label {
                                    text: tile.text
                                    color: tile.palette.buttonText
                                    font.pixelSize: 14
                                    wrapMode: Text.Wrap
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
            }
            QQC.Button {
                id: closeActions
                objectName: "closePlaceActions"
                Layout.fillWidth: true
                Layout.minimumHeight: 48
                text: qsTr("Close")
                flat: true
                onClicked: actionsSheet.close()
                contentItem: QQC.Label {
                    text: closeActions.text.toLocaleUpperCase()
                    color: Kirigami.Theme.backgroundColor.hslLightness < 0.5 ? "#ffae25" : "#915000"
                    font.pixelSize: 14
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    component PlaceShortcut: QQC.Button {
        id: shortcut
        required property string glyph

        Layout.fillWidth: true
        Layout.preferredWidth: 0
        Layout.minimumHeight: 68
        flat: true
        topPadding: 8
        bottomPadding: 8
        leftPadding: 2
        rightPadding: 2

        contentItem: ColumnLayout {
            spacing: 5

            Kirigami.Icon {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                source: Qt.resolvedUrl(shortcut.glyph)
                isMask: true
                color: shortcut.enabled ? shortcut.palette.buttonText : shortcut.palette.disabled.buttonText
            }
            QQC.Label {
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: shortcut.text
                color: shortcut.enabled ? shortcut.palette.buttonText : shortcut.palette.disabled.buttonText
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
            }
        }
    }

    component CoordinateCopyRow: QQC.Button {
        id: copyRow
        required property string value
        property string prefix

        Layout.fillWidth: true
        Layout.leftMargin: 56
        Layout.rightMargin: Kirigami.Units.smallSpacing
        Layout.minimumHeight: 40
        padding: 8
        text: value || "—"
        enabled: value.length > 0
        Accessible.name: prefix ? qsTr("Copy %1: %2").arg(prefix).arg(text) : qsTr("Copy %1").arg(text)
        onClicked: panel.copyRequested(value)

        background: Rectangle {
            radius: 4
            color: copyRow.down || copyRow.visualFocus ? copyRow.palette.midlight : copyRow.palette.button
            border.color: copyRow.palette.mid
        }

        contentItem: RowLayout {
            spacing: 4

            QQC.Label {
                visible: text.length > 0
                Layout.maximumWidth: copyRow.availableWidth * 0.48
                text: copyRow.prefix ? copyRow.prefix + ":" : ""
                elide: Text.ElideRight
            }
            QQC.Label {
                Layout.fillWidth: true
                text: copyRow.text
                color: copyRow.enabled ? copyRow.palette.link : copyRow.palette.disabled.buttonText
                elide: Text.ElideRight
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        QQC.Button {
            id: heightHandle
            objectName: "placeSheetHeight"
            Layout.fillWidth: true
            visible: panel.compactLayout && panel.detailsExpanded
            implicitHeight: 24
            Accessible.name: panel.fullDetails ? qsTr("Show map above place details")
                                               : qsTr("Show full-screen place details")

            onClicked: {
                panel.fullDetails = !panel.fullDetails
                if (!panel.fullDetails)
                    placeDetails.contentY = 0
            }

            background: Rectangle {
                color: heightHandle.visualFocus || heightHandle.down
                    ? heightHandle.palette.midlight : "transparent"
            }
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 36
                    height: 4
                    radius: height / 2
                    color: heightHandle.palette.text
                    opacity: 0.55
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            implicitHeight: panel.fullDetailsVisible ? 56 : titleRow.implicitHeight

            Rectangle {
                anchors.fill: parent
                anchors.margins: -panel.padding
                anchors.topMargin: 0
                anchors.bottomMargin: 0
                visible: panel.fullDetailsVisible
                color: "#b35400"
            }

            RowLayout {
                id: titleRow
                anchors.fill: parent

                QQC.ToolButton {
                    objectName: panel.fullDetailsVisible ? "closePlace" : ""
                    visible: panel.fullDetailsVisible
                    Layout.minimumWidth: 48
                    Layout.minimumHeight: 48
                    Accessible.name: qsTr("Collapse place details")
                    icon.name: "go-previous"
                    icon.color: "white"
                    onClicked: panel.detailsExpanded = false
                }
                QQC.Label {
                    objectName: "placeName"
                    Accessible.role: Accessible.Heading
                    Layout.fillWidth: true
                    font.bold: true
                    font.pixelSize: panel.fullDetailsVisible ? 22 : panel.font.pixelSize
                    color: panel.fullDetailsVisible ? "white" : palette.windowText
                    text: panel.placeName || qsTr("Location")
                    elide: Text.ElideRight
                }
                QQC.Button {
                    objectName: panel.fullDetailsVisible ? "" : "closePlace"
                    visible: !panel.fullDetailsVisible
                    Accessible.name: qsTr("Close place details")
                    icon.name: "window-close"
                    text: qsTr("Close")
                    onClicked: panel.dismiss()
                }
            }
        }

        Item {
            id: detailsViewport
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: panel.compactLayout && !panel.detailsExpanded && panel.parent
                ? Math.min(placeBody.implicitHeight, Math.max(168, panel.parent.height * 0.45))
                : placeBody.implicitHeight

            MultiPointTouchArea {
                id: sheetTouch
                anchors.fill: parent
                enabled: panel.partialDetails
                mouseEnabled: false
                minimumTouchPoints: 1
                maximumTouchPoints: 1
                touchPoints: TouchPoint { id: sheetFinger }
                property bool draggingSheet: false

                onGestureStarted: gesture => {
                    // A drag that starts inside the sheet must not pan the map behind it.
                    gesture.grab()
                    draggingSheet = Math.abs(sheetFinger.y - sheetFinger.startY)
                        > Math.abs(sheetFinger.x - sheetFinger.startX)
                }

                onReleased: {
                    if (!draggingSheet)
                        return
                    draggingSheet = false
                    const distance = sheetFinger.y - sheetFinger.startY
                    if (distance < -24)
                        panel.fullDetails = true
                    else if (distance > 24)
                        panel.detailsExpanded = false
                }
                onCanceled: draggingSheet = false
            }

            Flickable {
                id: placeDetails
                objectName: "placeDetailsScroll"
                // Only let the sheet intercept drags in its intermediate state.
                parent: panel.partialDetails ? sheetTouch : detailsViewport
                anchors.fill: parent
                contentWidth: width
                contentHeight: placeBody.implicitHeight
                clip: true
                interactive: !panel.partialDetails
                flickableDirection: Flickable.VerticalFlick
                boundsBehavior: Flickable.StopAtBounds
                QQC.ScrollBar.vertical: QQC.ScrollBar {
                    policy: panel.partialDetails ? QQC.ScrollBar.AlwaysOff : QQC.ScrollBar.AsNeeded
                }
            }
        }
    }

    ColumnLayout {
        id: placeBody
        parent: placeDetails.contentItem
        width: placeDetails.width

        QQC.Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: panel.parkedHere ? panel.parkingDetails : panel.detail
            wrapMode: Text.Wrap
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            visible: panel.compactLayout
            color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
        }
        RowLayout {
            objectName: "placePrimaryActions"
            Layout.fillWidth: true
            visible: panel.compactLayout
            spacing: 0

            PlaceShortcut {
                objectName: panel.compactLayout ? "favoritePlace" : ""
                text: qsTr("Add")
                Accessible.name: qsTr("Add favorite")
                glyph: "place-favorite.svg"
                enabled: panel.favoritesAvailable && !panel.saved
                onClicked: panel.favoriteRequested()
            }
            PlaceShortcut {
                objectName: panel.compactLayout ? "markPlace" : ""
                text: qsTr("Marker")
                Accessible.name: qsTr("Add map marker")
                glyph: "place-marker.svg"
                enabled: panel.markersAvailable
                onClicked: panel.markerRequested()
            }
            PlaceShortcut {
                objectName: panel.compactLayout ? "sharePlace" : ""
                text: qsTr("Share")
                Accessible.name: qsTr("Share location")
                glyph: "place-share.svg"
                onClicked: shareDialog.open()
            }
            PlaceShortcut {
                objectName: "openPlaceActions"
                text: qsTr("Actions")
                Accessible.name: text
                glyph: "place-menu.svg"
                onClicked: actionsSheet.open()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            visible: panel.compactLayout
            color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
        }

        Item {
            id: navigationSlot
            Layout.fillWidth: true
            visible: panel.compactLayout
            implicitHeight: placeNavigation.implicitHeight
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            z: 1

            Rectangle {
                id: navigationBar
                y: panel.detailsExpanded ? Math.max(0, placeDetails.contentY - navigationSlot.y) : 0
                width: parent.width
                height: placeNavigation.implicitHeight
                color: Kirigami.Theme.backgroundColor

                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
                    visible: navigationBar.y > 0
                }

                RowLayout {
                    id: placeNavigation
                    anchors.fill: parent

                    QQC.Button {
                        objectName: "togglePlaceDetails"
                        text: panel.detailsExpanded ? qsTr("Collapse") : qsTr("Details")
                        Accessible.description: panel.detailsExpanded ? qsTr("Expanded") : qsTr("Collapsed")
                        flat: true
                        Layout.minimumHeight: 48
                        onClicked: panel.detailsExpanded = !panel.detailsExpanded
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    QQC.Button {
                        objectName: panel.compactLayout ? "routeToPlace" : ""
                        text: qsTr("Navigation")
                        icon.name: "go-next"
                        flat: true
                        Layout.minimumHeight: 48
                        onClicked: panel.directionsToRequested()
                    }
                }
            }
        }

        QQC.Label {
            objectName: "historyPlaceWarning"
            Layout.fillWidth: true
            visible: panel.historical
            text: qsTr("History entry — source details may have changed")
            wrapMode: Text.Wrap
        }

        Repeater {
            model: [
                { title: qsTr("Names"), entries: panel.osmPoi.names ?? ({}) },
                { title: qsTr("Alternate names"), entries: panel.osmPoi.alternateNames ?? ({}) }
            ]
            delegate: ColumnLayout {
                id: namesGroup
                required property var modelData
                readonly property var keys: Object.keys(modelData.entries).sort()
                visible: keys.length > 0
                Layout.fillWidth: true
                QQC.Button {
                    id: namesButton
                    objectName: namesGroup.modelData.title === qsTr("Names") ? "poiNames" : "poiAlternateNames"
                    text: namesGroup.modelData.title + " (" + namesGroup.keys.length + ")"
                    checkable: true
                    Accessible.role: Accessible.Button
                    Accessible.name: namesButton.text
                    Accessible.description: checked ? qsTr("Expanded") : qsTr("Collapsed")
                }
                QQC.ScrollView {
                    visible: namesButton.checked
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(namesColumn.implicitHeight, Kirigami.Units.gridUnit * 6)
                    clip: true
                    contentWidth: availableWidth
                    Column {
                        id: namesColumn
                        width: parent.width
                        Repeater {
                            model: namesButton.checked ? namesGroup.keys : []
                            delegate: RowLayout {
                                required property string modelData
                                width: namesColumn.width
                                QQC.Label {
                                    id: nameLabel
                                    objectName: (namesGroup.modelData.title === qsTr("Names") ? "poiName-" : "poiAlternateName-") + modelData
                                    Layout.fillWidth: true
                                    text: (modelData || qsTr("Local")) + ": " + namesGroup.modelData.entries[modelData]
                                    wrapMode: Text.Wrap
                                    TapHandler {
                                        onLongPressed: panel.copyRequested(nameLabel.text)
                                    }
                                }
                                QQC.Button {
                                    objectName: (namesGroup.modelData.title === qsTr("Names") ? "copyPoiName-" : "copyPoiAlternateName-") + modelData
                                    text: qsTr("Copy")
                                    Accessible.name: qsTr("Copy %1").arg(nameLabel.text)
                                    onClicked: panel.copyRequested(nameLabel.text)
                                }
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: (panel.osmPoi.description ?? "").length > 0
            QQC.Label {
                id: poiDescription
                objectName: "poiDescription"
                Layout.fillWidth: true
                text: panel.osmPoi.description ?? ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                TapHandler {
                    onLongPressed: panel.copyRequested(poiDescription.text)
                }
            }
            QQC.Button {
                objectName: "copyPoiDescription"
                text: qsTr("Copy")
                Accessible.name: qsTr("Copy description")
                onClicked: panel.copyRequested(poiDescription.text)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: (panel.osmPoi.openingHours ?? "").length > 0
            QQC.Label {
                id: openingHoursLabel
                objectName: "poiOpeningHours"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: {
                    if (!visible)
                        return ""
                    const hours = qsTr("Opening hours: %1").arg(panel.osmPoi.openingHours)
                    if (typeof panel.osmPoi.openNow !== "boolean")
                        return hours
                    return (panel.osmPoi.openNow ? qsTr("Open now") : qsTr("Closed now")) + "\n" + hours
                }
                wrapMode: Text.Wrap
                TapHandler {
                    onLongPressed: panel.copyRequested(openingHoursLabel.text)
                }
            }
            QQC.ToolButton {
                objectName: "copyPoiOpeningHours"
                text: qsTr("Copy opening hours")
                Accessible.name: text
                icon.name: "edit-copy"
                display: QQC.AbstractButton.IconOnly
                QQC.ToolTip.visible: hovered
                QQC.ToolTip.text: text
                onClicked: panel.copyRequested(openingHoursLabel.text)
            }
        }

        Repeater {
            model: panel.osmPoi.contacts ?? []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                QQC.Button {
                    Layout.fillWidth: true
                    objectName: "poiContact-" + modelData.kind
                    text: {
                        const labels = { phone: qsTr("Phone"), mobile: qsTr("Mobile"),
                                         email: qsTr("Email"), website: qsTr("Website") }
                        return labels[modelData.kind] + ": " + modelData.text
                    }
                    enabled: modelData.choices.some(choice => (choice.url ?? "").length > 0)
                    onPressAndHold: panel.copyRequested(modelData.text)
                    onClicked: {
                        if (modelData.choices.length === 1)
                            Qt.openUrlExternally(modelData.choices[0].url)
                        else {
                            contactDialog.choices = modelData.choices
                            contactDialog.open()
                        }
                    }
                }
                QQC.Button {
                    objectName: "copyPoiContact-" + modelData.kind
                    text: qsTr("Copy")
                    Accessible.name: qsTr("Copy %1").arg(modelData.text)
                    onClicked: panel.copyRequested(modelData.text)
                }
            }
        }

        QQC.Button {
            id: coordinateHeader
            objectName: "togglePlaceCoordinates"
            visible: panel.compactLayout
            Layout.fillWidth: true
            Layout.minimumHeight: 56
            leftPadding: 8
            rightPadding: 12
            topPadding: 6
            bottomPadding: 6
            flat: true
            text: panel.primaryCoordinateId.startsWith("epsg:")
                  ? panel.primaryCoordinateId.toUpperCase() : qsTr("Coordinates")
            Accessible.name: text + ", " + panel.coordinateSummary
            Accessible.description: panel.coordinatesExpanded ? qsTr("Expanded") : qsTr("Collapsed")
            onClicked: panel.coordinatesExpanded = !panel.coordinatesExpanded
            onPressAndHold: {
                if (panel.canCopyCoordinates)
                    panel.copyPrimaryCoordinates()
            }

            background: Rectangle {
                color: panel.coordinatesExpanded || coordinateHeader.down || coordinateHeader.visualFocus
                    ? coordinateHeader.palette.alternateBase : "transparent"
            }

            contentItem: RowLayout {
                spacing: 12

                Kirigami.Icon {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    Layout.leftMargin: 4
                    Layout.rightMargin: 8
                    source: Qt.resolvedUrl("place-coordinates.svg")
                    isMask: true
                    color: coordinateHeader.palette.windowText
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    QQC.Label {
                        Layout.fillWidth: true
                        text: coordinateHeader.text
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        objectName: panel.compactLayout ? "placeCoordinates" : ""
                        Layout.fillWidth: true
                        text: panel.coordinateSummary
                        font.pixelSize: 16
                        elide: Text.ElideRight
                    }
                }
                Kirigami.Icon {
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    source: Qt.resolvedUrl("drawer-chevron.svg")
                    isMask: true
                    color: coordinateHeader.palette.windowText
                    rotation: panel.coordinatesExpanded ? 180 : 0
                }
            }
        }

        ColumnLayout {
            visible: panel.compactLayout && panel.coordinatesExpanded
            Layout.fillWidth: true
            spacing: 8

            CoordinateCopyRow {
                objectName: "copyShortPlaceCoordinates"
                value: panel.shareLatitude + " " + panel.shareLongitude
            }
            Repeater {
                model: panel.profiles?.coordinateFormatIds.slice(1) ?? []

                delegate: CoordinateCopyRow {
                    required property string modelData
                    objectName: panel.compactLayout ? "copyFormat-" + modelData : ""
                    value: panel.profiles?.formatCoordinates(modelData, panel.location) ?? ""
                    prefix: modelData.startsWith("epsg:") ? modelData.toUpperCase()
                        : panel.profiles?.coordinateFormatTitle(modelData) ?? ""
                }
            }
            CoordinateCopyRow {
                objectName: "copyPlaceCoordinatesMapLink"
                value: panel.shareMapUrl
            }
        }

        QQC.Label {
            objectName: panel.compactLayout ? "" : "placeCoordinates"
            visible: !panel.compactLayout
            Layout.fillWidth: true
            text: panel.coordinateSummary
            wrapMode: Text.Wrap
        }

        QQC.Button {
            objectName: "saveParkingReminder"
            Layout.fillWidth: true
            text: qsTr("Save calendar reminder")
            visible: panel.parkingReminderAvailable
            onClicked: panel.parkingReminderRequested()
        }

        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "readWikipedia"
                text: qsTr("Wikipedia")
                visible: panel.wikipedia
                onClicked: panel.wikipediaRequested()
            }
            QQC.Button {
                objectName: panel.compactLayout ? "" : "favoritePlace"
                text: qsTr("Add favorite")
                visible: !panel.compactLayout && panel.favoritesAvailable && !panel.saved
                onClicked: panel.favoriteRequested()
            }
            QQC.Button {
                objectName: panel.compactLayout ? "" : "markPlace"
                text: qsTr("Add map marker")
                visible: !panel.compactLayout && panel.markersAvailable
                onClicked: panel.markerRequested()
            }
            QQC.Button {
                objectName: panel.compactLayout ? "" : "parkingPlace"
                action: panel.compactLayout ? null : parking
                display: QQC.AbstractButton.TextOnly
                visible: !panel.compactLayout && parking.available
            }
            QQC.Button {
                objectName: panel.compactLayout ? "" : "sharePlace"
                text: qsTr("Share location")
                visible: !panel.compactLayout
                onClicked: shareDialog.open()
            }
            QQC.Button {
                objectName: "copyPlace"
                visible: !panel.compactLayout
                text: qsTr("Copy coordinates")
                enabled: panel.canCopyCoordinates
                onClicked: panel.copyPrimaryCoordinates()
            }
            QQC.ToolButton {
                id: otherFormats
                objectName: "copyOtherCoordinateFormat"
                visible: !panel.compactLayout && (panel.profiles?.coordinateFormatIds.length ?? 0) > 1
                text: "▾"
                Accessible.name: qsTr("Copy in another format")
                onClicked: formatsMenu.open()

                QQC.Menu {
                    id: formatsMenu
                    y: otherFormats.height
                    Instantiator {
                        model: panel.profiles?.coordinateFormatIds ?? []
                        onObjectAdded: (index, item) => formatsMenu.insertItem(index, item)
                        onObjectRemoved: (index, item) => formatsMenu.removeItem(item)
                        delegate: QQC.MenuItem {
                            required property string modelData
                            readonly property string formatted: panel.profiles?.formatCoordinates(modelData, panel.location) ?? ""
                            objectName: panel.compactLayout ? "" : "copyFormat-" + modelData
                            text: formatted || "—"
                            enabled: formatted.length > 0
                            onTriggered: panel.copyRequested(formatted)
                        }
                    }
                }
            }
            Repeater {
                model: panel.compactLayout ? null : panel.desktopActions
                delegate: QQC.Button {
                    required property PlaceAction modelData
                    objectName: modelData.objectName
                    action: modelData
                    display: QQC.AbstractButton.TextOnly
                    visible: modelData.available
                }
            }
            QQC.Button {
                objectName: panel.compactLayout ? "" : "routeToPlace"
                text: qsTr("Directions to")
                visible: !panel.compactLayout
                onClicked: panel.directionsToRequested()
            }
        }
    }
}
