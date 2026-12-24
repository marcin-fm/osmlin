pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.Page {
    id: page
    objectName: "myPlacesPage"

    required property Favorites favorites
    required property Tracks tracks
    property PlaceBackup placeBackup
    property OsmGpxUpload osmGpxUpload
    property ApplicationProfiles profiles
    property MapLocation mapLocation
    property point mapCenter
    property int selectedTab: 0
    property bool compactLayout: false
    property bool routeStopsAvailable: false
    readonly property int currentTab: compactLayout ? compactTabs.currentIndex : tabs.currentIndex

    signal tabChosen(int tab)
    signal placeChosen(point location, string title, string detail, string address)
    signal routeTargetRequested(point location, string target)
    signal trackChosen(int row, string title)
    signal closeRequested

    title: qsTr("My Places")
    padding: 0
    actions: currentTab === 0 ? favoritesPage.actions : tracksPage.actions

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        QQC.TabBar {
            id: tabs
            Layout.fillWidth: true
            visible: !page.compactLayout
            currentIndex: page.selectedTab

            QQC.TabButton {
                objectName: page.compactLayout ? "" : "myPlacesFavoritesTab"
                text: qsTr("Favorites")
                onClicked: page.tabChosen(0)
            }
            QQC.TabButton {
                objectName: page.compactLayout ? "" : "myPlacesTracksTab"
                text: qsTr("Tracks")
                onClicked: page.tabChosen(1)
            }
        }

        QQC.TabBar {
            id: compactTabs
            Layout.fillWidth: true
            visible: page.compactLayout
            currentIndex: page.selectedTab
            padding: 0
            spacing: 0
            background: Rectangle { color: Kirigami.Theme.backgroundColor }

            CompactTabButton {
                objectName: page.compactLayout ? "myPlacesFavoritesTab" : ""
                text: qsTr("Favorites")
                onClicked: page.tabChosen(0)
            }
            CompactTabButton {
                objectName: page.compactLayout ? "myPlacesTracksTab" : ""
                text: qsTr("Tracks")
                onClicked: page.tabChosen(1)
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: page.currentTab

            FavoritesPage {
                id: favoritesPage
                favorites: page.favorites
                compactLibrary: page.compactLayout
                routeStopsAvailable: page.routeStopsAvailable
                onPlaceChosen: (location, title, detail, address) => page.placeChosen(location, title, detail, address)
                onRouteTargetRequested: (location, target) => page.routeTargetRequested(location, target)
                onCloseRequested: page.closeRequested()
            }

            TracksPage {
                id: tracksPage
                tracks: page.tracks
                compactLibrary: page.compactLayout
                placeBackup: page.placeBackup
                osmGpxUpload: page.osmGpxUpload
                profiles: page.profiles
                mapLocation: page.mapLocation
                mapCenter: page.mapCenter
                onTrackChosen: (row, title) => page.trackChosen(row, title)
                onCloseRequested: page.closeRequested()
            }
        }
    }
}
