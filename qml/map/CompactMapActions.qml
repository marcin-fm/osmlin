pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    required property bool compactMapChrome
    required property int layerDepth
    required property bool placeVisible
    required property bool routeVisible
    required property bool measuring
    required property bool nightColors
    required property var routeAction

    signal menuRequested()

    objectName: "compactMapActions"
    anchors.left: parent.left
    anchors.bottom: parent.bottom
    anchors.margins: Kirigami.Units.largeSpacing
    spacing: Kirigami.Units.smallSpacing
    visible: compactMapChrome && layerDepth === 1
             && !placeVisible && !routeVisible && !measuring
    z: 40

    QQC.ToolButton {
        objectName: "compactMapMenu"
        text: "☰"
        Accessible.name: qsTranslate("Main", "Menu")
        palette.buttonText: parent.nightColors ? "#cccccc" : "#727272"
        Layout.preferredWidth: 48
        Layout.preferredHeight: 48
        font.pixelSize: 24
        background: Rectangle {
            color: parent.parent.nightColors ? "#cc222222" : "white"
            radius: 4
        }
        contentItem: QQC.Label {
            text: parent.text
            font: parent.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: parent.parent.nightColors ? "#cccccc" : "#727272"
        }
        onClicked: parent.menuRequested()
    }

    QQC.ToolButton {
        objectName: "compactAction-" + parent.routeAction.objectName
        action: parent.routeAction
        display: QQC.AbstractButton.IconOnly
        Accessible.name: parent.routeAction.text
        Layout.preferredWidth: 48
        Layout.preferredHeight: 48
        background: Rectangle {
            color: parent.parent.nightColors ? "#cc222222" : "white"
            radius: 4
        }
    }
}
