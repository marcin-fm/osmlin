pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "dashboardPage"

    required property SearchHistory history
    required property RoutePlanner planner
    required property var profiles
    required property BundledPlugins plugins
    required property var nearbyFavorites
    required property bool canSearch
    property var previousRunStarted

    signal closeRequested
    signal searchRequested
    signal historyRequested
    signal favoritesRequested
    signal routeDetailsRequested
    signal routeStopsRequested
    signal routeWaypointChosen(point location, string title)
    signal pluginsRequested
    signal dismissRunNotice
    signal placeChosen(point location, string title, string detail, bool favorite)
    signal directionsRequested(point location)
    readonly property var options: profiles?.dashboardOptions ?? ({route: true, waypoints: true, history: true, favorites: true, plugins: true, historyRows: 5, favoriteRows: 5})
    readonly property var featuredPlugins: {
        if (!plugins)
            return []
        const eligible = plugins.catalog.filter(plugin =>
            !["skimaps.plugin", "nauticalPlugin.plugin", "osmand.development"].includes(plugin.id))
        const active = eligible.filter(plugin => plugins.activeIds.includes(plugin.id))
        const inactive = eligible.filter(plugin => !plugins.activeIds.includes(plugin.id))
        return inactive.slice(0, 1).concat(active, inactive.slice(1)).slice(0, 5)
    }
    function closeWaypointMenus() {
        for (let index = 0; index < waypointRows.count; ++index)
            waypointRows.itemAt(index)?.closeActions()
        destinationRow.closeActions()
    }
    onVisibleChanged: if (!visible) closeWaypointMenus()
    Connections {
        target: page.flickable
        function onContentYChanged() { page.closeWaypointMenus() }
    }

    title: qsTr("Dashboard")
    actions: Kirigami.Action {
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component PlaceRow: RowLayout {
        id: row
        required property string name
        required property string detail
        required property point location
        required property bool favorite

        QQC.ItemDelegate {
            objectName: row.favorite ? "dashboardFavorite" : "dashboardHistoryEntry"
            Layout.fillWidth: true
            text: row.detail.length ? qsTr("%1 · %2").arg(row.name).arg(row.detail) : row.name
            onClicked: page.placeChosen(row.location, row.name, row.detail, row.favorite)
        }
        QQC.ToolButton {
            objectName: row.favorite ? "dashboardFavoriteDirections" : "dashboardHistoryDirections"
            text: qsTr("Directions")
            icon.name: "go-jump"
            display: QQC.AbstractButton.IconOnly
            Accessible.name: qsTr("Directions to %1").arg(row.name)
            enabled: page.canSearch && !page.planner.guiding
            onClicked: page.directionsRequested(row.location)
        }
    }

    component WaypointRow: RowLayout {
        id: waypoint
        required property int targetIndex
        required property point location
        required property string label
        property bool destination: false
        function closeActions() { waypointActions.close() }
        onTargetIndexChanged: waypointActions.close()
        onLocationChanged: waypointActions.close()

        QQC.ItemDelegate {
            objectName: waypoint.destination ? "dashboardDestination" : "dashboardWaypoint-" + waypoint.targetIndex
            Layout.fillWidth: true
            text: waypoint.label
            icon.name: waypoint.destination ? "go-jump" : "mark-location"
            onClicked: page.routeWaypointChosen(waypoint.location, waypoint.label)
        }
        QQC.ToolButton {
            objectName: "dashboardDestinationDirections"
            visible: waypoint.destination && page.planner.state === RoutePlanner.Ready
            enabled: !page.planner.publicTransport
            text: qsTr("Directions")
            Accessible.name: qsTr("Directions to %1").arg(waypoint.label)
            icon.name: "go-jump"
            display: QQC.AbstractButton.IconOnly
            onClicked: page.routeDetailsRequested()
        }
        QQC.ToolButton {
            id: actionsButton
            objectName: "dashboardWaypointActions-" + waypoint.targetIndex
            visible: waypointsCard.editable
            text: qsTr("Actions for %1").arg(waypoint.label)
            Accessible.name: waypointsCard.expanded && waypointsCard.stops.length
                ? text : qsTr("Remove %1").arg(waypoint.label)
            icon.name: "overflow-menu"
            display: QQC.AbstractButton.IconOnly
            onClicked: {
                if (waypointsCard.expanded && waypointsCard.stops.length)
                    waypointActions.open()
                else
                    page.confirmWaypointRemoval(waypoint.targetIndex, waypoint.location, waypoint.label)
            }

            QQC.Menu {
                id: waypointActions
                objectName: "dashboardWaypointMenu"
                y: actionsButton.height
                QQC.MenuItem {
                    objectName: "dashboardVisitBefore-" + waypoint.targetIndex
                    text: qsTr("Visit before")
                    visible: waypoint.targetIndex > 0
                    height: visible ? implicitHeight : 0
                    onTriggered: page.planner.moveRouteTarget(waypoint.targetIndex, -1)
                }
                QQC.MenuItem {
                    objectName: "dashboardVisitAfter-" + waypoint.targetIndex
                    text: qsTr("Visit after")
                    visible: !waypoint.destination
                    height: visible ? implicitHeight : 0
                    onTriggered: page.planner.moveRouteTarget(waypoint.targetIndex, 1)
                }
                QQC.MenuItem {
                    objectName: "dashboardRemoveWaypoint-" + waypoint.targetIndex
                    text: qsTr("Remove")
                    onTriggered: page.confirmWaypointRemoval(waypoint.targetIndex, waypoint.location, waypoint.label)
                }
            }
        }
    }

    function confirmWaypointRemoval(index: int, location: point, label: string) {
        removeWaypoint.targetIndex = index
        removeWaypoint.location = location
        removeWaypoint.label = label
        removeWaypoint.open()
    }

    ColumnLayout {
        QQC.GroupBox {
            Layout.fillWidth: true
            visible: page.previousRunStarted instanceof Date && !isNaN(page.previousRunStarted.getTime())
            contentItem: ColumnLayout {
                QQC.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("osmlin did not close normally last time.")
                }
                QQC.Button {
                    objectName: "dashboardRunDiagnostics"
                    text: qsTr("View diagnostics")
                    onClicked: runDiagnostics.open()
                }
                QQC.Button {
                    objectName: "dismissDashboardRunNotice"
                    text: qsTr("Dismiss")
                    onClicked: page.dismissRunNotice()
                }
            }
        }
        QQC.GroupBox {
            Layout.fillWidth: true
            visible: page.profiles !== null && page.profiles.dashboardEntry === ""
            label: QQC.Label {
                text: qsTr("Open the dashboard at startup?")
                width: parent.width
                wrapMode: Text.Wrap
            }
            contentItem: ColumnLayout {
                QQC.Button {
                    objectName: "useDashboard"
                    Layout.fillWidth: true
                    text: qsTr("Use dashboard")
                    onClicked: page.profiles.dashboardEntry = "dashboard"
                }
                QQC.Button {
                    objectName: "useMainMenu"
                    Layout.fillWidth: true
                    text: qsTr("Use main menu")
                    onClicked: {
                        page.profiles.dashboardEntry = "menu"
                        page.closeRequested()
                    }
                }
            }
        }
        QQC.Button {
            objectName: "dashboardConfigure"
            text: qsTr("Configure dashboard")
            enabled: page.profiles !== null
            onClicked: optionsDialog.open()
        }
        QQC.Button {
            objectName: "dashboardSearch"
            Layout.fillWidth: true
            icon.name: "edit-find"
            text: qsTr("Search")
            enabled: page.canSearch
            onClicked: page.searchRequested()
        }

        QQC.GroupBox {
            objectName: "dashboardCurrentRoute"
            Layout.fillWidth: true
            title: qsTr("Current route")
            visible: page.options.route && page.planner.state === RoutePlanner.Ready

            ColumnLayout {
                anchors.fill: parent
                QQC.Label {
                    Layout.fillWidth: true
                    text: page.planner.summary
                    wrapMode: Text.Wrap
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    QQC.Button {
                        objectName: "dashboardRouteInfo"
                        text: qsTr("Info")
                        onClicked: page.routeDetailsRequested()
                    }
                    QQC.Button {
                        objectName: "dashboardGuidance"
                        text: page.planner.guiding ? qsTr("Pause")
                            : page.planner.guidancePaused ? qsTr("Continue") : qsTr("Start")
                        enabled: !page.planner.publicTransport
                        onClicked: {
                            if (page.planner.guiding)
                                page.planner.pauseGuidance()
                            else
                                page.planner.startGuidance()
                        }
                    }
                    QQC.Button {
                        text: qsTr("Cancel route")
                        onClicked: cancelRoute.open()
                    }
                }
            }
        }

        QQC.GroupBox {
            id: waypointsCard
            objectName: "dashboardWaypoints"
            property bool expanded: false
            readonly property var destination: page.planner.routeDestination
            readonly property var stops: page.planner.stops
            readonly property bool editable: page.planner.hasDestination && !page.planner.guiding
                && !page.planner.guidancePaused && !page.planner.followingTrack && !page.planner.publicTransport
            Layout.fillWidth: true
            title: qsTr("Waypoints (%1)").arg(stops.length + 1)
            visible: page.options.waypoints && destination.isValid

            ColumnLayout {
                anchors.fill: parent
                Repeater {
                    id: waypointRows
                    model: waypointsCard.expanded ? waypointsCard.stops : []
                    delegate: WaypointRow {
                        required property int index
                        required property point modelData
                        Layout.fillWidth: true
                        targetIndex: index
                        location: modelData
                        label: qsTr("Stop %1").arg(index + 1)
                    }
                }
                WaypointRow {
                    id: destinationRow
                    Layout.fillWidth: true
                    targetIndex: waypointsCard.stops.length
                    destination: true
                    label: qsTr("Destination")
                    location: Qt.point(waypointsCard.destination.longitude, waypointsCard.destination.latitude)
                }
                QQC.Button {
                    objectName: "dashboardShowWaypoints"
                    visible: waypointsCard.stops.length > 0
                    text: waypointsCard.expanded ? qsTr("Collapse") : qsTr("Show all")
                    onClicked: waypointsCard.expanded = !waypointsCard.expanded
                }
                QQC.Button {
                    objectName: "dashboardEditWaypoints"
                    visible: waypointsCard.editable
                    text: qsTr("Edit stops")
                    onClicked: page.routeStopsRequested()
                }
            }
        }

        QQC.GroupBox {
            objectName: "dashboardHistory"
            Layout.fillWidth: true
            title: qsTr("History")
            visible: page.options.history && historyItems.count > 0

            ColumnLayout {
                anchors.fill: parent
                Repeater {
                    id: historyItems
                    model: page.history?.enabled ? page.history : null
                    delegate: PlaceRow {
                        required property int index
                        required property string placeTitle
                        required property string placeDetail
                        required property point placeLocation
                        visible: index < page.options.historyRows
                        Layout.fillWidth: true
                        name: placeTitle
                        detail: placeDetail
                        location: placeLocation
                        favorite: false
                    }
                }
                QQC.Button {
                    objectName: "dashboardAllHistory"
                    text: qsTr("Show all")
                    Accessible.name: qsTr("Show all history")
                    onClicked: page.historyRequested()
                }
            }
        }

        QQC.GroupBox {
            objectName: "dashboardFavorites"
            Layout.fillWidth: true
            title: qsTr("Favorites")
            visible: page.options.favorites && page.nearbyFavorites.length > 0

            ColumnLayout {
                anchors.fill: parent
                Repeater {
                    model: page.nearbyFavorites
                    delegate: PlaceRow {
                        required property var modelData
                        Layout.fillWidth: true
                        name: modelData.name
                        detail: modelData.group
                        location: modelData.location
                        favorite: true
                    }
                }
                QQC.Button {
                    objectName: "dashboardAllFavorites"
                    text: qsTr("Show all")
                    Accessible.name: qsTr("Show all favorites")
                    onClicked: page.favoritesRequested()
                }
            }
        }
        QQC.GroupBox {
            objectName: "dashboardPlugins"
            Layout.fillWidth: true
            title: qsTr("Plugins")
            visible: page.options.plugins && page.featuredPlugins.length > 0

            ColumnLayout {
                anchors.fill: parent

                Repeater {
                    model: page.featuredPlugins

                    QQC.ItemDelegate {
                        required property var modelData
                        objectName: "dashboardPlugin-" + modelData.id
                        Layout.fillWidth: true
                        icon.name: modelData.icon
                        text: page.plugins.activeIds.includes(modelData.id)
                            ? qsTr("%1 · Enabled").arg(modelData.name)
                            : modelData.name
                        onClicked: page.pluginsRequested()
                    }
                }

                QQC.Button {
                    text: qsTr("Manage plugins")
                    onClicked: page.pluginsRequested()
                }
            }
        }
    }

    QQC.Dialog {
        id: runDiagnostics
        objectName: "dashboardRunDiagnosticsDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        modal: true
        title: qsTr("Previous session")
        standardButtons: QQC.Dialog.Close
        contentItem: QQC.Label {
            objectName: "dashboardRunDiagnosticsText"
            wrapMode: Text.Wrap
            text: runDiagnostics.opened && page.previousRunStarted instanceof Date
                ? qsTr("Started: %1\nPlatform: %2\nThe session ended without recording a normal shutdown.")
                    .arg(Qt.formatDateTime(page.previousRunStarted, Qt.DefaultLocaleShortDate)).arg(Qt.platform.os)
                : ""
        }
    }

    QQC.Dialog {
        id: optionsDialog
        objectName: "dashboardOptions"
        title: qsTr("Configure dashboard")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        function revealFocusedControl(control): void {
            const viewport = optionsScroll.contentItem
            if (!control.activeFocus || !viewport || !viewport.contentItem)
                return
            const top = control.mapToItem(viewport.contentItem, 0, 0).y
            const bottom = top + control.height
            let target = viewport.contentY
            if (top < target)
                target = top
            else if (bottom > target + viewport.height)
                target = bottom - viewport.height
            viewport.contentY = Math.max(0, Math.min(target, Math.max(0, viewport.contentHeight - viewport.height)))
        }
        onOpened: {
            routeEnabled.checked = page.options.route
            waypointsEnabled.checked = page.options.waypoints
            historyEnabled.checked = page.options.history
            favoritesEnabled.checked = page.options.favorites
            pluginsEnabled.checked = page.options.plugins
            historyRows.value = page.options.historyRows
            favoriteRows.value = page.options.favoriteRows
        }
        onAccepted: page.profiles?.setDashboardOptions({
            route: routeEnabled.checked, waypoints: waypointsEnabled.checked, history: historyEnabled.checked,
            favorites: favoritesEnabled.checked, plugins: pluginsEnabled.checked, historyRows: historyRows.value,
            favoriteRows: favoriteRows.value
        })
        contentItem: QQC.ScrollView {
            id: optionsScroll
            objectName: "dashboardOptionsScroll"
            implicitWidth: optionsFields.implicitWidth
            implicitHeight: Math.min(contentHeight, (optionsDialog.parent?.height ?? 720) * 0.65)
            contentWidth: availableWidth
            contentHeight: optionsFields.implicitHeight
            clip: true
            onHeightChanged: {
                for (const control of [routeEnabled, waypointsEnabled, historyEnabled, historyRows,
                                       favoritesEnabled, favoriteRows, pluginsEnabled]) {
                    if (control.activeFocus)
                        Qt.callLater(optionsDialog.revealFocusedControl, control)
                }
            }
            QQC.ScrollBar.horizontal.policy: QQC.ScrollBar.AlwaysOff
            ColumnLayout {
                id: optionsFields
                width: optionsScroll.availableWidth
                QQC.CheckBox { id: routeEnabled; objectName: "dashboardRouteEnabled"; text: qsTr("Current route"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
                QQC.CheckBox { id: waypointsEnabled; objectName: "dashboardWaypointsEnabled"; text: qsTr("Waypoints"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
                QQC.CheckBox { id: historyEnabled; objectName: "dashboardHistoryEnabled"; text: qsTr("History"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
                QQC.SpinBox { id: historyRows; objectName: "dashboardHistoryRows"; from: 1; to: 10; enabled: historyEnabled.checked; Accessible.name: qsTr("History rows"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
                QQC.CheckBox { id: favoritesEnabled; objectName: "dashboardFavoritesEnabled"; text: qsTr("Favorites"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
                QQC.SpinBox { id: favoriteRows; objectName: "dashboardFavoriteRows"; from: 1; to: 10; enabled: favoritesEnabled.checked; Accessible.name: qsTr("Favorites rows"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
                QQC.CheckBox { id: pluginsEnabled; objectName: "dashboardPluginsEnabled"; text: qsTr("Plugins"); onActiveFocusChanged: if (activeFocus) optionsDialog.revealFocusedControl(this) }
            }
        }
    }

    QQC.Dialog {
        id: removeWaypoint
        objectName: "dashboardWaypointRemoval"
        property int targetIndex
        property point location
        property string label
        title: qsTr("Remove waypoint?")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.No
        contentItem: QQC.Label { text: removeWaypoint.label }
        onAccepted: page.planner.removeRouteTarget(targetIndex, location)
    }

    QQC.Dialog {
        id: cancelRoute
        title: qsTr("Cancel the current route?")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.No
        onAccepted: page.planner.clear()
    }
}
