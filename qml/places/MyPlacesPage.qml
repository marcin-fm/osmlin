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

    signal tabChosen(int tab)
    signal placeChosen(point location, string title, string detail, string address)
    signal trackChosen(int row, string title)
    signal closeRequested

    title: qsTr("My Places")
    padding: 0
    actions: tabs.currentIndex === 0 ? favoritesPage.actions : tracksPage.actions

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        QQC.TabBar {
            id: tabs
            Layout.fillWidth: true
            currentIndex: page.selectedTab

            QQC.TabButton {
                objectName: "myPlacesFavoritesTab"
                text: qsTr("Favorites")
                onClicked: page.tabChosen(0)
            }
            QQC.TabButton {
                objectName: "myPlacesTracksTab"
                text: qsTr("Tracks")
                onClicked: page.tabChosen(1)
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex

            FavoritesPage {
                id: favoritesPage
                favorites: page.favorites
                onPlaceChosen: (location, title, detail, address) => page.placeChosen(location, title, detail, address)
                onCloseRequested: page.closeRequested()
            }

            TracksPage {
                id: tracksPage
                tracks: page.tracks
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
