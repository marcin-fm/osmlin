pragma ComponentBehavior: Bound

import QtQuick

Connections {
    required property var workflow
    required property var window
    required property var places
    required property var pluginWorkflow
    required property var directions
    required property var selection
    target: workflow
    function onDismissRunNotice() { window.previousRunStarted = undefined }
    function onDashboardRequested() { window.pageStack.layers.push(workflow.page) }
    function onPagePushRequested(page) { window.pageStack.layers.push(page) }
    function onPageReplaceRequested(page) {
        window.pageStack.layers.pop()
        window.pageStack.layers.push(page)
    }
    function onCloseRequested() { window.pageStack.layers.pop() }
    function onFavoritesRequested() {
        window.pageStack.layers.pop()
        places.openMyPlaces(0)
    }
    function onPluginsRequested() {
        window.pageStack.layers.pop()
        pluginWorkflow.pluginsAction.trigger()
    }
    function onDirectionsRequested(location) {
        window.pageStack.layers.clear()
        selection.dismiss()
        directions.routeToDestination(location)
    }
    function onSavedPlaceRequested(location, title, detail, favorite) {
        places.showSavedPlace(location, title, detail, favorite)
    }
}
