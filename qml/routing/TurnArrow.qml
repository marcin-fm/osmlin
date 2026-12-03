import QtQuick
import QtQuick.Shapes
import org.kde.kirigami as Kirigami

Item {
    id: arrow

    required property string code
    property color color: Kirigami.Theme.textColor

    Shape {
        anchors.centerIn: parent
        width: 40
        height: 40
        scale: Math.min(arrow.width, arrow.height) / width

        ShapePath {
            strokeColor: arrow.color
            strokeWidth: 3.5
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            fillColor: "transparent"

            PathSvg {
                path: {
                    switch (arrow.code) {
                    case "TL": return "M22 34 V17 Q22 13 18 13 H5 M11 7 L5 13 L11 19"
                    case "TR": return "M18 34 V17 Q18 13 22 13 H35 M29 7 L35 13 L29 19"
                    case "TSLL": return "M23 34 V23 L9 9 M9 17 V9 H17"
                    case "TSLR": return "M17 34 V23 L31 9 M23 9 H31 V17"
                    case "TSHL": return "M24 33 V12 Q24 9 21 9 L6 24 M6 16 V24 H14"
                    case "TSHR": return "M16 33 V12 Q16 9 19 9 L34 24 M26 24 H34 V16"
                    case "KL": return "M23 34 V24 Q23 19 19 16 L10 8 M10 16 V8 H18"
                    case "KR": return "M17 34 V24 Q17 19 21 16 L30 8 M22 8 H30 V16"
                    case "TU": return "M29 33 V15 A9 9 0 0 0 11 15 V27 M5 21 L11 27 L17 21"
                    case "TRU": return "M11 33 V15 A9 9 0 0 1 29 15 V27 M23 21 L29 27 L35 21"
                    case "OFFR": return "M20 33 V32 M20 26 V6"
                    default:
                        if (arrow.code.startsWith("RNDB"))
                            return "M20 35 V31 A11 11 0 1 1 31 20 H37 M33 16 L37 20 L33 24"
                        if (arrow.code.startsWith("RNLB"))
                            return "M20 35 V31 A11 11 0 1 0 9 20 H3 M7 16 L3 20 L7 24"
                        return "M20 34 V6 M13 13 L20 6 L27 13"
                    }
                }
            }
        }
    }
}
