pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: guidancePreferences

    required property RoutePlanner planner
    required property var routePlaces
    required property real availableWidth
    property alias voiceRow: voiceSettings

    spacing: 0

    RowLayout {
        id: voiceSettings
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        QQC.Label {
            Layout.fillWidth: true
            leftPadding: Kirigami.Units.smallSpacing
            text: qsTranslate("Main", "Voice guidance")
            wrapMode: Text.Wrap
        }
        QQC.ComboBox {
            objectName: "voiceProvider"
            Layout.preferredWidth: guidancePreferences.availableWidth / 2
            model: guidancePreferences.planner.voiceProviders
            textRole: "label"
            valueRole: "value"
            currentIndex: indexOfValue(guidancePreferences.planner.voiceProvider)
            Accessible.name: qsTranslate("Main", "Voice guidance")
            delegate: QQC.ItemDelegate {
                required property int index
                required property var modelData
                objectName: "voiceProvider-" + index
                width: ListView.view.width
                text: modelData.label
            }
            onActivated: index => guidancePreferences.planner.voiceProvider = valueAt(index)
        }
    }
    QQC.SwitchDelegate {
        objectName: "turnByTurnDirectionsOption"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        text: qsTranslate("Main", "Turn-by-turn directions")
        checked: guidancePreferences.planner.turnByTurnDirections
        onToggled: guidancePreferences.planner.turnByTurnDirections = checked
    }
    QQC.SwitchDelegate {
        objectName: "speakStreetNamesOption"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport && guidancePreferences.planner.turnByTurnDirections
        text: qsTranslate("Main", "Speak street names")
        checked: guidancePreferences.planner.speakStreetNames
        onToggled: guidancePreferences.planner.speakStreetNames = checked
    }
    QQC.SwitchDelegate {
        objectName: "speakExitNumbersOption"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport && guidancePreferences.planner.turnByTurnDirections
        text: qsTranslate("Main", "Speak exit numbers")
        checked: guidancePreferences.planner.speakExitNumbers
        onToggled: guidancePreferences.planner.speakExitNumbers = checked
    }
    Repeater {
        model: guidancePreferences.routePlaces ? [
            {name: "waypoints", label: qsTranslate("Main", "Speak waypoints"), property: "announceWaypoints"},
            {name: "favorites", label: qsTranslate("Main", "Speak nearby favorites"), property: "announceFavorites"},
            {name: "poi", label: qsTranslate("Main", "Speak nearby points of interest"), property: "announcePoi"}
        ] : []
        delegate: QQC.SwitchDelegate {
            required property var modelData
            objectName: "spokenPoint-" + modelData.name
            Layout.fillWidth: true
            visible: !guidancePreferences.planner.publicTransport
            text: modelData.label
            checked: guidancePreferences.routePlaces[modelData.property]
            onToggled: guidancePreferences.routePlaces[modelData.property] = checked
        }
    }
    Repeater {
        model: [
            {name: "traffic", label: qsTranslate("Main", "Speak traffic warnings"), flag: RoutePlanner.TrafficWarnings},
            {name: "cameras", label: qsTranslate("Main", "Speak camera warnings"), flag: RoutePlanner.Cameras},
            {name: "pedestrians", label: qsTranslate("Main", "Speak pedestrian warnings"), flag: RoutePlanner.Pedestrians},
            {name: "tunnels", label: qsTranslate("Main", "Speak tunnel warnings"), flag: RoutePlanner.Tunnels},
            {name: "speed", label: qsTranslate("Main", "Speak speed limit warnings"), flag: RoutePlanner.SpeedLimit},
            {name: "recalculation", label: qsTranslate("Main", "Speak route recalculation"), flag: RoutePlanner.RouteRecalculation},
            {name: "deviation", label: qsTranslate("Main", "Speak route deviation"), flag: RoutePlanner.RouteDeviation}
        ]
        delegate: QQC.SwitchDelegate {
            required property var modelData
            objectName: "spokenWarning-" + modelData.name
            Layout.fillWidth: true
            visible: !guidancePreferences.planner.publicTransport
            text: modelData.label
            checked: (guidancePreferences.planner.spokenWarnings & modelData.flag) !== 0
            onToggled: guidancePreferences.planner.setSpokenWarning(modelData.flag, checked)
        }
    }
    QQC.SwitchDelegate {
        objectName: "spokenGpsStatus"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        text: qsTranslate("Main", "Speak GPS signal status")
        checked: guidancePreferences.planner.speakGpsStatus
        onToggled: guidancePreferences.planner.speakGpsStatus = checked
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        QQC.Label {
            Layout.fillWidth: true
            text: qsTranslate("Main", "Keep informing")
        }
        QQC.ComboBox {
            objectName: "keepInforming"
            Layout.preferredWidth: guidancePreferences.availableWidth / 2
            property var minutes: [0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30]
            model: [qsTranslate("Main", "Never"), qsTranslate("Main", "1 minute"), qsTranslate("Main", "2 minutes"), qsTranslate("Main", "3 minutes"),
                    qsTranslate("Main", "5 minutes"), qsTranslate("Main", "7 minutes"), qsTranslate("Main", "10 minutes"), qsTranslate("Main", "15 minutes"),
                    qsTranslate("Main", "20 minutes"), qsTranslate("Main", "25 minutes"), qsTranslate("Main", "30 minutes")]
            currentIndex: minutes.indexOf(guidancePreferences.planner.keepInforming)
            Accessible.name: qsTranslate("Main", "Keep informing")
            onActivated: index => guidancePreferences.planner.keepInforming = minutes[index]
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        QQC.Label {
            Layout.fillWidth: true
            text: qsTranslate("Main", "Speed limit tolerance (km/h)")
            wrapMode: Text.Wrap
        }
        QQC.SpinBox {
            objectName: "speedLimitTolerance"
            from: Math.ceil(guidancePreferences.planner.minimumSpeedLimitTolerance * 10)
            to: Math.floor(guidancePreferences.planner.maximumSpeedLimitTolerance * 10)
            value: Math.max(from, Math.min(to, Math.round(guidancePreferences.planner.speedLimitTolerance * 10)))
            editable: true
            textFromValue: value => (value / 10).toFixed(1)
            valueFromText: text => Math.round(Number(text) * 10)
            onValueModified: guidancePreferences.planner.speedLimitTolerance = value / 10
            Accessible.name: qsTranslate("Main", "Speed limit tolerance in kilometres per hour")
        }
    }
    QQC.SwitchDelegate {
        objectName: "snapToRoadOption"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        text: qsTranslate("Main", "Snap to road")
        checked: guidancePreferences.planner.snapToRoad
        onToggled: guidancePreferences.planner.snapToRoad = checked
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        QQC.Label {
            Layout.fillWidth: true
            leftPadding: Kirigami.Units.smallSpacing
            text: qsTranslate("Main", "Auto-follow")
        }
        QQC.ComboBox {
            objectName: "autoFollowDelay"
            Layout.preferredWidth: guidancePreferences.availableWidth / 2
            property var delays: [0, 5, 10, 15, 20, 25, 30, 45, 60, 90]
            model: [qsTranslate("Main", "Never"), qsTranslate("Main", "5 seconds"), qsTranslate("Main", "10 seconds"),
                    qsTranslate("Main", "15 seconds"), qsTranslate("Main", "20 seconds"), qsTranslate("Main", "25 seconds"),
                    qsTranslate("Main", "30 seconds"), qsTranslate("Main", "45 seconds"), qsTranslate("Main", "60 seconds"), qsTranslate("Main", "90 seconds")]
            currentIndex: delays.indexOf(guidancePreferences.planner.autoFollowDelay)
            Accessible.name: qsTranslate("Main", "Auto-follow")
            delegate: QQC.ItemDelegate {
                required property int index
                required property string modelData
                objectName: "autoFollowDelay-" + index
                width: ListView.view.width
                text: modelData
            }
            onActivated: index => guidancePreferences.planner.autoFollowDelay = delays[index]
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        spacing: Kirigami.Units.smallSpacing
        QQC.Label {
            Layout.fillWidth: true
            leftPadding: Kirigami.Units.smallSpacing
            text: qsTranslate("Main", "Arrival announcement")
            wrapMode: Text.Wrap
        }
        QQC.ComboBox {
            objectName: "arrivalDistance"
            Layout.preferredWidth: guidancePreferences.availableWidth / 2
            model: [qsTranslate("Main", "Early"), qsTranslate("Main", "Normal"), qsTranslate("Main", "Late"), qsTranslate("Main", "Very late")]
            currentIndex: guidancePreferences.planner.arrivalDistance
            Accessible.name: qsTranslate("Main", "Arrival announcement")
            delegate: QQC.ItemDelegate {
                required property int index
                required property string modelData
                objectName: "arrivalDistance-" + index
                width: ListView.view.width
                text: modelData
            }
            onActivated: index => guidancePreferences.planner.arrivalDistance = index
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            leftPadding: Kirigami.Units.smallSpacing
            text: qsTranslate("Main", "Auto zoom")
            wrapMode: Text.Wrap
        }
        QQC.ComboBox {
            objectName: "autoZoomScale"
            Layout.preferredWidth: guidancePreferences.availableWidth / 2
            model: [qsTranslate("Main", "Off"), qsTranslate("Main", "Close"), qsTranslate("Main", "Far"), qsTranslate("Main", "Farthest")]
            currentIndex: guidancePreferences.planner.autoZoomScale
            Accessible.name: qsTranslate("Main", "Auto zoom")
            delegate: QQC.ItemDelegate {
                required property int index
                required property string modelData
                objectName: "autoZoomScale-" + index
                width: ListView.view.width
                text: modelData
            }
            onActivated: index => guidancePreferences.planner.autoZoomScale = index
        }
    }
    QQC.SwitchDelegate {
        objectName: "offRouteRecalculation"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        text: qsTranslate("Main", "Recalculate when off route")
        checked: guidancePreferences.planner.offRouteRecalculation
        onToggled: guidancePreferences.planner.offRouteRecalculation = checked
    }
    QQC.SwitchDelegate {
        objectName: "wrongDirectionRecalculation"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        text: qsTranslate("Main", "Recalculate in reverse direction")
        checked: guidancePreferences.planner.wrongDirectionRecalculation
        onToggled: guidancePreferences.planner.wrongDirectionRecalculation = checked
    }
    QQC.ComboBox {
        objectName: "routeRecalculationDistance"
        Layout.fillWidth: true
        visible: !guidancePreferences.planner.publicTransport
        enabled: guidancePreferences.planner.offRouteRecalculation || guidancePreferences.planner.wrongDirectionRecalculation
        Accessible.name: qsTranslate("Main", "Recalculation distance")
        textRole: "label"
        valueRole: "distance"
        model: [
            { label: qsTranslate("Main", "Recalculation distance: Default"), distance: 0 },
            { label: qsTranslate("Main", "10 m"), distance: 10 },
            { label: qsTranslate("Main", "20 m"), distance: 20 },
            { label: qsTranslate("Main", "30 m"), distance: 30 },
            { label: qsTranslate("Main", "50 m"), distance: 50 },
            { label: qsTranslate("Main", "100 m"), distance: 100 },
            { label: qsTranslate("Main", "200 m"), distance: 200 },
            { label: qsTranslate("Main", "500 m"), distance: 500 },
            { label: qsTranslate("Main", "1 km"), distance: 1000 },
            { label: qsTranslate("Main", "1.5 km"), distance: 1500 }
        ]
        currentIndex: indexOfValue(guidancePreferences.planner.routeRecalculationDistance)
        onActivated: guidancePreferences.planner.routeRecalculationDistance = currentValue
        delegate: QQC.ItemDelegate {
            required property var modelData
            required property int index
            objectName: "routeRecalculationDistance-" + index
            width: ListView.view.width
            text: modelData.label
        }
    }
}
