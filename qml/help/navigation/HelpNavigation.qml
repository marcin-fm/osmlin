pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

QtObject {
    id: navigation
    required property var layers
    required property HelpContent help
    required property bool isMenu
    required property url iconSource
    readonly property alias action: helpAction

    property Kirigami.Action helpAction: Kirigami.Action {
        id: helpAction
        objectName: "helpAction"
        text: qsTr("Help")
        icon.name: navigation.isMenu ? "help-contents" : ""
        icon.source: navigation.iconSource
        onTriggered: navigation.layers.push(helpPage)
    }
    property Component helpPage: Component {
        id: helpPage
        HelpPage {
            help: navigation.help
            onCloseRequested: navigation.layers.pop()
        }
    }
}
