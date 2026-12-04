pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Pane {
    id: panel
    objectName: "placePanel"

    required property bool favoritesAvailable
    required property bool markersAvailable
    required property bool routeStopsAvailable
    required property bool roadAvoidanceAvailable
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
    property string detail
    property int mapZoom: 15
    property bool saved: false
    property bool wikipedia: false
    property bool historical: false
    property bool opened: false

    signal closed
    signal copyRequested(string formatted)
    signal favoriteRequested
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
    }

    Timer {
        interval: 1000
        repeat: true
        running: panel.opened && panel.parkedHere
        onTriggered: panel.parkingNow = Date.now()
    }

    readonly property string primaryCoordinateId: profiles ? profiles.coordinateFormatIds[0] : ""
    readonly property string primaryCoordinates: profiles ? profiles.formatCoordinates(primaryCoordinateId, location) : ""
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
        shareDialog.close()
        contactDialog.close()
        insertStopDialog.close()
        location = coordinates
        placeName = name
        placeAddress = ""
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

    contentItem: ColumnLayout {
        RowLayout {
            Layout.fillWidth: true

            QQC.Label {
                id: placeHeading
                objectName: "placeName"
                Accessible.role: Accessible.Heading
                Layout.fillWidth: true
                font.bold: true
                text: panel.placeName || qsTr("Location")
                elide: Text.ElideRight
            }
            QQC.Button {
                objectName: "closePlace"
                Accessible.name: qsTr("Close place details")
                icon.name: "window-close"
                text: qsTr("Close")
                onClicked: panel.dismiss()
            }
        }

        QQC.Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: panel.parkedHere ? panel.parkingDetails : panel.detail
            wrapMode: Text.Wrap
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

        QQC.Label {
            objectName: "placeCoordinates"
            Layout.fillWidth: true
            text: panel.profiles ? panel.primaryCoordinates || "—"
                : qsTr("%1, %2").arg(panel.location.y.toFixed(6)).arg(panel.location.x.toFixed(6))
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
                objectName: "favoritePlace"
                text: qsTr("Add favorite")
                visible: panel.favoritesAvailable && !panel.saved
                onClicked: panel.favoriteRequested()
            }
            QQC.Button {
                objectName: "markPlace"
                text: qsTr("Add map marker")
                visible: panel.markersAvailable
                onClicked: panel.markerRequested()
            }
            QQC.Button {
                objectName: "parkingPlace"
                text: panel.parkedHere ? qsTr("Remove parking") : qsTr("Set parking position")
                visible: panel.parkingAvailable
                onClicked: panel.parkingRequested()
            }
            QQC.Button {
                objectName: "sharePlace"
                text: qsTr("Share location")
                onClicked: shareDialog.open()
            }
            QQC.Button {
                objectName: "copyPlace"
                text: qsTr("Copy coordinates")
                enabled: panel.canCopyCoordinates
                onClicked: panel.copyPrimaryCoordinates()
            }
            QQC.ToolButton {
                id: otherFormats
                objectName: "copyOtherCoordinateFormat"
                visible: (panel.profiles?.coordinateFormatIds.length ?? 0) > 1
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
                            objectName: "copyFormat-" + modelData
                            text: formatted || "—"
                            enabled: formatted.length > 0
                            onTriggered: panel.copyRequested(formatted)
                        }
                    }
                }
            }
            QQC.Button {
                objectName: "saveWaypointAtPlace"
                text: panel.trackWaypoint.index !== undefined || panel.trackWaypoint.id !== undefined
                    ? qsTr("Edit waypoint") : qsTr("Add waypoint")
                visible: panel.trackWaypoint.index !== undefined || panel.trackWaypoint.id !== undefined
                    || panel.trackWaypointsAvailable
                onClicked: panel.trackWaypointRequested()
            }
            QQC.Button {
                objectName: "recordAudioNoteAtPlace"
                text: qsTr("Record audio note")
                visible: panel.audioNoteAvailable
                onClicked: panel.audioNoteRequested()
            }
            QQC.Button {
                objectName: "takePhotoNoteAtPlace"
                text: qsTr("Take photo note")
                visible: panel.audioNoteAvailable
                onClicked: panel.photoNoteRequested()
            }
            QQC.Button {
                objectName: "recordVideoNoteAtPlace"
                text: qsTr("Record video note")
                visible: panel.audioNoteAvailable
                onClicked: panel.videoNoteRequested()
            }
            QQC.Button {
                objectName: "addOsmNote"
                text: qsTr("Open an OSM note")
                visible: panel.osmNotesAvailable
                onClicked: panel.osmNoteRequested()
            }
            QQC.Button {
                objectName: "editOsmPoi"
                text: panel.osmPoi.id ? qsTr("Edit POI") : qsTr("Add POI")
                visible: panel.osmPoiEditsAvailable && (!!panel.osmPoi.id || !panel.placeName.length)
                onClicked: panel.osmPoiRequested()
            }
            QQC.Button {
                objectName: "deleteOsmPoi"
                text: qsTr("Delete POI…")
                visible: panel.osmPoiEditsAvailable && !!panel.osmPoi.id
                onClicked: panel.osmPoiDeletionRequested()
            }
            QQC.Button {
                objectName: "measureFromPlace"
                text: qsTr("Measure distance")
                visible: panel.measurementAvailable
                onClicked: panel.measureRequested()
            }
            QQC.Button {
                objectName: "routeFromPlace"
                text: qsTr("Directions from")
                onClicked: panel.directionsFromRequested()
            }
            QQC.Button {
                objectName: "routeToPlace"
                text: qsTr("Directions to")
                onClicked: panel.directionsToRequested()
            }
            QQC.Button {
                objectName: "addRouteStop"
                text: qsTr("Add route stop")
                visible: panel.routeStopsAvailable
                onClicked: {
                    insertStopDialog.selectedLocation = panel.location
                    insertStopDialog.open()
                }
            }
            QQC.Button {
                objectName: "avoidRoadAtPlace"
                text: qsTr("Avoid this road")
                visible: panel.roadAvoidanceAvailable
                onClicked: panel.avoidRoadRequested()
            }
        }
    }
}
