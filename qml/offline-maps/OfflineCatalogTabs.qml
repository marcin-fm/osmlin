pragma ComponentBehavior: Bound
pragma Translator: "OfflineMapsPage"

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

QQC.TabBar {
    id: catalogBar
    required property int currentView
    required property string updatesLabel
    signal viewRequested(int view)
    readonly property real widthScale: Math.min(1, availableWidth /
        (downloadsTab.implicitWidth + localTab.implicitWidth + updatesTab.implicitWidth))
    currentIndex: currentView
    spacing: 0
    padding: 0
    background: Rectangle { color: Kirigami.Theme.backgroundColor }

    component CatalogTab: CompactTabButton {
        horizontalPadding: 2
        fitLabel: true
        labelPadding: 26
        minimumLabelWidth: 66
        implicitHeight: 50
    }
    CatalogTab {
        id: downloadsTab
        objectName: "mapDownloadsTab"
        width: implicitWidth * catalogBar.widthScale
        text: qsTr("Downloads")
        onClicked: catalogBar.viewRequested(MapDownloads.AllMaps)
    }
    CatalogTab {
        id: localTab
        objectName: "localMapsTab"
        width: implicitWidth * catalogBar.widthScale
        text: qsTr("Local")
        onClicked: catalogBar.viewRequested(MapDownloads.LocalMaps)
    }
    CatalogTab {
        id: updatesTab
        objectName: "mapUpdatesTab"
        width: implicitWidth * catalogBar.widthScale
        text: catalogBar.updatesLabel
        onClicked: catalogBar.viewRequested(MapDownloads.Updates)
    }
}
