pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Item {
    id: chooser
    objectName: "placeActionChooser"

    required property bool compactLayout
    required property bool routeStopsAvailable
    required property bool roadAvoidanceAvailable
    required property bool measurementAvailable
    required property bool parkingAvailable
    required property bool audioNoteAvailable
    required property bool trackWaypointsAvailable
    required property bool osmNotesAvailable
    required property bool osmPoiEditsAvailable
    required property bool parkedHere
    required property var trackWaypoint
    required property var osmPoi
    required property string placeName
    required property point location
    signal actionRequested(string action)
    signal routeStopPositionRequested(point location, int position)
    readonly property bool chooserVisible: actionsSheet.visible
    readonly property alias parkingAction: parking
    readonly property list<PlaceAction> desktopActions: [waypoint, audio, photo, video, note, editPoi,
                                                          deletePoi, measure, from, nearby, stop, avoid]
    readonly property string desktopActionOrder: desktopActions.map(action => action.objectName).join(",")

    function open() {
        actionsSheet.open()
    }

    function close() {
        actionsSheet.close()
        insertStopDialog.close()
    }

    component PlaceAction: QQC.Action {
        property bool available: true
        required property string glyph
    }

    PlaceAction {
        id: from
        objectName: "routeFromPlace"
        glyph: "place-from.svg"
        text: qsTranslate("PlacePanel", "Directions from")
        icon.name: "go-up"
        onTriggered: chooser.actionRequested("directionsFrom")
    }
    PlaceAction {
        id: nearby
        objectName: "searchNearbyPlace"
        glyph: ""
        icon.name: "edit-find"
        text: qsTranslate("PlacePanel", "Search nearby")
        onTriggered: chooser.actionRequested("searchNearby")
    }
    PlaceAction {
        id: waypoint
        objectName: "saveWaypointAtPlace"
        glyph: chooser.trackWaypoint.index !== undefined || chooser.trackWaypoint.id !== undefined
            ? "place-edit.svg" : "place-waypoint.svg"
        text: chooser.trackWaypoint.index !== undefined || chooser.trackWaypoint.id !== undefined
            ? qsTranslate("PlacePanel", "Edit waypoint") : qsTranslate("PlacePanel", "Add waypoint")
        icon.name: "pin"
        available: chooser.trackWaypoint.index !== undefined || chooser.trackWaypoint.id !== undefined
            || chooser.trackWaypointsAvailable
        onTriggered: chooser.actionRequested("trackWaypoint")
    }
    PlaceAction {
        id: measure
        objectName: "measureFromPlace"
        glyph: "place-measure.svg"
        text: qsTranslate("PlacePanel", "Measure distance")
        icon.name: "measure"
        available: chooser.measurementAvailable
        onTriggered: chooser.actionRequested("measure")
    }
    PlaceAction {
        id: avoid
        objectName: "avoidRoadAtPlace"
        glyph: "place-avoid.svg"
        text: qsTranslate("PlacePanel", "Avoid this road")
        icon.name: "dialog-warning"
        available: chooser.roadAvoidanceAvailable
        onTriggered: chooser.actionRequested("avoidRoad")
    }
    PlaceAction {
        id: stop
        objectName: "addRouteStop"
        glyph: "place-stop.svg"
        text: qsTranslate("PlacePanel", "Add route stop")
        icon.name: "routeplanning"
        available: chooser.routeStopsAvailable
        onTriggered: insertStopDialog.openFor(chooser.location)
    }
    PlaceAction {
        id: parking
        objectName: "parkingPlace"
        glyph: "place-parking.svg"
        text: chooser.parkedHere ? qsTranslate("PlacePanel", "Remove parking")
                                 : qsTranslate("PlacePanel", "Set parking position")
        icon.name: "flag"
        available: chooser.parkingAvailable
        onTriggered: chooser.actionRequested("parking")
    }
    PlaceAction {
        id: audio
        objectName: "recordAudioNoteAtPlace"
        glyph: "place-audio.svg"
        text: qsTranslate("PlacePanel", "Record audio note")
        icon.name: "media-record"
        available: chooser.audioNoteAvailable
        onTriggered: chooser.actionRequested("audioNote")
    }
    PlaceAction {
        id: photo
        objectName: "takePhotoNoteAtPlace"
        glyph: "place-photo.svg"
        text: qsTranslate("PlacePanel", "Take photo note")
        icon.name: "camera-photo"
        available: chooser.audioNoteAvailable
        onTriggered: chooser.actionRequested("photoNote")
    }
    PlaceAction {
        id: video
        objectName: "recordVideoNoteAtPlace"
        glyph: "place-video.svg"
        text: qsTranslate("PlacePanel", "Record video note")
        icon.name: "camera-video"
        available: chooser.audioNoteAvailable
        onTriggered: chooser.actionRequested("videoNote")
    }
    PlaceAction {
        id: note
        objectName: "addOsmNote"
        glyph: "place-note.svg"
        text: qsTranslate("PlacePanel", "Open an OSM note")
        icon.name: "document-new"
        available: chooser.osmNotesAvailable
        onTriggered: chooser.actionRequested("osmNote")
    }
    PlaceAction {
        id: editPoi
        objectName: "editOsmPoi"
        glyph: "place-edit.svg"
        text: chooser.osmPoi.id ? qsTranslate("PlacePanel", "Edit POI")
                                : qsTranslate("PlacePanel", "Add POI")
        icon.name: "document-edit"
        available: chooser.osmPoiEditsAvailable && (!!chooser.osmPoi.id || !chooser.placeName.length)
        onTriggered: chooser.actionRequested("osmPoi")
    }
    PlaceAction {
        id: deletePoi
        objectName: "deleteOsmPoi"
        glyph: "place-delete.svg"
        text: qsTranslate("PlacePanel", "Delete POI…")
        icon.name: "edit-delete"
        available: chooser.osmPoiEditsAvailable && !!chooser.osmPoi.id
        onTriggered: chooser.actionRequested("deleteOsmPoi")
    }

    InsertPlaceRouteStopDialog {
        id: insertStopDialog
        onPositionRequested: (location, position) => chooser.routeStopPositionRequested(location, position)
    }

    readonly property list<PlaceAction> secondaryActions: [from, nearby, waypoint, measure, avoid, stop,
                                                           parking, audio, photo, video, note, editPoi, deletePoi]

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
        background: Rectangle { color: Kirigami.Theme.backgroundColor }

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
                        model: chooser.compactLayout ? chooser.secondaryActions : null
                        delegate: QQC.Button {
                            id: tile
                            required property var modelData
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
                                    objectName: "placeActionGlyph"
                                    source: tile.modelData.glyph.length
                                          ? Qt.resolvedUrl("qrc:/qt/qml/Osmlin/" + tile.modelData.glyph)
                                        : tile.modelData.icon.name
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
                text: qsTranslate("PlacePanel", "Close")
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
}
