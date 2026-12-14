pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.ToolButton {
    id: hudButton

    required property bool nightColors
    property bool opaqueSurface: false
    property int zoomStep: 0
    property bool locationGlyph: false

    readonly property color ink: nightColors ? "#cccccc" : "#727272"

    Layout.preferredWidth: 48
    Layout.preferredHeight: 48
    implicitWidth: 48
    implicitHeight: 48
    focusPolicy: Qt.StrongFocus

    background: Rectangle {
        radius: width / 2
        color: hudButton.down ? (hudButton.nightColors ? "#80aaaaaa" : "#e5e5e5")
             : hudButton.nightColors
             ? Qt.rgba(0, 0, 0, hudButton.opaqueSurface ? 1 : 0.5)
             : Qt.rgba(1, 1, 1, hudButton.opaqueSurface ? 1 : 0.5)
        border.width: hudButton.visualFocus || hudButton.nightColors ? 1 : 0
        border.color: hudButton.visualFocus ? Kirigami.Theme.highlightColor : "#80ffffff"
    }

    contentItem: Item {
        QQC.Label {
            anchors.fill: parent
            visible: hudButton.zoomStep === 0 && !hudButton.locationGlyph
            text: hudButton.text
            color: hudButton.ink
            font.pixelSize: 18
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        Rectangle {
            anchors.centerIn: parent
            visible: hudButton.zoomStep !== 0
            width: 20
            height: 2
            color: hudButton.ink
        }
        Rectangle {
            anchors.centerIn: parent
            visible: hudButton.zoomStep > 0
            width: 2
            height: 20
            color: hudButton.ink
        }
        Rectangle {
            anchors.centerIn: parent
            visible: hudButton.locationGlyph
            width: 16
            height: 16
            radius: 8
            color: "transparent"
            border.width: 2
            border.color: hudButton.ink
        }
        Rectangle {
            anchors.centerIn: parent
            visible: hudButton.locationGlyph
            width: 4
            height: 4
            radius: 2
            color: hudButton.ink
        }
        Rectangle {
            objectName: "locationFollowingIndicator"
            visible: hudButton.locationGlyph && hudButton.checked
            width: 8
            height: 8
            radius: 4
            anchors.right: parent.right
            anchors.top: parent.top
            color: Kirigami.Theme.highlightColor
            border.width: 1
            border.color: hudButton.nightColors ? "white" : "black"
        }
    }
}
