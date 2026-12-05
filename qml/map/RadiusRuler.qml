pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtPositioning
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: ruler
    required property var mapView
    required property var profiles
    required property var location
    property real buttonTopMargin: Kirigami.Units.largeSpacing
    readonly property int mode: profiles?.radiusRulerMode ?? 0
    readonly property real metersPerPixel: mapView.metersPerPixel
    readonly property real referenceDistance: Math.max(0.001, metersPerPixel * 120)
    readonly property real roundedDistance: {
        const unit = profiles?.distanceUnit ?? UnitFormatter.KilometersMeters
        const small = unit === UnitFormatter.MilesFeet || unit === UnitFormatter.NauticalFeet ? 0.3048
                    : unit === UnitFormatter.MilesYards ? 0.9144 : 1
        const large = unit === UnitFormatter.NauticalMeters || unit === UnitFormatter.NauticalFeet ? 1852
                    : unit === UnitFormatter.KilometersMeters ? 1000 : 1609.344
        let point = 1 / small, generator = 1, pointer = 1, result = 1
        while (referenceDistance * point >= generator && generator < 1e12) {
            result = generator / point
            generator *= pointer++ % 3 === 2 ? 2.5 : 2
            if (point === 1 / small && large / small * 0.9 <= generator) {
                point = 1 / large
                generator = 1
                pointer = 1
            }
        }
        if (unit === UnitFormatter.MilesMeters && result === 1000
                || unit === UnitFormatter.MilesFeet && Math.abs(result / small - 2000) < 0.01
                || unit === UnitFormatter.MilesYards && Math.abs(result / small - 1000) < 0.01)
            result = large * 0.5
        else if (unit === UnitFormatter.MilesMeters && result === 500
                || unit === UnitFormatter.MilesFeet && Math.abs(result / small - 1000) < 0.01
                || unit === UnitFormatter.MilesYards && Math.abs(result / small - 500) < 0.01)
            result = large * 0.25
        return result
    }
    readonly property real spacing: roundedDistance / Math.max(0.000001, metersPerPixel)
    readonly property color ink: mode === 1 ? "#f5f5f5" : "#282828"
    readonly property color halo: mode === 1 ? "#282828" : "#f5f5f5"
    objectName: "radiusRulerLayer"
    onVisibleChanged: {
        if (visible && location)
            location.startUpdates()
    }

    Canvas {
        id: circles
        anchors.fill: parent
        visible: ruler.mode !== 2
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const x = width / 2, y = height / 2
            const maxRadius = Math.max(width, height) / 2
            if (ruler.metersPerPixel <= 0 || !isFinite(ruler.spacing) || ruler.spacing < 1)
                return
            for (let radius = ruler.spacing; radius < maxRadius; radius += ruler.spacing) {
                ctx.beginPath()
                ctx.arc(x, y, radius, 0, Math.PI * 2)
                ctx.strokeStyle = ruler.halo
                ctx.lineWidth = 3
                ctx.stroke()
                ctx.strokeStyle = ruler.ink
                ctx.lineWidth = 1
                ctx.stroke()
                ctx.font = "14px sans-serif"
                ctx.textAlign = "center"
                const text = UnitFormatter.distance(ruler.roundedDistance * radius / ruler.spacing,
                    ruler.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
                ctx.lineWidth = 3
                ctx.strokeText(text, x, y - radius)
                ctx.fillStyle = ruler.ink
                ctx.fillText(text, x, y - radius)
            }
        }
        Connections {
            target: ruler
            function onSpacingChanged() { circles.requestPaint() }
            function onRoundedDistanceChanged() { circles.requestPaint() }
            function onModeChanged() { circles.requestPaint() }
        }
        Connections {
            target: ruler.profiles
            function onUnitsChanged() { circles.requestPaint() }
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }

    Rectangle {
        objectName: "radiusRulerCenter"
        anchors.centerIn: parent
        width: 10
        height: 10
        radius: 5
        color: ruler.ink
        border.color: ruler.halo
        border.width: 2
    }

    QQC.Button {
        objectName: "mapWidget-radius_ruler"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: Kirigami.Units.largeSpacing
        anchors.topMargin: ruler.buttonTopMargin
        readonly property var coordinate: ruler.location?.coordinate
        readonly property real distance: ruler.location?.following ? 0
            : coordinate?.isValid ? coordinate.distanceTo(QtPositioning.coordinate(
                  ruler.mapView.center.y, ruler.mapView.center.x)) : -1
        text: distance >= 0 ? UnitFormatter.distance(distance,
            ruler.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters) : "—"
        Accessible.name: qsTr("Radius ruler: %1").arg(text)
        onClicked: ruler.profiles.setRadiusRulerMode((ruler.mode + 1) % 3)
    }
}
