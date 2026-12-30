pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    id: controls
    required property bool actionsVisible
    required property bool nightColors
    required property var configureMapIcon
    required property color activeProfileColor
    required property url searchIcon

    signal configureMapRequested()
    signal searchRequested()

    function containsControl(point: point): bool {
        return (configure.visible && configure.contains(configure.mapFromItem(controls, point)))
            || (search.visible && search.contains(search.mapFromItem(controls, point)))
    }

    objectName: "compactMapTopActions"
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.margins: Kirigami.Units.largeSpacing
    spacing: Kirigami.Units.largeSpacing
    visible: actionsVisible
    z: 40

    MapHudButton {
        id: configure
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
        id: search
        nightColors: parent.nightColors
        objectName: "compactAction-searchAction"
        Accessible.name: qsTranslate("Main", "Search")
        onClicked: parent.searchRequested()
        contentItem: Kirigami.Icon {
            source: parent.parent.searchIcon
        }
    }
}
