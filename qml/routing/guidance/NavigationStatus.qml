pragma ComponentBehavior: Bound
pragma Translator: "RoutePanel"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: status

    required property RoutePlanner planner
    required property var widgets

    signal repeatRequested
    signal arrivalTimeToggleRequested
    signal intermediateArrivalTimeToggleRequested

    function widgetEnabled(id: string): bool {
        return widgets.find(widget => widget.id === id)?.enabled ?? true
    }

    function widgetPosition(id: string, defaultPosition: int): int {
        const index = widgets.findIndex(widget => widget.id === id)
        return index >= 0 ? index : defaultPosition
    }

    GridLayout {
        Layout.fillWidth: true

        NavigationTurn {
            id: nextTurn
            objectName: "nextNavigationTurn"
            repeatEnabled: status.planner.guiding
            onRepeatRequested: status.repeatRequested()
            Layout.fillWidth: true
            Layout.column: 0
            Layout.row: status.widgetPosition("nextTurn", 0)
            visible: nextTurn.code.length > 0 && status.widgetEnabled("nextTurn")
            code: status.planner.navigation.turn ?? ""
            instruction: status.planner.navigation.instruction ?? status.planner.guidance
            distance: status.planner.navigation.turnDistance ?? ""
            accessibleName: distance.length ? qsTr("Next maneuver: %1, %2").arg(instruction).arg(distance)
                                            : qsTr("Next maneuver: %1").arg(instruction)
        }
        NavigationTurn {
            id: followingTurn
            objectName: "followingNavigationTurn"
            Layout.fillWidth: true
            Layout.column: 0
            Layout.row: status.widgetPosition("followingTurn", 1)
            visible: followingTurn.code.length > 0 && status.widgetEnabled("followingTurn")
            code: status.planner.navigation.followingTurn ?? ""
            instruction: status.planner.navigation.followingInstruction ?? ""
            distance: status.planner.navigation.followingDistance ?? ""
            accessibleName: distance.length ? qsTr("Following maneuver: %1, %2").arg(instruction).arg(distance)
                                            : qsTr("Following maneuver: %1").arg(instruction)
            compact: true
        }

        QQC.Label {
            objectName: "navigationStreetName"
            Layout.fillWidth: true
            Layout.column: 0
            Layout.row: status.widgetPosition("streetName", 2)
            text: status.planner.navigation.streetName ?? ""
            visible: status.planner.guiding && status.widgetEnabled("streetName") && text.length > 0
            wrapMode: Text.Wrap
        }

        RowLayout {
            objectName: "navigationLanes"
            Layout.fillWidth: true
            Layout.column: 0
            Layout.row: status.widgetPosition("lanes", 2)
            visible: laneArrows.count > 0 && status.widgetEnabled("lanes")
            spacing: Kirigami.Units.smallSpacing

            Repeater {
                id: laneArrows
                model: status.planner.navigation.lanes ?? []
                Item {
                    id: lane
                    objectName: "navigationLane-" + index
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 1.65
                    Layout.maximumWidth: Layout.preferredWidth
                    Layout.preferredHeight: Layout.preferredWidth
                    Accessible.role: Accessible.Graphic
                    Accessible.name: modelData.recommended
                        ? qsTr("Recommended lane %1").arg(index + 1)
                        : qsTr("Lane %1").arg(index + 1)
                    Accessible.description: modelData.instructions.join(", ")

                    Repeater {
                        model: lane.modelData.turns
                        TurnArrow {
                            required property string modelData
                            required property int index
                            anchors.fill: parent
                            code: modelData
                            z: index === 0 ? 1 : 0
                            color: index === 0 && lane.modelData.recommended
                                ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                        }
                    }
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                text: status.planner.navigation.laneDistance ?? ""
            }
        }
        }

    GridLayout {
        Layout.fillWidth: true
        visible:
            (navigationDistance.text.length > 0 && status.widgetEnabled("distance"))
            || (navigationTime.text.length > 0 && status.widgetEnabled("time"))
            || (intermediateDistance.text.length > 0 && status.widgetEnabled("intermediate_distance"))
            || (intermediateTime.text.length > 0 && status.widgetEnabled("time_to_intermediate"))
            || (navigationSpeed.text.length > 0 && status.widgetEnabled("speed"))
            || (speedLimit.limit.length > 0 && status.widgetEnabled("speedLimit"))

        QQC.Label {
            id: navigationDistance
            objectName: "navigationDistance"
            Layout.fillWidth: true
            Layout.row: 0
            Layout.column: status.widgetPosition("distance", 0)
            text: status.planner.navigation.remaining ?? ""
            visible: text.length > 0 && status.widgetEnabled("distance")
            Accessible.name: qsTr("Distance to destination: %1").arg(text)
        }
        QQC.ToolButton {
            id: navigationTime
            objectName: "navigationTime"
            Layout.row: 0
            Layout.column: status.widgetPosition("time", 1)
            text: status.planner.showArrivalTime ? status.planner.navigation.arrival ?? ""
                                                : status.planner.navigation.timeLeft ?? ""
            visible: text.length > 0 && status.widgetEnabled("time")
            Accessible.name: status.planner.showArrivalTime ? qsTr("Arrival time: %1").arg(text)
                                                           : qsTr("Time to destination: %1").arg(text)
            onClicked: status.arrivalTimeToggleRequested()
        }
        QQC.Label {
            id: intermediateDistance
            objectName: "navigationIntermediateDistance"
            Layout.row: 0
            Layout.column: status.widgetPosition("intermediate_distance", 2)
            text: status.planner.navigation.intermediateDistance ?? ""
            visible: text.length > 0 && status.widgetEnabled("intermediate_distance")
            Accessible.name: qsTr("Distance to intermediate destination: %1").arg(text)
        }
        QQC.ToolButton {
            id: intermediateTime
            objectName: "navigationIntermediateTime"
            Layout.row: 0
            Layout.column: status.widgetPosition("time_to_intermediate", 3)
            text: status.planner.showIntermediateArrivalTime ? status.planner.navigation.intermediateArrival ?? ""
                : status.planner.navigation.intermediateTimeLeft ?? ""
            visible: text.length > 0 && status.widgetEnabled("time_to_intermediate")
            Accessible.name: status.planner.showIntermediateArrivalTime
                ? qsTr("Intermediate arrival time: %1").arg(text)
                : qsTr("Time to intermediate destination: %1").arg(text)
            onClicked: status.intermediateArrivalTimeToggleRequested()
        }
        Rectangle {
            id: speedLimit
            objectName: "navigationSpeedLimit"
            Layout.row: 0
            Layout.column: status.widgetPosition("speedLimit", 2)
            property string limit: status.planner.navigation.speedLimit ?? ""
            visible: limit.length > 0 && status.widgetEnabled("speedLimit")
            implicitWidth: Kirigami.Units.gridUnit * 2
            implicitHeight: implicitWidth
            radius: width / 2
            border.width: 3
            border.color: "#bd2328"
            color: "white"
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Speed limit: %1").arg(status.planner.navigation.speedLimitText ?? "")

            QQC.Label {
                anchors.centerIn: parent
                text: speedLimit.limit
                color: "black"
                font.bold: true
            }
        }
        QQC.Label {
            id: navigationSpeed
            objectName: "navigationSpeed"
            Layout.row: 0
            Layout.column: status.widgetPosition("speed", 3)
            text: status.planner.navigation.speed ?? ""
            visible: text.length > 0 && status.widgetEnabled("speed")
            color: status.planner.navigation.speedLimitAlert === "exceeded" ? Kirigami.Theme.negativeTextColor
                : status.planner.navigation.speedLimitAlert === "warning" ? Kirigami.Theme.neutralTextColor
                : Kirigami.Theme.textColor
            Accessible.name: qsTr("Current speed: %1").arg(text)
        }
    }
}
