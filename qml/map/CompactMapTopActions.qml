pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    required property bool compactMapChrome
    required property int layerDepth
    required property bool placeDetailsExpanded
    required property bool nightColors
    required property var configureMapIcon
    required property color activeProfileColor
    required property url searchIcon

    signal configureMapRequested()
    signal searchRequested()

    objectName: "compactMapTopActions"
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.margins: Kirigami.Units.largeSpacing
    spacing: Kirigami.Units.largeSpacing
    visible: compactMapChrome && layerDepth === 1 && !placeDetailsExpanded
    z: 40

    MapHudButton {
        nightColors: parent.nightColors
        objectName: "compactConfigureMap"
        Accessible.name: qsTranslate("Main", "Configure map")
        onClicked: parent.configureMapRequested()
        contentItem: Kirigami.Icon {
            source: parent.parent.configureMapIcon
            isMask: true
            color: parent.parent.activeProfileColor
        }
    }
    MapHudButton {
        nightColors: parent.nightColors
        objectName: "compactAction-searchAction"
        Accessible.name: qsTranslate("Main", "Search")
        onClicked: parent.searchRequested()
        contentItem: Kirigami.Icon {
            source: parent.parent.searchIcon
        }
    }
}
