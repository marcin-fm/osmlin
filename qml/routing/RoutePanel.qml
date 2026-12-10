pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Pane {
    id: panel
    objectName: "routePanel"

    required property RoutePlanner planner
    property bool compactLayout: false
    property bool simulating: false
    property var widgets: []
    required property MapLocation location
    readonly property bool planningFooter: compactLayout && planner.hasDestination
        && !planner.resumePending && !planner.arrivalPending && !planner.guiding && !planner.guidancePaused
    readonly property bool editableEndpoints: planningFooter && !planner.followingTrack && !planner.publicTransport
        && (planner.state === RoutePlanner.PickStart || planner.state === RoutePlanner.Ready
            || planner.state === RoutePlanner.Failed)
    readonly property color planningAccent: Kirigami.Theme.backgroundColor.hslLightness < 0.5
        ? "#ffae25" : "#915000"
    readonly property bool routeOptionsAvailable: planner.usesOfflineRouter || planner.publicTransport
    signal directionsRequested
    signal stopsRequested
    signal editRoutePointRequested(string point)
    signal optionsRequested
    signal showTransitRequested
    signal findParkingRequested

    visible: planner.state !== RoutePlanner.Idle || planner.resumePending

    function widgetEnabled(id: string): bool {
        return widgets.find(widget => widget.id === id)?.enabled ?? true
    }

    function widgetPosition(id: string, defaultPosition: int): int {
        const index = widgets.findIndex(widget => widget.id === id)
        return index >= 0 ? index : defaultPosition
    }

    function coordinateLabel(coordinate): string {
        return qsTr("%1, %2").arg(coordinate.latitude.toFixed(5)).arg(coordinate.longitude.toFixed(5))
    }

    component EndpointButton: QQC.ItemDelegate {
        id: endpoint
        required property string heading
        required property url glyph
        Layout.fillWidth: true
        Layout.minimumHeight: 48
        Accessible.name: qsTr("%1 %2").arg(heading).arg(text)

        contentItem: RowLayout {
            spacing: Kirigami.Units.largeSpacing
            Image {
                source: endpoint.glyph
                sourceSize.width: 24
                sourceSize.height: 24
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                QQC.Label {
                    text: endpoint.heading
                    font: Kirigami.Theme.smallFont
                    color: Qt.alpha(endpoint.palette.text, 0.75)
                }
                QQC.Label {
                    text: endpoint.text
                    color: endpoint.palette.text
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }
        }
    }

    component EndpointAction: QQC.ToolButton {
        id: action
        required property string glyph
        Layout.preferredWidth: 44
        Layout.minimumHeight: 44
        Accessible.name: text
        QQC.ToolTip.visible: hovered
        QQC.ToolTip.text: text

        contentItem: Item {
            Kirigami.Icon {
                anchors.centerIn: parent
                width: 24
                height: 24
                source: action.glyph
                isMask: true
                // Kirigami dims disabled icons itself. Start from the enabled foreground.
                color: panel.Kirigami.Theme.textColor
            }
        }

        background: Rectangle {
            anchors.centerIn: parent
            width: 36
            height: width
            radius: width / 2
            border.color: action.visualFocus ? action.palette.highlight
                : Qt.alpha(action.palette.buttonText, 0.24)
            border.width: action.visualFocus ? 2 : 1
            color: action.down || action.hovered ? Qt.alpha(action.palette.highlight, 0.20) : "transparent"
        }
    }

    contentItem: ColumnLayout {
        ColumnLayout {
            visible: panel.planner.resumePending
            Layout.fillWidth: true
            QQC.Label {
                objectName: "savedNavigationHeading"
                text: qsTr("Resume saved navigation?")
                Layout.fillWidth: true
                Accessible.role: Accessible.Heading
            }
            QQC.Label {
                text: panel.planner.resumeProblem
                visible: text.length > 0
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                QQC.Button {
                    objectName: "resumeSavedNavigation"
                    text: qsTr("Resume")
                    onClicked: panel.planner.resumeSavedNavigation()
                }
                QQC.Button {
                    objectName: "discardSavedNavigation"
                    text: qsTr("Discard")
                    onClicked: panel.planner.discardSavedNavigation()
                }
            }
        }
        ColumnLayout {
            visible: panel.planner.arrivalPending
            Layout.fillWidth: true
            QQC.Label {
                objectName: "arrivalHeading"
                text: qsTr("You have arrived.")
                Layout.fillWidth: true
                Accessible.role: Accessible.Heading
            }
            QQC.Label {
                objectName: "arrivalError"
                text: panel.planner.arrivalError
                visible: text.length > 0
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Accessible.role: Accessible.AlertMessage
            }
            ColumnLayout {
                Layout.fillWidth: true
                QQC.Button {
                    objectName: "finishArrival"
                    text: qsTr("Finish navigation")
                    Layout.fillWidth: true
                    onClicked: panel.planner.finishArrival()
                }
                QQC.Button {
                    objectName: "continueAfterArrival"
                    text: qsTr("Continue")
                    Layout.fillWidth: true
                    onClicked: panel.planner.continueAfterArrival()
                }
                QQC.Button {
                    objectName: "recalculateAfterArrival"
                    text: qsTr("Recalculate")
                    Layout.fillWidth: true
                    onClicked: panel.planner.recalculateAfterArrival()
                }
            }
            QQC.Button {
                objectName: "findParkingAfterArrival"
                visible: ["car", "truck", "motorcycle"].includes(panel.planner.profile)
                text: qsTr("Find parking")
                onClicked: panel.findParkingRequested()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !panel.planner.arrivalPending

            QQC.ComboBox {
                id: routeProfile
                objectName: "routeProfile"
                visible: !panel.planner.guiding
                Accessible.name: qsTr("Travel profile")
                FontMetrics {
                    id: profileFontMetrics
                    font: routeProfile.font
                }
                popup.width: Math.min(panel.width, Math.max(180, routeProfile.width,
                    ...routeProfile.model.map(profile => profileFontMetrics.advanceWidth(profile.name)
                        + 2 * Kirigami.Units.gridUnit)))
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "routeProfile-" + modelData.id
                    width: ListView.view.width
                    text: modelData.name
                    highlighted: modelData.id === panel.planner.selectedApplicationProfile
                    Accessible.name: modelData.name
                    Accessible.checkable: true
                    Accessible.checked: highlighted
                }
                textRole: "name"
                valueRole: "id"
                model: panel.planner.followingTrack
                    ? panel.planner.routingApplicationProfiles.filter(profile => profile.routingProfile !== "public_transport")
                    : panel.planner.routingApplicationProfiles
                currentValue: panel.planner.selectedApplicationProfile
                onActivated: panel.planner.selectedApplicationProfile = currentValue
            }

            Item { Layout.fillWidth: true }

            QQC.ToolButton {
                objectName: panel.planningFooter ? "" : "routeOptions"
                visible: !panel.planningFooter && !panel.planner.guiding && panel.routeOptionsAvailable
                icon.name: "configure"
                text: qsTr("Route options")
                display: QQC.AbstractButton.IconOnly
                onClicked: panel.optionsRequested()
                QQC.ToolTip.visible: hovered
                QQC.ToolTip.text: text
            }
            QQC.ToolButton {
                objectName: "routeVoice"
                visible: panel.planner.guiding
                text: panel.planner.voiceMuted ? qsTr("Unmute") : qsTr("Mute")
                Accessible.name: panel.planner.voiceMuted ? qsTr("Unmute voice guidance") : qsTr("Mute voice guidance")
                onClicked: panel.planner.voiceMuted = !panel.planner.voiceMuted
            }
            QQC.ToolButton {
                objectName: panel.editableEndpoints ? "" : "reverseRoute"
                Accessible.name: qsTr("Reverse route")
                visible: !panel.editableEndpoints && panel.planner.state === RoutePlanner.Ready
                    && !panel.planner.guiding && !panel.planner.guidancePaused
                text: qsTr("Reverse")
                onClicked: panel.planner.reverse()
            }
            QQC.ToolButton {
                objectName: panel.planningFooter ? "" : "clearRoute"
                visible: !panel.planningFooter
                Accessible.name: qsTr("Clear route")
                text: qsTr("Clear")
                onClicked: panel.planner.clear()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: panel.editableEndpoints
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                EndpointButton {
                    objectName: "planRouteFrom"
                    heading: qsTr("From:")
                    glyph: "route-start-flag.svg"
                    text: panel.planner.routeStart.isValid
                        ? panel.coordinateLabel(panel.planner.routeStart) : qsTr("Select start")
                    onClicked: panel.editRoutePointRequested("start")
                }
                EndpointAction {
                    objectName: panel.editableEndpoints ? "reverseRoute" : ""
                    text: qsTr("Reverse route")
                    glyph: Qt.resolvedUrl("route-reverse.svg").toString()
                    enabled: panel.planner.state === RoutePlanner.Ready
                    onClicked: panel.planner.reverse()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 44
                Layout.rightMargin: 44
                implicitHeight: 1
                color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
            }

            RowLayout {
                Layout.fillWidth: true
                EndpointButton {
                    objectName: "planRouteTo"
                    heading: qsTr("To:")
                    glyph: "route-destination-flag.svg"
                    text: panel.planner.routeDestination.isValid ? panel.coordinateLabel(panel.planner.routeDestination) : ""
                    onClicked: panel.editRoutePointRequested("destination")
                }
                EndpointAction {
                    objectName: "planRouteAddStop"
                    text: qsTr("Add stop")
                    glyph: "list-add"
                    onClicked: panel.editRoutePointRequested("stop")
                }
            }
        }

        QQC.ComboBox {
            objectName: "routeAlternative"
            Layout.fillWidth: true
            visible: panel.planner.state === RoutePlanner.Ready && !panel.planner.guiding && !panel.planner.guidancePaused
                     && panel.planner.routeAlternatives.length > 1
            Accessible.name: qsTr("Alternative route")
            textRole: "label"
            model: panel.planner.routeAlternatives
            currentIndex: panel.planner.routeAlternativeIndex
            onActivated: panel.planner.routeAlternativeIndex = currentIndex
        }

        RowLayout {
            visible: panel.planner.followingTrack && panel.planner.trackReverse
                     && panel.planner.trackHasSavedRoute && !panel.planner.guiding && !panel.planner.guidancePaused
            Layout.fillWidth: true
            QQC.Label {
                text: qsTr("Reverse mode")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            QQC.ComboBox {
                objectName: "trackReverseMode"
                Accessible.name: qsTr("Reverse mode")
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property string modelData
                    objectName: "trackReverseOption-" + index
                    text: modelData
                    width: ListView.view.width
                }
                model: [qsTr("Original track"), qsTr("Recalculate route")]
                currentIndex: panel.planner.trackRecalculateReverse ? 1 : 0
                onActivated: panel.planner.trackRecalculateReverse = currentIndex === 1
            }
        }

        RowLayout {
            visible: panel.planner.followingTrack && !panel.planner.guiding && !panel.planner.guidancePaused
            Layout.fillWidth: true

            QQC.Label {
                text: qsTr("Point of the track to navigate")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            QQC.ComboBox {
                objectName: "trackStartMode"
                Accessible.name: qsTr("Point of the track to navigate")
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property string modelData
                    objectName: "trackStartOption-" + index
                    text: modelData
                    width: ListView.view.width
                }
                model: [qsTr("Start of the track"), qsTr("Nearest point")]
                currentIndex: panel.planner.trackFromBeginning ? 0 : 1
                onActivated: panel.planner.trackFromBeginning = currentIndex === 0
            }
        }

        RowLayout {
            visible: panel.planner.followingTrack && panel.planner.usesOfflineRouter
                     && !panel.planner.guiding && !panel.planner.guidancePaused
            Layout.fillWidth: true

            QQC.Label {
                text: panel.planner.trackUsesRoutePoints ? qsTr("Connect track points as") : qsTr("Navigation type")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            QQC.ComboBox {
                objectName: "trackConnectionMode"
                Accessible.name: panel.planner.trackUsesRoutePoints ? qsTr("Connect track points as") : qsTr("Navigation type")
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property var modelData
                    objectName: "trackConnectionOption-" + index
                    text: modelData.label
                    width: ListView.view.width
                }
                textRole: "label"
                valueRole: "id"
                model: [{id: "straight", label: qsTr("Straight line")},
                        {id: "offline", label: panel.planner.profiles.find(
                             profile => profile.id === panel.planner.profile)?.name ?? qsTr("Offline route")}]
                currentValue: panel.planner.trackUsesRoutePoints
                              ? (panel.planner.trackConnectRoutePointsStraight ? "straight" : "offline")
                              : (panel.planner.trackRouteConnections ? "offline" : "straight")
                onActivated: {
                    if (panel.planner.trackUsesRoutePoints)
                        panel.planner.trackConnectRoutePointsStraight = currentValue === "straight"
                    else
                        panel.planner.trackRouteConnections = currentValue === "offline"
                }
            }
        }

        QQC.Label {
            objectName: "trackConnectionWarning"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: panel.planner.followingTrack && panel.planner.routeWarning.length > 0
            text: panel.planner.routeWarning
        }

        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: !panel.planner.guiding || !panel.planner.navigation.turn
                || !panel.widgetEnabled("nextTurn")
            text: {
                switch (panel.planner.state) {
                case RoutePlanner.PickStart:
                    return qsTr("Tap the map to set the start.")
                case RoutePlanner.PickDestination:
                    return qsTr("Tap the map to set the destination.")
                case RoutePlanner.Calculating:
                    return qsTr("Calculating offline route…")
                case RoutePlanner.Ready:
                    return panel.planner.guidance || panel.planner.summary
                case RoutePlanner.Failed:
                    return qsTr("Adjust your route and try again.")
                default:
                    return ""
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true

            NavigationTurn {
                id: nextTurn
                objectName: "nextNavigationTurn"
                repeatEnabled: panel.planner.guiding
                onRepeatRequested: panel.planner.repeatDirection()
                Layout.fillWidth: true
                Layout.column: 0
                Layout.row: panel.widgetPosition("nextTurn", 0)
                visible: nextTurn.code.length > 0 && panel.widgetEnabled("nextTurn")
                code: panel.planner.navigation.turn ?? ""
                instruction: panel.planner.navigation.instruction ?? panel.planner.guidance
                distance: panel.planner.navigation.turnDistance ?? ""
                accessibleName: distance.length ? qsTr("Next maneuver: %1, %2").arg(instruction).arg(distance)
                                                : qsTr("Next maneuver: %1").arg(instruction)
            }
            NavigationTurn {
                id: followingTurn
                objectName: "followingNavigationTurn"
                Layout.fillWidth: true
                Layout.column: 0
                Layout.row: panel.widgetPosition("followingTurn", 1)
                visible: followingTurn.code.length > 0 && panel.widgetEnabled("followingTurn")
                code: panel.planner.navigation.followingTurn ?? ""
                instruction: panel.planner.navigation.followingInstruction ?? ""
                distance: panel.planner.navigation.followingDistance ?? ""
                accessibleName: distance.length ? qsTr("Following maneuver: %1, %2").arg(instruction).arg(distance)
                                                : qsTr("Following maneuver: %1").arg(instruction)
                compact: true
            }

            QQC.Label {
                objectName: "navigationStreetName"
                Layout.fillWidth: true
                Layout.column: 0
                Layout.row: panel.widgetPosition("streetName", 2)
                text: panel.planner.navigation.streetName ?? ""
                visible: panel.planner.guiding && panel.widgetEnabled("streetName") && text.length > 0
                wrapMode: Text.Wrap
            }

            RowLayout {
                objectName: "navigationLanes"
                Layout.fillWidth: true
                Layout.column: 0
                Layout.row: panel.widgetPosition("lanes", 2)
                visible: laneArrows.count > 0 && panel.widgetEnabled("lanes")
                spacing: Kirigami.Units.smallSpacing

                Repeater {
                    id: laneArrows
                    model: panel.planner.navigation.lanes ?? []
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
                    text: panel.planner.navigation.laneDistance ?? ""
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            visible:
                (navigationDistance.text.length > 0 && panel.widgetEnabled("distance"))
                || (navigationTime.text.length > 0 && panel.widgetEnabled("time"))
                || (intermediateDistance.text.length > 0 && panel.widgetEnabled("intermediate_distance"))
                || (intermediateTime.text.length > 0 && panel.widgetEnabled("time_to_intermediate"))
                || (navigationSpeed.text.length > 0 && panel.widgetEnabled("speed"))
                || (speedLimit.limit.length > 0 && panel.widgetEnabled("speedLimit"))

            QQC.Label {
                id: navigationDistance
                objectName: "navigationDistance"
                Layout.fillWidth: true
                Layout.row: 0
                Layout.column: panel.widgetPosition("distance", 0)
                text: panel.planner.navigation.remaining ?? ""
                visible: text.length > 0 && panel.widgetEnabled("distance")
                Accessible.name: qsTr("Distance to destination: %1").arg(text)
            }
            QQC.ToolButton {
                id: navigationTime
                objectName: "navigationTime"
                Layout.row: 0
                Layout.column: panel.widgetPosition("time", 1)
                text: panel.planner.showArrivalTime ? panel.planner.navigation.arrival ?? ""
                                                    : panel.planner.navigation.timeLeft ?? ""
                visible: text.length > 0 && panel.widgetEnabled("time")
                Accessible.name: panel.planner.showArrivalTime ? qsTr("Arrival time: %1").arg(text)
                                                               : qsTr("Time to destination: %1").arg(text)
                onClicked: panel.planner.showArrivalTime = !panel.planner.showArrivalTime
            }
            QQC.Label {
                id: intermediateDistance
                objectName: "navigationIntermediateDistance"
                Layout.row: 0
                Layout.column: panel.widgetPosition("intermediate_distance", 2)
                text: panel.planner.navigation.intermediateDistance ?? ""
                visible: text.length > 0 && panel.widgetEnabled("intermediate_distance")
                Accessible.name: qsTr("Distance to intermediate destination: %1").arg(text)
            }
            QQC.ToolButton {
                id: intermediateTime
                objectName: "navigationIntermediateTime"
                Layout.row: 0
                Layout.column: panel.widgetPosition("time_to_intermediate", 3)
                text: panel.planner.showIntermediateArrivalTime ? panel.planner.navigation.intermediateArrival ?? ""
                    : panel.planner.navigation.intermediateTimeLeft ?? ""
                visible: text.length > 0 && panel.widgetEnabled("time_to_intermediate")
                Accessible.name: panel.planner.showIntermediateArrivalTime
                    ? qsTr("Intermediate arrival time: %1").arg(text)
                    : qsTr("Time to intermediate destination: %1").arg(text)
                onClicked: panel.planner.showIntermediateArrivalTime = !panel.planner.showIntermediateArrivalTime
            }
            Rectangle {
                id: speedLimit
                objectName: "navigationSpeedLimit"
                Layout.row: 0
                Layout.column: panel.widgetPosition("speedLimit", 2)
                property string limit: panel.planner.navigation.speedLimit ?? ""
                visible: limit.length > 0 && panel.widgetEnabled("speedLimit")
                implicitWidth: Kirigami.Units.gridUnit * 2
                implicitHeight: implicitWidth
                radius: width / 2
                border.width: 3
                border.color: "#bd2328"
                color: "white"
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Speed limit: %1").arg(panel.planner.navigation.speedLimitText ?? "")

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
                Layout.column: panel.widgetPosition("speed", 3)
                text: panel.planner.navigation.speed ?? ""
                visible: text.length > 0 && panel.widgetEnabled("speed")
                color: panel.planner.navigation.speedLimitAlert === "exceeded" ? Kirigami.Theme.negativeTextColor
                    : panel.planner.navigation.speedLimitAlert === "warning" ? Kirigami.Theme.neutralTextColor
                    : Kirigami.Theme.textColor
                Accessible.name: qsTr("Current speed: %1").arg(text)
            }
        }

        Kirigami.InlineMessage {
            objectName: "routeError"
            Layout.fillWidth: true
            visible: panel.planner.error.length > 0
            type: Kirigami.MessageType.Error
            text: panel.planner.error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        Flow {
            Layout.fillWidth: true
            visible: !panel.planner.arrivalPending
                     && (panel.planner.state === RoutePlanner.Ready || panel.planner.state === RoutePlanner.Failed)
            spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "routeStops"
                text: qsTr("Route stops (%1)").arg(panel.planner.stops.length)
                visible: !panel.planner.guiding && !panel.planner.guidancePaused
                    && panel.planner.hasDestination && !panel.planner.followingTrack && !panel.planner.publicTransport
                onClicked: panel.stopsRequested()
            }
            QQC.Button {
                text: qsTr("Change destination")
                visible: panel.planner.state === RoutePlanner.Failed && !panel.planner.followingTrack
                onClicked: panel.planner.changeDestination()
            }
            QQC.Button {
                objectName: "routeDirections"
                text: qsTr("Directions")
                visible: panel.planner.state === RoutePlanner.Ready
                onClicked: panel.directionsRequested()
            }
            QQC.Button {
                objectName: "showTransitOnMap"
                text: qsTr("Show on map")
                visible: panel.planner.publicTransport && panel.planner.state === RoutePlanner.Ready
                onClicked: panel.showTransitRequested()
            }
            QQC.Button {
                objectName: panel.planningFooter ? "" : "startGuidance"
                visible: !panel.planningFooter && !panel.planner.publicTransport && panel.location !== null
                    && panel.planner.state === RoutePlanner.Ready
                text: panel.simulating ? qsTr("Stop simulation")
                    : panel.planner.guiding ? qsTr("Stop navigation")
                    : panel.planner.guidancePaused ? qsTr("Continue navigation") : qsTr("Start navigation")
                onClicked: panel.planner.guiding ? panel.planner.stopGuidance() : panel.planner.startGuidance()
            }
            QQC.Button {
                text: qsTr("Stop navigation")
                visible: panel.planner.guidancePaused
                onClicked: panel.planner.clear()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            visible: panel.planningFooter
            color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
        }

        RowLayout {
            visible: panel.planningFooter && (!panel.planner.publicTransport || panel.routeOptionsAvailable)
            Layout.fillWidth: true

            QQC.ToolButton {
                objectName: "routePlanningVoice"
                visible: !panel.planner.publicTransport
                icon.name: panel.planner.voiceMuted ? "audio-volume-muted" : "audio-volume-high"
                text: panel.planner.voiceMuted ? qsTr("Off") : qsTr("On")
                Accessible.name: panel.planner.voiceMuted ? qsTr("Unmute voice guidance") : qsTr("Mute voice guidance")
                Layout.minimumHeight: 44
                onClicked: panel.planner.voiceMuted = !panel.planner.voiceMuted
            }
            Item { Layout.fillWidth: true }
            QQC.ToolButton {
                objectName: panel.planningFooter ? "routeOptions" : ""
                visible: panel.routeOptionsAvailable
                icon.name: "configure"
                text: qsTr("Settings")
                Layout.minimumHeight: 44
                onClicked: panel.optionsRequested()
            }
        }

        RowLayout {
            visible: panel.planningFooter
            Layout.fillWidth: true
            Layout.leftMargin: -panel.leftPadding
            Layout.rightMargin: -panel.rightPadding
            Layout.bottomMargin: -panel.bottomPadding
            spacing: 0

            QQC.Button {
                id: cancelButton
                objectName: panel.planningFooter ? "clearRoute" : ""
                text: qsTr("Cancel")
                Accessible.name: qsTr("Clear route")
                flat: true
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumHeight: 48
                onClicked: panel.planner.clear()

                contentItem: QQC.Label {
                    text: cancelButton.text
                    font: cancelButton.font
                    color: panel.planningAccent
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            QQC.Button {
                id: startButton
                objectName: panel.planningFooter ? "startGuidance" : ""
                visible: !panel.planner.publicTransport
                enabled: panel.location !== null && panel.planner.state === RoutePlanner.Ready
                text: qsTr("Start")
                Accessible.name: qsTr("Start navigation")
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumHeight: 48
                onClicked: panel.planner.startGuidance()

                background: Rectangle {
                    color: !startButton.enabled ? Qt.alpha(panel.planningAccent, 0.22)
                         : startButton.down ? Qt.darker("#a65b00", 1.2) : "#a65b00"
                    border.width: startButton.visualFocus ? 2 : 0
                    border.color: "white"
                }
                contentItem: QQC.Label {
                    text: startButton.text
                    font: startButton.font
                    color: startButton.enabled ? "white" : Kirigami.Theme.disabledTextColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
