pragma ComponentBehavior: Bound

import QtQuick
import QtPositioning
import Osmlin

QtObject {
    id: state
    objectName: "searchHistoryState"

    required property MapSearch search
    required property SearchHistory history
    required property SearchHistory navigationHistory
    required property Tracks tracks
    required property bool showingHistory
    required property bool selectingRoutePoint
    required property var deviceCoordinate
    required property var mapCoordinate

    property int revision: 0
    property string filter: ""
    property var selectedCategories: []
    property int sourceFilter: 0
    property int sortMode: 0
    property bool selecting: false
    property var selectedRows: []

    function cancelSelection() {
        selecting = false
        selectedRows = []
    }
    onSortModeChanged: cancelSelection()
    onSourceFilterChanged: cancelSelection()
    onFilterChanged: cancelSelection()
    onSelectedCategoriesChanged: cancelSelection()
    onShowingHistoryChanged: {
        if (!showingHistory)
            cancelSelection()
        else
            refresh()
    }

    function categoryName(row) {
        const key = search.historyPoiCategory(row.historyPoiCategoryKey, row.historyPoiSubtypeKey)
        if (key.length)
            return search.historyPoiCategoryTitle(key)
        if (row.historyResolvedAddress)
            return qsTranslate("SearchPage", "Address")
        switch (row.historyPointType) {
        case "address": return qsTranslate("SearchPage", "Address")
        case "poi": case "poi_type": case "custom_poi_filter": return qsTranslate("SearchPage", "POI")
        case "favorite": return qsTranslate("SearchPage", "Favorite")
        case "gpx": case "gpx_file": return qsTranslate("SearchPage", "GPX track")
        case "location": return qsTranslate("SearchPage", "Location")
        case "map_marker": return qsTranslate("SearchPage", "Map marker")
        case "marker": return qsTranslate("SearchPage", "Marker")
        case "bug": return qsTranslate("SearchPage", "OSM bug")
        case "photonote": return qsTranslate("SearchPage", "Photo")
        case "destination": return qsTranslate("SearchPage", "Destination")
        case "videonote": return qsTranslate("SearchPage", "Video")
        case "world_region_show_on_map": return qsTranslate("SearchPage", "Regions")
        case "wpt": return qsTranslate("SearchPage", "Waypoint")
        default: return ""
        }
    }

    readonly property var categoryHistory: {
        const currentRevision = revision
        const rows = !history ? [] : sortMode === 0
            ? history.filteredHistory(navigationHistory, filter)
            : history.historyByDistance(navigationHistory, filter,
                sortMode === 1 ? deviceCoordinate ?? QtPositioning.coordinate() : mapCoordinate, tracks)
        return rows.filter(row => !(history?.enabled ?? false) || !(navigationHistory?.enabled ?? false)
                           || sourceFilter === 0 || row.historyNavigation === (sourceFilter === 2))
    }
    readonly property var categories: {
        const counts = new Map()
        for (const row of categoryHistory) {
            const name = categoryName(row)
            if (name.length)
                counts.set(name, (counts.get(name) ?? 0) + 1)
        }
        return Array.from(counts.keys()).sort((a, b) => counts.get(b) - counts.get(a))
    }
    onCategoriesChanged: {
        const remaining = selectedCategories.filter(name => categories.includes(name))
        if (remaining.length !== selectedCategories.length)
            selectedCategories = remaining
    }
    readonly property var combined: selectedCategories.length
        ? categoryHistory.filter(row => selectedCategories.includes(categoryName(row))) : categoryHistory
    onCombinedChanged: {
        refresh()
        if (selecting)
            cancelSelection()
    }
    readonly property bool anyEnabled: (history?.enabled ?? false) || (navigationHistory?.enabled ?? false)
    property ListModel model: ListModel {}

    function refresh() {
        if (!showingHistory) return
        model.clear()
        model.append(combined)
    }
    function updateSourceFromSettings() {
        const searchEnabled = history?.enabled ?? false
        const navigationEnabled = navigationHistory?.enabled ?? false
        if (!searchEnabled)
            sourceFilter = navigationEnabled ? 2 : 0
        else if (!navigationEnabled)
            sourceFilter = 1
    }
    function accessEntry(navigation, token) {
        if (selectingRoutePoint && !navigation)
            return
        const source = navigation ? navigationHistory : history
        if (source && token)
            source.accessEntry(token)
    }
    function removeRows(selected) {
        const searchTokens = []
        const navigationTokens = []
        for (const index of selected) {
            const entry = combined[index]
            if (entry)
                (entry.historyNavigation ? navigationTokens : searchTokens).push(entry.historyEntryToken)
        }
        if (searchTokens.length)
            history.removeSelectedTokens(searchTokens)
        if (navigationTokens.length && navigationHistory)
            navigationHistory.removeSelectedTokens(navigationTokens)
    }
    function sourceChanged(enabledChanged) {
        revision++
        if (enabledChanged)
            updateSourceFromSettings()
        cancelSelection()
    }
    property Connections searchChanges: Connections {
        target: state.history
        function onModelReset() { state.sourceChanged(false) }
        function onEnabledChanged() { state.sourceChanged(true) }
    }
    property Connections navigationChanges: Connections {
        target: state.navigationHistory
        function onModelReset() { state.sourceChanged(false) }
        function onEnabledChanged() { state.sourceChanged(true) }
    }
    property Connections trackChanges: Connections {
        target: state.tracks
        function onModelReset() { state.revision++ }
        function onRowsInserted() { state.revision++ }
        function onRowsRemoved() { state.revision++ }
        function onDataChanged() { state.revision++ }
    }
}
