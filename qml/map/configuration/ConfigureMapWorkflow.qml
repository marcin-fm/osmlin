pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: workflow
    visible: false

    required property var layers
    required property MapView mapView
    required property bool compactLayout
    required property ApplicationProfiles profiles
    required property OnlineRasterSources onlineRasterSources
    required property MapDownloads downloads
    required property BundledPlugins plugins
    required property string drawerIcon

    readonly property alias action: configureMapAction

    Kirigami.Action {
        id: configureMapAction
        objectName: "configureMapAction"
        text: qsTranslate("Main", "Configure map")
        icon.name: workflow.compactLayout ? "" : "configure"
        icon.source: workflow.drawerIcon
        onTriggered: workflow.layers.push(configureMapPage)
    }

    Component {
        id: configureMapPage

        ConfigureMapPage {
            mapView: workflow.mapView
            compactLayout: workflow.compactLayout
            compactRouteLayers: workflow.compactLayout
            profiles: workflow.profiles
            onlineRasterSources: workflow.onlineRasterSources
            downloads: workflow.downloads
            nauticalEnabled: workflow.plugins
                ? workflow.plugins.activeIds.includes("nauticalPlugin.plugin") : false
            skiEnabled: workflow.plugins
                ? workflow.plugins.activeIds.includes("skimaps.plugin") : false
            onCloseRequested: workflow.layers.pop()
        }
    }
}
