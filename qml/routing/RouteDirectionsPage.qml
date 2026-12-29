pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: directions
    required property var planner
    required property bool tracksAvailable
    signal elevationRequested()
    signal mapRequested()
    signal exportRequested()
    signal saveRequested()
    signal placeRequested(var location)
    signal legRequested(int index)
    signal maneuverRequested(var location, var caption)

    objectName: "routeDirectionsPage"
    title: directions.planner.publicTransport ? qsTranslate("Main", "Public transport") : qsTranslate("Main", "Directions")
    header: ColumnLayout {
        visible: directions.planner.publicTransport || directions.planner.routeAlternatives.length > 1
        QQC.ComboBox {
            objectName: "transitChoices"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            visible: directions.planner.publicTransport && count > 1
            Accessible.name: qsTranslate("Main", "Itinerary")
            model: directions.planner.transitChoices
            textRole: "title"
            currentIndex: directions.planner.transitIndex
            onActivated: directions.planner.transitIndex = currentIndex
        }
        QQC.ComboBox {
            objectName: "routeAlternativeChoices"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            visible: !directions.planner.publicTransport && count > 1
            enabled: !directions.planner.guiding && !directions.planner.guidancePaused
            Accessible.name: qsTranslate("Main", "Alternative route")
            model: directions.planner.routeAlternatives
            textRole: "label"
            currentIndex: directions.planner.routeAlternativeIndex
            onActivated: directions.planner.routeAlternativeIndex = currentIndex
        }
        QQC.Label {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            wrapMode: Text.Wrap
            visible: directions.planner.publicTransport
            text: directions.planner.summary
        }
        QQC.Label {
            objectName: "transitSingleInterval"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            wrapMode: Text.Wrap
            visible: directions.planner.transitChoices.length === 1
                     && (directions.planner.transitChoices[0].intervals ?? "").length > 0
            text: visible ? qsTranslate("Main", "Interval: %1").arg(directions.planner.transitChoices[0].intervals) : ""
        }
        QQC.Label {
            objectName: "transitScheduleNotice"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            wrapMode: Text.Wrap
            visible: directions.planner.publicTransport && directions.planner.state === RoutePlanner.Ready
                     && directions.planner.transitLegs.length > 0
            text: qsTranslate("Main", "osmlin does not currently show scheduled departure times.")
        }
    }
    actions: [
        Kirigami.Action {
            objectName: "routeElevationAction"
            text: qsTranslate("Main", "Elevation")
            icon.name: "office-chart-line"
            visible: !directions.planner.publicTransport
                     && (directions.planner.elevationChart.elevation?.length ?? 0) > 0
            onTriggered: directions.elevationRequested()
        },
        Kirigami.Action {
            objectName: "routeDirectionsMapAction"
            text: directions.planner.publicTransport ? qsTranslate("Main", "Show on map") : qsTranslate("Main", "Back to map")
            icon.name: "go-previous"
            onTriggered: directions.mapRequested()
        },
        Kirigami.Action {
            objectName: "exportDirectionsAction"
            text: qsTranslate("Main", "Save directions as PDF")
            icon.name: "application-pdf"
            visible: !directions.planner.publicTransport
            enabled: directions.planner.steps.length > 0
            onTriggered: directions.exportRequested()
        },
        Kirigami.Action {
            objectName: "saveRouteAction"
            text: qsTranslate("Main", "Save as GPX")
            icon.name: "document-save"
            visible: directions.tracksAvailable && !directions.planner.publicTransport
            enabled: directions.planner.canSaveTrack
            onTriggered: directions.saveRequested()
        }
    ]

    ListView {
        model: directions.planner.publicTransport ? directions.planner.transitLegs : directions.planner.steps
        QQC.Label {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.largeSpacing * 2
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: directions.planner.publicTransport && directions.planner.state !== RoutePlanner.Ready
            text: directions.planner.state === RoutePlanner.Calculating
                  ? qsTranslate("Main", "Updating itinerary…")
                  : directions.planner.error || qsTranslate("Main", "Itinerary is no longer available.")
        }
        delegate: QQC.ItemDelegate {
            id: direction
            objectName: "routeDirectionRow-" + index
            required property var modelData
            required property int index
            property bool stopsExpanded: false
            width: ListView.view.width
            text: modelData.title ?? modelData.instruction
            contentItem: ColumnLayout {
                QQC.Label {
                    objectName: "routeDirectionTitle-" + direction.index
                    Layout.fillWidth: true
                    text: direction.text
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    objectName: "routeDirectionDescription-" + direction.index
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: direction.modelData.description ?? ""
                    wrapMode: Text.Wrap
                    opacity: 0.75
                }
                QQC.Button {
                    objectName: "transitBoardingStop-" + direction.index
                    visible: directions.planner.publicTransport && !direction.modelData.walking
                             && (direction.modelData.stops?.length ?? 0) > 0
                    text: visible ? qsTranslate("Main", "Board: %1").arg(direction.modelData.stops[0].name || qsTranslate("Main", "Unnamed stop")) : ""
                    onClicked: {
                        directions.placeRequested(direction.modelData.stops[0].location)
                    }
                }
                QQC.Button {
                    objectName: "transitExpandStops-" + direction.index
                    visible: directions.planner.publicTransport && !direction.modelData.walking
                             && (direction.modelData.stops?.length ?? 0) > 2
                    text: direction.stopsExpanded ? qsTranslate("Main", "Hide intermediate stops")
                                                  : qsTranslate("Main", "Show intermediate stops")
                    onClicked: direction.stopsExpanded = !direction.stopsExpanded
                }
                Repeater {
                    model: direction.stopsExpanded ? direction.modelData.stops.slice(1, -1) : []
                    delegate: QQC.ItemDelegate {
                        required property var modelData
                        required property int index
                        objectName: "transitIntermediateStop-" + direction.index + "-" + index
                        Layout.fillWidth: true
                        text: modelData.name || qsTranslate("Main", "Unnamed stop")
                        onClicked: {
                            directions.placeRequested(modelData.location)
                        }
                    }
                }
                QQC.Button {
                    objectName: "transitAlightingStop-" + direction.index
                    visible: directions.planner.publicTransport && !direction.modelData.walking
                             && (direction.modelData.stops?.length ?? 0) > 1
                    text: visible ? qsTranslate("Main", "Exit: %1").arg(direction.modelData.stops[direction.modelData.stops.length - 1].name || qsTranslate("Main", "Unnamed stop")) : ""
                    onClicked: {
                        directions.placeRequested(direction.modelData.stops[direction.modelData.stops.length - 1].location)
                    }
                }
            }
            onClicked: {
                if (directions.planner.publicTransport)
                    directions.legRequested(index)
                else
                    directions.maneuverRequested(modelData.location, modelData.caption)
            }
        }
    }
}
