pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: navigation

    required property var pageStack
    required property BundledPlugins plugins
    required property PluginPackages pluginPackages
    required property bool compactLayout
    required property string iconSource

    readonly property alias pluginsAction: pluginsActionObject

    Kirigami.Action {
        id: pluginsActionObject
        objectName: "pluginsAction"
        text: qsTr("Plugins")
        icon.name: navigation.compactLayout ? "" : "preferences-plugin"
        icon.source: navigation.iconSource
        visible: navigation.plugins !== null
        onTriggered: navigation.pageStack.push(pluginsPage)
    }

    Component {
        id: pluginsPage
        PluginsPage {
            plugins: navigation.plugins
            pluginPackages: navigation.pluginPackages
            compactLayout: navigation.compactLayout
            onDetailsRequested: plugin => navigation.pageStack.push(pluginDetailsPage, {plugin})
            onCloseRequested: navigation.pageStack.pop()
        }
    }

    Component {
        id: pluginDetailsPage
        PluginDetailsPage {
            plugins: navigation.plugins
            onCloseRequested: navigation.pageStack.pop()
        }
    }
}
