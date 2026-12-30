pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Control {
    id: compass

    required property bool compact
    required property bool nightColors
    required property real azimuth
    required property int orientation
    required property var orientationModes
    required property url iconSource

    signal singleTapped()
    signal doubleTapped()
    signal orientationSelected(int mode)

    objectName: "mapCompass"
    Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.Button
    Accessible.name: qsTranslate("Main", "Map orientation")
    Accessible.onPressAction: orientationMenu.open()
    Keys.onSpacePressed: orientationMenu.open()
    Keys.onReturnPressed: orientationMenu.open()

    background: Rectangle {
        visible: compass.compact
        radius: width / 2
        color: compass.nightColors ? "#80000000" : "#80ffffff"
    }
    contentItem: Item {
        Image {
            objectName: "compactCompassIcon"
            visible: compass.compact
            anchors.centerIn: parent
            width: 24
            height: 24
            rotation: -compass.azimuth
            source: compass.iconSource
        }
        QQC.Label {
            objectName: "desktopCompassArrow"
            visible: !compass.compact
            anchors.fill: parent
            text: "↑"
            rotation: -compass.azimuth
            color: compass.nightColors ? "#cccccc" : "#727272"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.5
            font.bold: true
        }
    }

    TapHandler {
        exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
        onSingleTapped: compass.singleTapped()
        onDoubleTapped: compass.doubleTapped()
        onLongPressed: orientationMenu.open()
    }

    QQC.Menu {
        id: orientationMenu
        title: qsTranslate("Main", "Map orientation")

        QQC.ButtonGroup { id: orientationGroup }

        Instantiator {
            model: compass.orientationModes
            delegate: QQC.MenuItem {
                required property var modelData
                objectName: "orientation" + modelData.mode
                text: modelData.name
                checkable: true
                checked: compass.orientation === modelData.mode
                QQC.ButtonGroup.group: orientationGroup
                onTriggered: compass.orientationSelected(modelData.mode)
            }
            onObjectAdded: (index, object) => orientationMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => orientationMenu.removeItem(object)
        }
    }
}
