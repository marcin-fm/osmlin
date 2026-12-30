pragma ComponentBehavior: Bound

import QtQuick

Connections {
    required property var workflow
    required property var savedPlaces
    required property var offlineNavigation
    required property var window
    target: workflow
    function onSavedPlaceRequested(location, title, detail) {
        savedPlaces.showSavedPlace(location, title, detail, false)
    }
    function onGeoLinkRequested(target) {
        window.openGeoLink(target)
    }
    function onWikipediaDownloadsRequested(location, title) {
        window.openWikipediaDownloads(location, title)
    }
    function onMapDownloadsRequested() {
        offlineNavigation.openFromArticle()
    }
    function onTrackOverviewRequested(row, title, travelContext) {
        savedPlaces.openTrackOverview(row, title, travelContext)
    }
    function onNotificationRequested(message) {
        window.showPassiveNotification(message)
    }
    function onArticleRemoved(message, action, undo) {
        window.showPassiveNotification(message, "long", action, undo)
    }
}
