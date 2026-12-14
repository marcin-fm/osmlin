pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import Osmlin

ColumnLayout {
    id: onlineRoutingControls

    required property RoutePlanner planner

    spacing: 0

    QQC.Label {
        visible: !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTranslate("Main", "Routing provider. Online routing sends your start, destination and stops to the selected server.")
    }
    QQC.ComboBox {
        objectName: "routingProvider"
        visible: !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        Layout.fillWidth: true
        textRole: "label"
        valueRole: "id"
        model: [{id: "offline", label: qsTranslate("Main", "Offline")},
                {id: "osrm", label: qsTranslate("Main", "OSRM online")},
                {id: "graphhopper", label: qsTranslate("Main", "GraphHopper online")},
                {id: "ors", label: qsTranslate("Main", "openrouteservice online")},
                {id: "gpx", label: qsTranslate("Main", "GPX online")}]
        currentIndex: indexOfValue(onlineRoutingControls.planner.routingProvider)
        onActivated: onlineRoutingControls.planner.routingProvider = currentValue
    }
    QQC.ComboBox {
        objectName: "onlineRoutingInstance"
        visible: onlineRoutingControls.planner.routingProvider !== "offline" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        Layout.fillWidth: true
        model: {
            // Refer to the current name so renaming refreshes the labels.
            let name = onlineRoutingControls.planner.onlineRoutingInstanceName
            return [qsTranslate("Main", "Default")].concat(onlineRoutingControls.planner.onlineRoutingInstances.map(
                id => onlineRoutingControls.planner.onlineRoutingNameForInstance(id)))
        }
        currentIndex: onlineRoutingControls.planner.onlineRoutingInstance === "" ? 0 : onlineRoutingControls.planner.onlineRoutingInstances.indexOf(onlineRoutingControls.planner.onlineRoutingInstance) + 1
        onActivated: onlineRoutingControls.planner.onlineRoutingInstance = index === 0 ? "" : onlineRoutingControls.planner.onlineRoutingInstances[index - 1]
    }
    QQC.Button {
        objectName: "addOnlineRoutingInstance"
        visible: onlineRoutingControls.planner.routingProvider !== "offline" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        text: qsTranslate("Main", "Add routing provider configuration")
        onClicked: onlineRoutingControls.planner.addOnlineRoutingInstance()
    }
    QQC.TextField {
        objectName: "onlineRoutingInstanceName"
        visible: onlineRoutingControls.planner.routingProvider !== "offline" && onlineRoutingControls.planner.onlineRoutingInstance !== "" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        Layout.fillWidth: true
        placeholderText: qsTranslate("Main", "Configuration name")
        text: onlineRoutingControls.planner.onlineRoutingInstanceName
        onEditingFinished: onlineRoutingControls.planner.onlineRoutingInstanceName = text
    }
    QQC.Button {
        visible: onlineRoutingControls.planner.routingProvider !== "offline" && onlineRoutingControls.planner.onlineRoutingInstance !== "" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        text: qsTranslate("Main", "Remove routing provider configuration")
        onClicked: onlineRoutingControls.planner.removeOnlineRoutingInstance()
    }
    QQC.TextField {
        objectName: "onlineRoutingUrl"
        visible: onlineRoutingControls.planner.routingProvider !== "offline" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        Layout.fillWidth: true
        placeholderText: qsTranslate("Main", "Server URL")
        text: onlineRoutingControls.planner.onlineRoutingUrl
        onEditingFinished: onlineRoutingControls.planner.onlineRoutingUrl = text
    }
    QQC.ComboBox {
        objectName: "onlineRoutingVehicle"
        visible: onlineRoutingControls.planner.routingProvider !== "offline" && onlineRoutingControls.planner.routingProvider !== "gpx"
                 && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        Layout.fillWidth: true
        textRole: "label"
        valueRole: "id"
        model: onlineRoutingControls.planner.routingProvider === "ors"
            ? [{id:"driving-car",label:qsTranslate("Main", "Car")}, {id:"driving-hgv",label:qsTranslate("Main", "Heavy vehicle")},
               {id:"cycling-regular",label:qsTranslate("Main", "Cycling")}, {id:"cycling-road",label:qsTranslate("Main", "Road cycling")},
               {id:"cycling-mountain",label:qsTranslate("Main", "Mountain biking")}, {id:"cycling-electric",label:qsTranslate("Main", "Electric bicycle")},
               {id:"foot-walking",label:qsTranslate("Main", "Walking")}, {id:"foot-hiking",label:qsTranslate("Main", "Hiking")},
               {id:"wheelchair",label:qsTranslate("Main", "Wheelchair")}]
            : onlineRoutingControls.planner.routingProvider === "graphhopper"
            ? [{id:"car",label:qsTranslate("Main", "Car")}, {id:"bike",label:qsTranslate("Main", "Bike")}, {id:"foot",label:qsTranslate("Main", "Foot")},
               {id:"hike",label:qsTranslate("Main", "Hiking")}, {id:"mtb",label:qsTranslate("Main", "Mountain biking")},
               {id:"racingbike",label:qsTranslate("Main", "Racing bicycle")}, {id:"scooter",label:qsTranslate("Main", "Scooter")},
               {id:"truck",label:qsTranslate("Main", "Truck")}, {id:"small_truck",label:qsTranslate("Main", "Small truck")}]
            : [{id:"car",label:qsTranslate("Main", "Car")}, {id:"bike",label:qsTranslate("Main", "Bike")}, {id:"foot",label:qsTranslate("Main", "Foot")}]
        currentIndex: indexOfValue(onlineRoutingControls.planner.onlineRoutingVehicle)
        onActivated: onlineRoutingControls.planner.onlineRoutingVehicle = currentValue
    }
    QQC.TextField {
        objectName: "onlineRoutingApiKey"
        visible: (onlineRoutingControls.planner.routingProvider === "graphhopper" || onlineRoutingControls.planner.routingProvider === "ors")
                 && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        Layout.fillWidth: true
        placeholderText: qsTranslate("Main", "API key (optional)")
        echoMode: TextInput.Password
        text: onlineRoutingControls.planner.onlineRoutingApiKey
        onEditingFinished: onlineRoutingControls.planner.onlineRoutingApiKey = text
    }
    QQC.SwitchDelegate {
        objectName: "onlineGpxApproximate"
        Layout.fillWidth: true
        visible: onlineRoutingControls.planner.routingProvider === "gpx" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        text: qsTranslate("Main", "Approximate GPX to offline roads")
        checked: onlineRoutingControls.planner.onlineGpxApproximate
        onToggled: onlineRoutingControls.planner.onlineGpxApproximate = checked
    }
    QQC.SwitchDelegate {
        objectName: "onlineGpxTimestamps"
        Layout.fillWidth: true
        visible: onlineRoutingControls.planner.routingProvider === "gpx" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        text: qsTranslate("Main", "Use GPX timestamps")
        checked: onlineRoutingControls.planner.onlineGpxTimestamps
        onToggled: onlineRoutingControls.planner.onlineGpxTimestamps = checked
    }
    QQC.ComboBox {
        objectName: "onlineGpxApproximationProfile"
        Layout.fillWidth: true
        visible: onlineRoutingControls.planner.routingProvider === "gpx" && onlineRoutingControls.planner.onlineGpxApproximate
                 && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        textRole: "label"
        valueRole: "id"
        model: [{id:"", label:qsTranslate("Main", "Current profile")}, {id:"car", label:qsTranslate("Main", "Car")},
                {id:"bicycle", label:qsTranslate("Main", "Bicycle")}, {id:"pedestrian", label:qsTranslate("Main", "Pedestrian")}]
        currentIndex: indexOfValue(onlineRoutingControls.planner.onlineGpxApproximationProfile)
        onActivated: onlineRoutingControls.planner.onlineGpxApproximationProfile = currentValue
    }
    QQC.SwitchDelegate {
        objectName: "onlineGpxFallback"
        Layout.fillWidth: true
        visible: onlineRoutingControls.planner.routingProvider === "gpx" && !onlineRoutingControls.planner.publicTransport && !onlineRoutingControls.planner.followingTrack
        enabled: !onlineRoutingControls.planner.guiding && !onlineRoutingControls.planner.guidancePaused
        text: qsTranslate("Main", "Use offline routing on failure")
        checked: onlineRoutingControls.planner.onlineGpxFallback
        onToggled: onlineRoutingControls.planner.onlineGpxFallback = checked
    }
}
