pragma ComponentBehavior: Bound

import QtQuick

Connections {
    required property var workflow
    required property var savedPlacesWorkflow
    required property var offlineWorkflow
    required property var window
    target: workflow
    function onSavedPlaceRequested(location, title, detail) {
        savedPlacesWorkflow.showSavedPlace(location, title, detail, false)
    }
    function onGeoLinkRequested(target) {
        window.openGeoLink(target)
    }
    function onWikipediaDownloadsRequested(location, title) {
        offlineWorkflow.openWikipedia(location, title)
    }
    function onMapDownloadsRequested() {
        offlineWorkflow.openFromArticle()
    }
    function onTrackOverviewRequested(row, title, travelContext) {
        savedPlacesWorkflow.openTrackOverview(row, title, travelContext)
    }
    function onNotificationRequested(message) {
        window.showPassiveNotification(message)
    }
    function onArticleRemoved(message, action, undo) {
        window.showPassiveNotification(message, "long", action, undo)
    }
}
