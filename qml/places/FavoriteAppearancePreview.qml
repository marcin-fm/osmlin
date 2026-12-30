import QtQuick
import QtQuick.Shapes

Rectangle {
    id: preview
    property string colorValue
    property color fallbackColor
    property string iconValue
    property string shapeValue
    required property var favorites
    readonly property color markerColor: favorites ? favorites.appearanceColor(colorValue, fallbackColor) : fallbackColor
    implicitHeight: 72
    color: "#eae7e4"
    radius: 4

    Shape {
        id: marker
        anchors.centerIn: parent
        width: 36
        height: 36
        ShapePath {
            fillColor: preview.markerColor
            strokeWidth: -1
            PathSvg {
                path: {
                    switch (preview.shapeValue) {
                    case "square": return "M4 0 H32 Q36 0 36 4 V32 Q36 36 32 36 H4 Q0 36 0 32 V4 Q0 0 4 0 Z"
                    case "octagon": return "M11 0 H25 L36 11 V25 L25 36 H11 L0 25 V11 Z"
                    case "comment": return "M4 0 H32 Q36 0 36 4 V27 Q36 31 32 31 H13 L3 36 V31 Q0 31 0 27 V4 Q0 0 4 0 Z"
                    default: return "M18 0 A18 18 0 1 1 18 36 A18 18 0 1 1 18 0 Z"
                    }
                }
            }
        }
        Image {
            anchors.centerIn: parent
            width: 24
            height: 24
            visible: preview.iconValue === "special_star"
            source: "favorite-star.svg"
        }
        Text {
            anchors.centerIn: parent
            visible: preview.iconValue === "special_heart"
            text: "♥"
            color: "white"
            font.pixelSize: 24
        }
    }
}
