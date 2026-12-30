pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    id: controls
    required property bool actionsVisible
    required property bool nightColors
    required property var routeAction

    signal menuRequested()

    function containsControl(point: point): bool {
        return (menu.visible && menu.contains(menu.mapFromItem(controls, point)))
            || (route.visible && route.contains(route.mapFromItem(controls, point)))
    }

    objectName: "compactMapActions"
    anchors.left: parent.left
    anchors.bottom: parent.bottom
    anchors.margins: Kirigami.Units.largeSpacing
    spacing: Kirigami.Units.smallSpacing
    visible: actionsVisible
    z: 40

    QQC.ToolButton {
        id: menu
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
        id: route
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
