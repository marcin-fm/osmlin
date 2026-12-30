pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

QtObject {
    id: navigation
    required property var layers
    required property Astronomy astronomy
    required property var plugins
    required property point mapCenter
    readonly property alias action: astronomyAction

    property Kirigami.Action astronomyAction: Kirigami.Action {
        id: astronomyAction
        objectName: "astronomyAction"
        text: qsTr("Sky map")
        icon.name: "weather-clear-night"
        visible: navigation.astronomy !== null
            && (navigation.plugins?.activeIds.includes("osmand.astronomy") ?? false)
        onTriggered: navigation.layers.push(astronomyPage, {location: navigation.mapCenter})
    }
    property Component astronomyPage: Component {
        id: astronomyPage
        AstronomyPage {
            astronomy: navigation.astronomy
            onCloseRequested: navigation.layers.pop()
        }
    }
}
