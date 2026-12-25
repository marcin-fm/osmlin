pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import Osmlin
import org.kde.kirigami as Kirigami

QtObject {
    id: workflow
    objectName: "dashboardWorkflow"

    required property SearchHistory history
    required property var favorites
    required property var profiles
    required property RoutePlanner planner
    required property BundledPlugins plugins
    required property var mapView
    required property var searchPage
    required property var directionsPage
    required property var routeStopsPage
    required property var pageDepth
    required property bool firstRun
    required property bool downloadsAvailable
    required property bool openDashboardOnStartup
    required property string dashboardEntry
    property var previousRunStarted

    property var action: Kirigami.Action {
        objectName: "dashboardAction"

        text: qsTranslate("Main", "Dashboard")
        icon.name: workflow.isMenu ? "view-dashboard" : ""
        icon.source: workflow.drawerIconSource("dashboard")
        onTriggered: workflow.dashboardRequested()
    }

    signal dismissRunNotice
    signal pageReplaceRequested(var page)
    signal pagePushRequested(var page)
    signal closeRequested
    signal favoritesRequested
    signal pluginsRequested
    signal directionsRequested(point location)
    signal savedPlaceRequested(point location, string title, string detail, bool favorite)
    signal dashboardRequested()

    required property bool isMenu
    required property var drawerIconSource

    property Component page: Component {
        DashboardPage {
            history: workflow.history
            previousRunStarted: workflow.previousRunStarted
            planner: workflow.planner
            profiles: workflow.profiles
            plugins: workflow.plugins
            nearbyFavorites: workflow.favorites?.nearby(
                workflow.mapView.markerSortReference(),
                workflow.profiles?.dashboardOptions.favoriteRows ?? 5) ?? []
            canSearch: workflow.mapView.mapName.length > 0
            onDismissRunNotice: workflow.dismissRunNotice()
            onCloseRequested: workflow.closeRequested()
            onSearchRequested: workflow.pageReplaceRequested(workflow.searchPage)
            onHistoryRequested: workflow.openHistory()
            onFavoritesRequested: workflow.favoritesRequested()
            onRouteDetailsRequested: workflow.pageReplaceRequested(workflow.directionsPage)
            onRouteStopsRequested: workflow.pageReplaceRequested(workflow.routeStopsPage)
            onRouteWaypointChosen: (location, title) =>
                workflow.savedPlaceRequested(location, title, "", false)
            onPluginsRequested: workflow.pluginsRequested()
            onPlaceChosen: (location, title, detail, favorite) =>
                workflow.savedPlaceRequested(location, title,
                    favorite ? detail : qsTranslate("Main", "History entry — source details may have changed"),
                    favorite)
            onDirectionsRequested: location => workflow.directionsRequested(location)
        }
    }

    function openHistory() {
        workflow.mapView.search.browseAddresses(MapSearch.Everywhere)
        workflow.mapView.search.query = ""
        workflow.pageReplaceRequested(workflow.searchPage)
    }

    function deferStartupDashboard() {
        if (workflow.firstRun && workflow.downloadsAvailable)
            return
        if (!workflow.openDashboardOnStartup || workflow.dashboardEntry !== "dashboard")
            return

        Qt.callLater(function() {
            if (workflow.pageDepth === 1
                    && !(workflow.firstRun && workflow.downloadsAvailable)
                    && workflow.openDashboardOnStartup
                    && workflow.dashboardEntry === "dashboard")
                workflow.pagePushRequested(workflow.page)
        })
    }
}
