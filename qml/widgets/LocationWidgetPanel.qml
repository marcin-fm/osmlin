pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: panel

    required property MapView mapView
    property ApplicationProfiles profiles
    property MapLocation location
    property MapMarkers markers
    required property bool placePanelVisible

    anchors.margins: Kirigami.Units.largeSpacing
    visible: mapView.mapAvailable && !!location && !placePanelVisible
        && mapView.error.length === 0 && location.message.length === 0

    readonly property var coordinate: location?.coordinate
    readonly property var target: mapView.routePlanner.nextTarget.isValid
        ? mapView.routePlanner.nextTarget : markers?.firstActiveLocation
    readonly property var magneticTarget: mapView.routePlanner.bearingTarget.isValid
        ? mapView.routePlanner.bearingTarget : markers?.firstActiveLocation
    readonly property var values: ({
        speed: !mapView.routePlanner.guiding && location
            ? UnitFormatter.speed(location.displaySpeed,
                                  profiles?.speedUnit ?? UnitFormatter.KilometersPerHour,
                                  mapView.routePlanner.fastProfile) : "",
        altitude: coordinate?.isValid
            ? UnitFormatter.altitude(coordinate.altitude,
                                     profiles?.altitudeUnit ?? UnitFormatter.Meters) : "",
        trueBearing: bearingText()
    })

    function bearingText(): string {
        if (!coordinate?.isValid || !target?.isValid)
            return ""
        const bearing = coordinate.azimuthTo(target)
        return UnitFormatter.azimuth(Math.trunc(bearing > 180 ? bearing - 360 : bearing),
                                     profiles?.angleUnit ?? UnitFormatter.SignedDegrees)
    }

    function relativeBearingText(): string {
        // Reading coordinate subscribes to fixChanged even when only course or speed changes.
        const origin = location?.coordinate
        if (!origin?.isValid || !magneticTarget?.isValid || !location)
            return ""
        const relative = location.relativeBearing(magneticTarget, mapView.compassHeading, Date.now())
        return isFinite(relative)
            ? UnitFormatter.azimuth(relative, profiles?.angleUnit ?? UnitFormatter.SignedDegrees) : ""
    }

    function magneticBearingText(): string {
        if (!coordinate?.isValid || !magneticTarget?.isValid || !location)
            return ""
        const magnetic = location.magneticBearing(coordinate, magneticTarget, Date.now())
        return isFinite(magnetic)
            ? UnitFormatter.azimuth(magnetic, profiles?.angleUnit ?? UnitFormatter.SignedDegrees) + " M" : ""
    }

    Repeater {
        model: panel.profiles?.widgets.filter(widget =>
            widget.enabled && ((widget.panel === "location" && widget.id !== "trueBearing"
                                && widget.id !== "magnetic_bearing" && widget.id !== "relative_bearing")
                               || widget.id === "speed")) ?? []
        delegate: HudValueLabel {
            visible: text.length > 0
            text: panel.values[modelData.id] ?? ""
        }
    }
}
