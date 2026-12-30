pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: stopsPage

    required property RoutePlanner planner
    signal closeRequested()
    signal pointRequested(string point)
    signal sortRequested()
    objectName: "routeStopsPage"
    title: qsTranslate("Main", "Route stops")
    Component.onCompleted: stopsPage.planner.beginStopEdit()
    Component.onDestruction: stopsPage.planner.cancelStopEdit()
    actions: Kirigami.Action {
        objectName: "closeRouteStops"
        text: qsTranslate("Main", "Discard and return to map")
        icon.name: "go-previous"
        onTriggered: stopsPage.closeRequested()
    }

    ListView {
        model: stopsPage.planner.draftStops
        header: ColumnLayout {
            width: stopsPage.availableWidth
            QQC.Label {
                Layout.fillWidth: true
                padding: Kirigami.Units.smallSpacing
                wrapMode: Text.Wrap
                text: qsTranslate("Main", "From: %1\nTo: %2")
                    .arg(stopsPage.coordinateLabel(stopsPage.planner.draftStart, qsTranslate("Main", "My location")))
                    .arg(stopsPage.coordinateLabel(stopsPage.planner.draftDestination, qsTranslate("Main", "Not set")))
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                QQC.Button {
                    objectName: "replaceRouteStart"
                    Layout.fillWidth: true
                    text: qsTranslate("Main", "Change start")
                    onClicked: stopsPage.pointRequested("start")
                }
                QQC.Button {
                    objectName: "replaceRouteDestination"
                    Layout.fillWidth: true
                    text: qsTranslate("Main", "Change destination")
                    onClicked: stopsPage.pointRequested("destination")
                }
            }
            QQC.Button {
                objectName: "addRouteStop"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                text: qsTranslate("Main", "Add stop")
                onClicked: stopsPage.pointRequested("stop")
            }
            QQC.Button {
                objectName: "sortRouteStops"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                icon.name: "view-sort-ascending"
                text: qsTranslate("Main", "Sort by distance")
                enabled: stopsPage.planner.draftStops.length > 1
                onClicked: stopsPage.sortRequested()
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.Button {
                    objectName: "cancelRouteStops"
                    text: qsTranslate("Main", "Cancel")
                    Layout.fillWidth: true
                    onClicked: stopsPage.closeRequested()
                }
                QQC.Button {
                    objectName: "applyRouteStops"
                    text: qsTranslate("Main", "Apply")
                    Layout.fillWidth: true
                    onClicked: {
                        if (stopsPage.planner.applyStopEdit())
                            stopsPage.closeRequested()
                        else
                            staleStopEdit.visible = true
                    }
                }
            }
            QQC.Label {
                id: staleStopEdit
                objectName: "staleRouteStopEdit"
                Layout.fillWidth: true
                visible: false
                wrapMode: Text.Wrap
                text: qsTranslate("Main", "The route changed. Cancel and reopen route stops to edit the current route.")
            }
        }

        delegate: RowLayout {
            id: stop
            required property point modelData
            required property int index
            width: ListView.view.width
            height: Math.max(Kirigami.Units.gridUnit * 2.5, implicitHeight)

            QQC.Label {
                objectName: "routeStopLabel" + stop.index
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.smallSpacing
                wrapMode: Text.Wrap
                text: {
                    const stops = stopsPage.planner.draftStops
                    const name = stops.length ? stopsPage.planner.draftStopName(stop.modelData) : ""
                    const label = name.trim().length ? name
                        : qsTranslate("Main", "%1, %2").arg(stop.modelData.y.toFixed(5)).arg(stop.modelData.x.toFixed(5))
                    return qsTranslate("Main", "%1. %2").arg(stop.index + 1).arg(label)
                }
            }
            QQC.ToolButton {
                objectName: "moveRouteStopUp" + stop.index
                Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                Layout.fillHeight: true
                enabled: stop.index > 0
                text: "↑"
                Accessible.name: qsTranslate("Main", "Move stop %1 earlier").arg(stop.index + 1)
                onClicked: stopsPage.planner.moveStop(stop.index, stop.index - 1)
            }
            QQC.ToolButton {
                Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                Layout.fillHeight: true
                enabled: stop.index + 1 < stopsPage.planner.draftStops.length
                text: "↓"
                Accessible.name: qsTranslate("Main", "Move stop %1 later").arg(stop.index + 1)
                onClicked: stopsPage.planner.moveStop(stop.index, stop.index + 1)
            }
            QQC.ToolButton {
                objectName: "removeRouteStop" + stop.index
                Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                Layout.fillHeight: true
                text: "×"
                Accessible.name: qsTranslate("Main", "Remove stop %1").arg(stop.index + 1)
                onClicked: stopsPage.planner.removeStop(stop.index)
            }
        }
    }

    function coordinateLabel(coordinate, fallback) {
        return coordinate.isValid
            ? qsTranslate("Main", "%1, %2").arg(coordinate.latitude.toFixed(5)).arg(coordinate.longitude.toFixed(5))
            : fallback
    }
}
