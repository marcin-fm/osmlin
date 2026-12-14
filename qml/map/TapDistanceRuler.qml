pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Shapes
import Osmlin

Item {
    id: ruler

    required property point start
    required property point end
    required property real distance
    required property bool night
    required property bool large
    required property var distanceUnit

    objectName: "tapDistanceRuler"
    clip: true

    readonly property real angle: Math.atan2(end.y - start.y, end.x - start.x) * 180 / Math.PI
    readonly property color ink: night ? "#e5e5e5" : "#222222"
    readonly property color outline: night ? "#222222" : "#f7f7f7"

    Shape {
        anchors.fill: parent

        ShapePath {
            fillColor: "transparent"
            strokeColor: ruler.ink
            strokeWidth: 3
            strokeStyle: ShapePath.DashLine
            dashPattern: [2, 1.5]
            startX: ruler.start.x
            startY: ruler.start.y
            PathLine { x: ruler.end.x; y: ruler.end.y }
        }
    }

    Repeater {
        model: [ruler.start, ruler.end]

        delegate: Rectangle {
            required property point modelData

            x: modelData.x - width / 2
            y: modelData.y - height / 2
            width: 14
            height: width
            radius: width / 2
            color: "transparent"
            border.color: ruler.ink
            border.width: 2
        }
    }

    QQC.Label {
        objectName: "tapDistanceLabel"
        x: (ruler.start.x + ruler.end.x - width) / 2
        y: (ruler.start.y + ruler.end.y - height) / 2
        rotation: ruler.angle > 90 ? ruler.angle - 180
                 : ruler.angle < -90 ? ruler.angle + 180 : ruler.angle
        color: ruler.ink
        style: Text.Outline
        styleColor: ruler.outline
        font.pixelSize: ruler.large ? 22 : 16
        font.bold: true
        text: UnitFormatter.distance(ruler.distance, ruler.distanceUnit)
    }
}
