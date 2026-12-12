pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtQml.Models
import QtPositioning
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "searchPage"

    required property MapSearch search
    required property bool compactLayout
    property var nearbyOrigin: null
    property ApplicationProfiles profiles
    property SearchHistory history
    property SearchHistory navigationHistory
    // Choosing an ordinary route point does not access Search history in OsmAnd.
    property bool selectingRoutePoint: false
    property MapLocation historyLocation
    property point historyMapCenter
    property Tracks tracks
    readonly property string incompleteLatitude: tabs.currentIndex === 0
        && !search.favoriteScope.length && !search.category.length && !search.addressScope.length
        && search.addressMode === MapSearch.Everywhere
        ? search.incompleteLatitude(search.query) : ""
    readonly property var deviceCoordinate: historyLocation?.deviceCoordinate
    readonly property var mapCoordinate: QtPositioning.coordinate(historyMapCenter.y, historyMapCenter.x)
    readonly property real deviceDistanceFromMapCenter: deviceCoordinate?.isValid
        ? deviceCoordinate.distanceTo(mapCoordinate) : NaN
    readonly property bool choosingCategory: tabs.currentIndex === 1
        && !search.category.length && !search.favoriteScope.length && !search.query.trim().length
    readonly property bool showingHistory: history !== null && tabs.currentIndex === 2
        && !search.favoriteScope.length && !search.query.trim().length
    property int historyRevision: 0
    property string historyFilter: ""
    property var historySelectedCategories: []
    property int historySourceFilter: 0
    property int historySortMode: 0
    onHistorySortModeChanged: {
        selectingHistory = false
        selectedHistoryRows = []
    }
    onHistorySourceFilterChanged: {
        selectingHistory = false
        selectedHistoryRows = []
    }
    onHistoryFilterChanged: {
        selectingHistory = false
        selectedHistoryRows = []
    }
    onHistorySelectedCategoriesChanged: {
        selectingHistory = false
        selectedHistoryRows = []
    }
    property bool selectingHistory: false
    property var selectedHistoryRows: []
    onShowingHistoryChanged: {
        if (!showingHistory) {
            selectingHistory = false
            selectedHistoryRows = []
        }
    }
    readonly property var matchingHistory: {
        const revision = historyRevision
        return history && tabs.currentIndex !== 1 && search.addressMode === MapSearch.Everywhere
            && !search.favoriteScope.length && search.query.trim().length
            ? history.matchingWithNavigation(search.query, navigationHistory, !search.category.length) : []
    }
    function historyCategoryName(row) {
        const key = search.historyPoiCategory(row.historyPoiCategoryKey, row.historyPoiSubtypeKey)
        if (key.length)
            return search.historyPoiCategoryTitle(key)
        if (row.historyResolvedAddress)
            return qsTr("Address")
        switch (row.historyPointType) {
        case "address": return qsTr("Address")
        case "poi": case "poi_type": case "custom_poi_filter": return qsTr("POI")
        case "favorite": return qsTr("Favorite")
        case "gpx": case "gpx_file": return qsTr("GPX track")
        case "location": return qsTr("Location")
        case "map_marker": return qsTr("Map marker")
        case "marker": return qsTr("Marker")
        case "bug": return qsTr("OSM bug")
        case "photonote": return qsTr("Photo")
        case "destination": return qsTr("Destination")
        case "videonote": return qsTr("Video")
        case "world_region_show_on_map": return qsTr("Regions")
        case "wpt": return qsTr("Waypoint")
        default: return ""
        }
    }
    readonly property var categoryHistory: {
        const revision = historyRevision
        const origin = historySortMode === 1 ? historyLocation?.deviceCoordinate
                     : QtPositioning.coordinate(historyMapCenter.y, historyMapCenter.x)
        const rows = !history ? [] : historySortMode === 0
            ? history.filteredHistory(navigationHistory, historyFilter)
            : history.historyByDistance(navigationHistory, historyFilter, origin ?? QtPositioning.coordinate(), tracks)
        return rows.filter(row => !(history?.enabled ?? false) || !(navigationHistory?.enabled ?? false)
                           || historySourceFilter === 0 || row.historyNavigation === (historySourceFilter === 2))
    }
    readonly property var historyCategories: {
        const counts = new Map()
        for (const row of categoryHistory) {
            const name = historyCategoryName(row)
            if (name.length)
                counts.set(name, (counts.get(name) ?? 0) + 1)
        }
        return Array.from(counts.keys()).sort((a, b) => counts.get(b) - counts.get(a))
    }
    onHistoryCategoriesChanged: {
        const remaining = historySelectedCategories.filter(name => historyCategories.includes(name))
        if (remaining.length !== historySelectedCategories.length)
            historySelectedCategories = remaining
    }
    readonly property var combinedHistory: historySelectedCategories.length
        ? categoryHistory.filter(row => historySelectedCategories.includes(historyCategoryName(row))) : categoryHistory
    onCombinedHistoryChanged: {
        refreshCombinedHistory()
        if (selectingHistory) {
            selectingHistory = false
            selectedHistoryRows = []
        }
    }
    readonly property bool anyHistoryEnabled: (history?.enabled ?? false) || (navigationHistory?.enabled ?? false)

    function updateHistorySourceFromSettings() {
        const searchEnabled = history?.enabled ?? false
        const navigationEnabled = navigationHistory?.enabled ?? false
        if (!searchEnabled)
            historySourceFilter = navigationEnabled ? 2 : 0
        else if (!navigationEnabled)
            historySourceFilter = 1
    }

    Component.onCompleted: {
        if (nearbyOrigin !== null)
            tabs.currentIndex = 1
        const useMapCenter = !deviceCoordinate?.isValid
            || (!historyLocation.following && !(deviceDistanceFromMapCenter < 50))
        search.beginOriginSession(page, nearbyOrigin !== null ? nearbyOrigin
            : useMapCenter ? historyMapCenter
            : Qt.point(deviceCoordinate.longitude, deviceCoordinate.latitude), nearbyOrigin !== null || useMapCenter)
        updateHistorySourceFromSettings()
        refreshCombinedHistory()
    }

    function accessHistoryEntry(navigation, token) {
        if (selectingRoutePoint && !navigation)
            return
        const source = navigation ? navigationHistory : history
        if (source && token)
            source.accessEntry(token)
    }

    function removeHistoryRows(selected) {
        const searchRows = []
        const navigationRows = []
        for (const index of selected) {
            const entry = combinedHistory[index]
            if (entry)
                (entry.historyNavigation ? navigationRows : searchRows).push(entry.historySourceRow)
        }
        // Each store commits independently; retain and display either store's error.
        if (searchRows.length)
            history.removeSelected(searchRows)
        if (navigationRows.length && navigationHistory)
            navigationHistory.removeSelected(navigationRows)
    }
    signal placeChosen(point location, string title, string detail, bool wikipedia, var osmPoi, bool historical, string address, bool favorite, var historyPoi, bool coordinateResult, string navigationAddress, int zoom)
    signal closeRequested
    signal historyTrackChosen(int row, string name)

    function openHistorySource(file: string) {
        const row = tracks && file.length ? tracks.existingRowForFile(file) : -1
        if (row >= 0)
            historyTrackChosen(row, tracks.name(row))
        else
            sourceHistoryNotice.open()
    }

    QQC.Dialog {
        id: sourceHistoryNotice
        objectName: "historySourceNotice"
        title: qsTr("Can't open this history entry")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Ok
        QQC.Label {
            objectName: "historySourceNoticeMessage"
            text: qsTr("This item can't be reopened from history yet. Check My Places, Downloads, or search filters.")
            wrapMode: Text.WordWrap
            width: Math.min(page.width - 80, Kirigami.Units.gridUnit * 22)
        }
    }

    Connections {
        target: page.history
        function onModelReset() {
            page.historyRevision++
            page.selectingHistory = false
            page.selectedHistoryRows = []
        }
        function onEnabledChanged() {
            page.historyRevision++
            page.updateHistorySourceFromSettings()
            page.selectingHistory = false
            page.selectedHistoryRows = []
        }
    }

Connections {
target: page.navigationHistory
        function onModelReset() {
            page.historyRevision++
            page.selectingHistory = false
            page.selectedHistoryRows = []
        }
        function onEnabledChanged() {
            page.historyRevision++
            page.updateHistorySourceFromSettings()
            page.selectingHistory = false
            page.selectedHistoryRows = []
        }
}

    Connections {
        target: page.tracks
        function onModelReset() { page.historyRevision++ }
        function onRowsInserted() { page.historyRevision++ }
        function onRowsRemoved() { page.historyRevision++ }
        function onDataChanged() { page.historyRevision++ }
    }

title: qsTr("Search offline maps")
    actions: Kirigami.Action {
        objectName: "closeSearchAction"
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    Loader {
        id: coordinateSearch
        active: page.profiles !== null
        sourceComponent: CoordinateSearchDialog {
            profiles: page.profiles
            search: page.search
            compactLayout: page.compactLayout
            onChosen: (location, zoom) => page.placeChosen(location, qsTr("Coordinates"), "", false, ({}), false, "", false, ({}), true, "", zoom)
        }
    }

    QQC.Dialog {
        id: filterEditor
        objectName: "customPoiFilterEditor"
        title: filterId.length ? qsTr("Edit POI filter") : qsTr("New POI filter")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        property string filterId: ""
        property var selection: ({})
        property var conditions: ({})
        property var catalog: []
        property string error: ""
        readonly property var shownCategories: catalog.filter(entry =>
            entry.title.toLocaleLowerCase().includes(categoryQuery.text.trim().toLocaleLowerCase()))

        function includesCategory(key: string): bool {
            return Object.prototype.hasOwnProperty.call(selection, key)
        }

        function edit(id: string) {
            filterId = id
            const filter = page.search.customFilter(id)
            selection = filter.categories ?? ({})
            conditions = filter.conditions ?? ({})
            catalog = page.search.filterableCategories()
            categoryQuery.text = ""
            filterTitle.text = filter.title ?? ""
            filterName.text = filter.name ?? ""
            error = ""
            open()
        }

        function selectTypes(key: string, value: var) {
            const next = Object.assign({}, selection)
            if (value !== null && !value.length)
                delete next[key]
            else
                next[key] = value
            selection = next
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: filterTitle
                objectName: "customPoiFilterTitle"
                Layout.fillWidth: true
                placeholderText: qsTr("Filter name")
                Accessible.name: placeholderText
            }
            QQC.TextField {
                id: filterName
                objectName: "customPoiNameConstraint"
                Layout.fillWidth: true
                placeholderText: qsTr("Filter by place name (optional)")
                Accessible.name: placeholderText
            }
            QQC.Label { text: qsTr("Categories and types") }
            QQC.TextField {
                id: categoryQuery
                objectName: "customPoiCategoryQuery"
                Layout.fillWidth: true
                placeholderText: qsTr("Find a category")
                Accessible.name: placeholderText
            }
            ListView {
                id: filterCategories
                objectName: "customPoiFilterCategories"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(Kirigami.Units.gridUnit * 3, Math.min(contentHeight, page.height * 0.29))
                clip: true
                model: filterEditor.shownCategories
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    readonly property var selected: filterEditor.selection[modelData.key]
                    width: filterCategories.width
                    objectName: "customPoiCategory-" + modelData.key
                    text: !filterEditor.includesCategory(modelData.key) ? modelData.title
                        : selected == null ? qsTr("%1 · All types").arg(modelData.title)
                        : qsTr("%1 · %2 types").arg(modelData.title).arg(selected.length)
                    onClicked: typePicker.edit(modelData)
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, implicitWidth)
                    visible: !filterCategories.count
                    text: qsTr("No matching categories")
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
            QQC.Button {
                objectName: "customPoiConditions"
                Layout.fillWidth: true
                enabled: Object.keys(filterEditor.selection).length > 0
                text: qsTr("Opening hours and attributes")
                onClicked: conditionPicker.edit()
            }
            Kirigami.InlineMessage {
                objectName: "customPoiFilterError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: filterEditor.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "saveCustomPoiFilter"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Save")
                onClicked: {
                    const id = page.search.saveCustomFilter(filterEditor.filterId, filterTitle.text,
                        filterName.text, filterEditor.selection, filterEditor.conditions)
                    if (!id.length) {
                        filterEditor.error = page.search.filterError
                        return
                    }
                    filterEditor.close()
                    page.search.query = ""
                    page.search.selectCategory(id)
                }
            }
        }
    }

    QQC.Dialog {
        id: conditionPicker
        objectName: "customPoiConditionDialog"
        title: qsTr("Opening hours and attributes")
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        property var groups: []
        property var selected: ({})
        onOpened: standardButton(QQC.Dialog.Ok).objectName = "confirmCustomPoiConditions"
        onAccepted: filterEditor.conditions = ({
            openNow: openNow.checked,
            openAlways: openAlways.checked,
            attributes: selected
        })

        function edit() {
            groups = page.search.filterableConditions(filterEditor.selection)
            const previous = filterEditor.conditions
            selected = previous.attributes ?? ({})
            openNow.checked = previous.openNow ?? false
            openAlways.checked = previous.openAlways ?? false
            open()
        }

        function choose(group: string, key: string, enabled: bool) {
            let values = Array.from(selected[group] ?? [])
            if (enabled)
                values.push(key)
            else
                values = values.filter(value => value !== key)
            const next = Object.assign({}, selected)
            next[group] = values
            selected = next
        }

        contentItem: ColumnLayout {
            QQC.CheckBox {
                id: openNow
                objectName: "customPoiOpenNow"
                text: qsTr("Open now")
            }
            QQC.CheckBox {
                id: openAlways
                objectName: "customPoiOpenAlways"
                text: qsTr("Open 24/7")
            }
            QQC.ComboBox {
                id: conditionGroup
                objectName: "customPoiConditionGroup"
                Layout.fillWidth: true
                visible: count > 0
                model: conditionPicker.groups
                textRole: "title"
                valueRole: "key"
                Accessible.name: qsTr("Attribute group")
            }
            ListView {
                id: conditionList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, page.height * 0.38)
                clip: true
                readonly property var group: conditionPicker.groups[conditionGroup.currentIndex]
                model: group?.values ?? []
                delegate: QQC.CheckDelegate {
                    required property var modelData
                    objectName: "customPoiCondition-" + modelData.key
                    width: conditionList.width
                    text: modelData.title
                    checked: (conditionPicker.selected[conditionList.group.key] ?? []).includes(modelData.key)
                    onToggled: conditionPicker.choose(conditionList.group.key, modelData.key, checked)
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Any selected value may match within a group. All selected groups must match.")
            }
        }
    }

    QQC.Dialog {
        id: typePicker
        objectName: "customPoiTypesDialog"
        readonly property var shownTypes: types.filter(entry =>
            entry.title.toLocaleLowerCase().includes(typeQuery.text.trim().toLocaleLowerCase()))
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        property string category: ""
        property var types: []
        property var selected: []
        onOpened: standardButton(QQC.Dialog.Ok).objectName = "confirmCustomPoiTypes"

        function edit(entry: var) {
            category = entry.key
            title = entry.title
            types = entry.types
            typeQuery.text = ""
            const saved = filterEditor.selection[category]
            selected = !filterEditor.includesCategory(category) ? []
                : saved == null ? types.map(type => type.key) : Array.from(saved)
            open()
        }

        onAccepted: filterEditor.selectTypes(category, selected.length === types.length ? null : selected)

        contentItem: ColumnLayout {
            QQC.CheckBox {
                objectName: "customPoiAllTypes"
                Layout.fillWidth: true
                text: qsTr("All types")
                tristate: true
                checkState: !typePicker.selected.length ? Qt.Unchecked
                    : typePicker.selected.length === typePicker.types.length ? Qt.Checked : Qt.PartiallyChecked
                nextCheckState: function() {
                    if (checkState === Qt.Checked) {
                        typePicker.selected = []
                        return Qt.Unchecked
                    }
                    typePicker.selected = typePicker.types.map(type => type.key)
                    return Qt.Checked
                }
            }
            QQC.TextField {
                id: typeQuery
                objectName: "customPoiTypeQuery"
                Layout.fillWidth: true
                placeholderText: qsTr("Find a type")
                Accessible.name: placeholderText
            }
            ListView {
                id: typeList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(Kirigami.Units.gridUnit * 3, Math.min(contentHeight, page.height * 0.39))
                clip: true
                model: typePicker.shownTypes
                delegate: QQC.CheckDelegate {
                    required property var modelData
                    objectName: "customPoiType-" + modelData.key
                    width: typeList.width
                    text: modelData.title
                    checked: typePicker.selected.includes(modelData.key)
                    onToggled: {
                        if (checked && !typePicker.selected.includes(modelData.key))
                            typePicker.selected = [...typePicker.selected, modelData.key]
                        else if (!checked)
                            typePicker.selected = typePicker.selected.filter(key => key !== modelData.key)
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, implicitWidth)
                    visible: !typeList.count
                    text: qsTr("No matching types")
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
        }
    }

    QQC.Dialog {
        id: removeFilter
        objectName: "removeCustomPoiFilterDialog"
        title: qsTr("Remove POI filter?")
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        property string filterId: ""
        onOpened: standardButton(QQC.Dialog.Yes).objectName = "confirmRemoveCustomPoiFilter"
        onAccepted: page.search.removeCustomFilter(filterId)
    }

    QQC.Dialog {
        id: historySettings
        objectName: "searchHistorySettingsDialog"
        title: qsTr("Search history")
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Close
        onOpened: standardButton(QQC.Dialog.Close).objectName = "closeSearchHistorySettings"

        ColumnLayout {
            QQC.Switch {
                objectName: "searchHistoryEnabled"
                text: qsTr("Record search history")
                checked: page.history?.enabled ?? false
                onToggled: page.history.enabled = checked
            }
            QQC.Button {
                objectName: "clearSearchHistory"
                enabled: (page.history?.count ?? 0) > 0 || page.search.recentCategories.length > 0
                text: qsTr("Clear history")
                icon.name: "edit-delete"
                onClicked: clearHistory.open()
            }
        }
    }

    QQC.Dialog {
        id: clearHistory
        objectName: "clearSearchHistoryDialog"
        title: qsTr("Clear search history?")
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        onOpened: {
            standardButton(QQC.Dialog.Yes).objectName = "confirmClearSearchHistory"
            standardButton(QQC.Dialog.Cancel).objectName = "cancelClearSearchHistory"
        }
        onAccepted: {
            if (page.search.clearSearchHistory(page.history)) {
                historySettings.close()
            }
        }
        QQC.Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("This removes all places and POI filters from your search history.")
        }
    }

    header: ColumnLayout {
        QQC.TextField {
            objectName: "searchHistoryFilter"
            visible: page.showingHistory
            Layout.fillWidth: true
            placeholderText: qsTr("Search history")
            text: page.historyFilter
            onTextEdited: page.historyFilter = text
        }
        RowLayout {
            Layout.fillWidth: true

            QQC.TextField {
                id: query
                objectName: "placeQuery"

                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                placeholderText: {
                    if (page.search.favoriteScope.length)
                        return qsTr("Search in %1").arg(page.search.favoriteScope)
                    if (page.search.category.length)
                        return qsTr("Filter by name")
                    if (page.search.addressScope.length)
                        return qsTr("Search in %1").arg(page.search.addressScope)
                    if (page.search.addressMode === MapSearch.City)
                        return qsTr("Enter a city or town")
                    if (page.search.addressMode === MapSearch.Postcode)
                        return qsTr("Enter a postcode")
                    return qsTr("Find a place or enter coordinates")
                }
                Accessible.name: placeholderText
                text: page.search.query
                onTextEdited: page.search.query = text
                onAccepted: focus = false
                Keys.onDownPressed: event => {
                    if (list.count > 0) {
                        list.currentIndex = 0
                        list.currentItem?.forceActiveFocus(Qt.TabFocusReason)
                        event.accepted = true
                    } else if (list.footerItem?.searchMoreButton.visible && list.footerItem.searchMoreButton.enabled) {
                        list.footerItem.searchMoreButton.forceActiveFocus(Qt.TabFocusReason)
                        event.accepted = true
                    } else {
                        event.accepted = false
                    }
                }
            }

            QQC.BusyIndicator {
                Layout.preferredHeight: query.height
                Layout.preferredWidth: query.height
                Layout.rightMargin: Kirigami.Units.smallSpacing
                running: page.search.busy
                visible: running
                Accessible.name: qsTr("Searching")
            }

            QQC.ToolButton {
                objectName: "clearPlaceQuery"
                visible: page.compactLayout && page.search.query.length > 0
                Layout.minimumWidth: Kirigami.Units.gridUnit * 2
                Layout.minimumHeight: query.height
                text: qsTr("Clear search query")
                Accessible.name: text
                display: QQC.AbstractButton.IconOnly
                icon.source: Qt.resolvedUrl(Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                            ? "drawer-close-dark.svg" : "drawer-close-light.svg")
                icon.color: Kirigami.Theme.textColor
                onClicked: {
                    query.forceActiveFocus()
                    page.search.query = ""
                }
            }

            QQC.Button {
                objectName: "advancedCoordinateSearch"
                visible: coordinateSearch.active && tabs.currentIndex === 0 && !page.search.favoriteScope.length
                text: qsTr("Coordinates")
                Layout.rightMargin: Kirigami.Units.smallSpacing
                onClicked: {
                    coordinateSearch.item.initialLatitude = page.incompleteLatitude
                    coordinateSearch.item.open()
                }
            }
        }

        QQC.Button {
            objectName: "completeCoordinateSearch"
            Layout.fillWidth: true
            visible: coordinateSearch.active && page.incompleteLatitude.length > 0
            text: qsTr("Complete coordinates: %1").arg(page.incompleteLatitude)
            onClicked: {
                coordinateSearch.item.initialLatitude = page.incompleteLatitude
                coordinateSearch.item.open()
            }
        }

        QQC.TabBar {
            id: tabs
            objectName: "searchTabs"
            visible: !page.compactLayout || !page.search.query.trim().length

            Component.onCompleted: {
                if (page.search.category.length)
                    currentIndex = 1
                else if (page.search.addressMode !== MapSearch.Everywhere)
                    currentIndex = 3
                else if (page.history && !page.search.query.trim().length)
                    currentIndex = 2
            }
            Layout.fillWidth: true
            QQC.TabButton {
                objectName: "searchEverywhere"
                text: qsTr("Search")
                onClicked: page.search.browseAddresses(MapSearch.Everywhere)
            }
            QQC.TabButton {
                objectName: "searchCategories"
                text: qsTr("Categories")
                onClicked: {
                    query.focus = false
                    if (page.search.addressMode !== MapSearch.Everywhere || page.search.favoriteScope.length) {
                        page.search.query = ""
                        page.search.browseAddresses(MapSearch.Everywhere)
                    }
                }
            }
            QQC.TabButton {
                objectName: "searchHistoryTab"
                visible: page.history !== null
                text: qsTr("History")
                onClicked: {
                    query.focus = false
                    page.search.query = ""
                    page.search.browseAddresses(MapSearch.Everywhere)
                }
            }
            QQC.TabButton {
                objectName: "searchAddress"
                text: qsTr("Address")
                onClicked: page.search.browseAddresses(MapSearch.Address)
            }
        }

        QQC.Button {
            id: searchAround
            objectName: "searchAround"
            Layout.alignment: Qt.AlignLeading
            visible: !page.showingHistory && !page.search.favoriteScope.length
                && page.deviceDistanceFromMapCenter >= 70000
            text: page.search.searchUsesMapCenter ? qsTr("Map center") : qsTr("My location")
            icon.name: "arrow-down"
            Accessible.name: qsTr("Search around: %1").arg(text)
            onClicked: searchAroundMenu.open()

            QQC.Menu {
                id: searchAroundMenu
                objectName: "searchAroundMenu"
                y: searchAround.height
                QQC.MenuItem {
                    objectName: "searchAroundMapCenter"
                    text: qsTr("Map center")
                    checkable: true
                    autoExclusive: true
                    checked: page.search.searchUsesMapCenter
                    onTriggered: page.search.searchAround(page, page.historyMapCenter, true)
                }
                QQC.MenuItem {
                    objectName: "searchAroundMyLocation"
                    text: qsTr("My location")
                    checkable: true
                    autoExclusive: true
                    checked: !page.search.searchUsesMapCenter
                    enabled: page.deviceCoordinate?.isValid ?? false
                    onTriggered: page.search.searchAround(page,
                        Qt.point(page.deviceCoordinate.longitude, page.deviceCoordinate.latitude), false)
                }
            }
        }

        QQC.Button {
            objectName: "backFavoriteScope"
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.search.favoriteScope.length > 0
            icon.name: "go-previous"
            text: page.search.favoriteScope
            onClicked: page.search.leaveFavoriteGroup()
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.search.addressMode !== MapSearch.Everywhere
            columns: page.compactLayout ? 1 : 2

            QQC.Button {
                objectName: "backAddressScope"
                Layout.row: 0
                Layout.column: 0
                Layout.columnSpan: page.compactLayout ? 1 : 2
                Layout.fillWidth: true
                visible: page.search.addressScope.length > 0 || page.search.addressMode !== MapSearch.Address
                icon.name: "go-previous"
                text: page.search.addressScope.length ? page.search.addressScope : qsTr("Back to addresses")
                onClicked: page.search.leaveAddress()
            }
            QQC.Button {
                objectName: "searchByCity"
                Layout.row: 0
                Layout.column: 0
                Layout.fillWidth: true
                visible: !page.search.addressScope.length && page.search.addressMode === MapSearch.Address
                    && (!page.compactLayout || !page.search.query.trim().length)
                text: qsTr("City or town")
                onClicked: {
                    page.search.browseAddresses(MapSearch.City)
                    query.forceActiveFocus()
                }
            }
            QQC.Button {
                objectName: "searchByPostcode"
                Layout.row: page.compactLayout ? 1 : 0
                Layout.column: page.compactLayout ? 0 : 1
                Layout.fillWidth: true
                visible: !page.search.addressScope.length && page.search.addressMode === MapSearch.Address
                    && (!page.compactLayout || !page.search.query.trim().length)
                text: qsTr("Postcode")
                onClicked: {
                    page.search.browseAddresses(MapSearch.Postcode)
                    query.forceActiveFocus()
                }
            }
            QQC.Button {
                objectName: "addressCoordinateSearch"
                Layout.row: 2
                Layout.column: 0
                Layout.fillWidth: true
                visible: page.compactLayout && coordinateSearch.active
                    && page.search.addressMode === MapSearch.Address
                    && !page.search.addressScope.length && !page.search.query.trim().length
                text: qsTr("Coordinates")
                onClicked: coordinateSearch.item.open()
            }
        }

        QQC.Button {
            objectName: "searchLastCity"
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.search.addressMode === MapSearch.Address && !page.search.addressScope.length
                && !page.search.query.trim().length && page.search.lastCityName.length > 0
            text: qsTr("Select streets in %1").arg(page.search.lastCityName)
            onClicked: {
                page.search.enterLastCity()
                query.forceActiveFocus()
            }
        }

        QQC.Button {
            objectName: "clearPoiCategory"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            visible: page.search.category.length > 0
            text: {
                const title = page.search.categoryTitle(page.search.category)
                return title.length ? qsTr("%1  ×").arg(title) : ""
            }
            Accessible.name: qsTr("Clear category filter")
            onClicked: {
                page.search.query = ""
                page.search.category = ""
            }
        }

        QQC.Button {
            objectName: "newCustomPoiFilter"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            visible: page.choosingCategory
            text: qsTr("New POI filter")
            icon.name: "list-add"
            onClicked: filterEditor.edit("")
        }

        QQC.Label {
            Layout.leftMargin: Kirigami.Units.smallSpacing
            visible: page.choosingCategory && page.search.recentCategories.length > 0
            text: qsTr("Recent")
        }

        Flickable {
            Layout.fillWidth: true
            Layout.preferredHeight: recentRow.implicitHeight
            visible: page.choosingCategory && page.search.recentCategories.length > 0
            contentWidth: recentRow.implicitWidth
            contentHeight: height
            clip: true
            Row {
                id: recentRow
                spacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: page.search.recentCategories
                    Row {
                        required property var modelData
                        QQC.Button {
                            objectName: "recentPoiCategory-" + parent.modelData.key
                            text: parent.modelData.title
                            onClicked: page.search.selectCategory(parent.modelData.key)
                        }
                        QQC.ToolButton {
                            objectName: "removeRecentPoiCategory-" + parent.modelData.key
                            icon.name: "list-remove"
                            Accessible.name: qsTr("Remove %1 from recent filters").arg(parent.modelData.title)
                            onClicked: page.search.removeRecentCategory(parent.modelData.key)
                        }
                    }
                }
            }
        }

        RowLayout {
            visible: page.showingHistory && page.combinedHistory.length > 0
            QQC.Button {
                objectName: "selectSearchHistory"
                text: page.selectingHistory ? qsTr("Cancel") : qsTr("Select")
                onClicked: {
                    page.selectingHistory = !page.selectingHistory
                    page.selectedHistoryRows = []
                }
            }
            QQC.Button {
                objectName: "selectAllSearchHistory"
                visible: page.selectingHistory
                text: qsTr("Select all")
                onClicked: page.selectedHistoryRows = Array.from({length: page.combinedHistory.length}, (_, i) => i)
            }
            QQC.Button {
                objectName: "deleteSelectedSearchHistory"
                visible: page.selectingHistory
                enabled: page.selectedHistoryRows.length > 0
                text: qsTr("Delete selected")
                onClicked: deleteSelectedHistory.open()
            }
        }
        QQC.ComboBox {
            objectName: "searchHistorySourceFilter"
            visible: page.showingHistory && page.history && page.navigationHistory
            enabled: (page.history?.enabled ?? false) && (page.navigationHistory?.enabled ?? false)
            model: [qsTr("All history"), qsTr("Search"), qsTr("Navigation")]
            delegate: QQC.ItemDelegate {
                required property int index
                required property var modelData
                objectName: "searchHistorySourceChoice-" + index
                width: ListView.view.width
                text: modelData
                highlighted: parent && index === page.historySourceFilter
            }
            currentIndex: enabled ? page.historySourceFilter
                                  : (page.navigationHistory?.enabled ? 2 : page.history?.enabled ? 1 : 0)
            onActivated: index => page.historySourceFilter = index
            Accessible.name: qsTr("History source")
        }
        QQC.ComboBox {
            objectName: "searchHistorySort"
            visible: page.showingHistory
            model: [qsTr("Recent"), qsTr("My location"), qsTr("Map center")]
            delegate: QQC.ItemDelegate {
                required property int index
                required property var modelData
                objectName: "searchHistorySortChoice-" + index
                width: ListView.view.width
                text: modelData
            }
            currentIndex: page.historySortMode
            onActivated: index => page.historySortMode = index
            Accessible.name: qsTr("Sort history")
        }
        Flow {
            objectName: "searchHistoryCategory"
            visible: page.showingHistory && page.historyCategories.length > 0
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: page.historyCategories
                delegate: QQC.Button {
                    required property int index
                    required property string modelData
                    objectName: "searchHistoryCategoryChoice-" + index
                    text: modelData
                    checkable: true
                    checked: page.historySelectedCategories.includes(modelData)
                    onClicked: {
                        const selected = page.historySelectedCategories
                        page.historySelectedCategories = checked
                            ? selected.concat([modelData]) : selected.filter(name => name !== modelData)
                    }
                }
            }
        }
        QQC.Button {
            objectName: "openSearchHistorySettings"
            Layout.alignment: Qt.AlignRight
            Layout.margins: Kirigami.Units.smallSpacing
            visible: page.showingHistory
            text: qsTr("History settings")
            icon.name: "settings-configure"
            onClicked: historySettings.open()
        }

        Kirigami.InlineMessage {
            objectName: "searchFilterError"
            Layout.fillWidth: true
            visible: (page.choosingCategory || page.showingHistory) && !filterEditor.visible && text.length > 0
            type: Kirigami.MessageType.Error
            text: page.search.filterError
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        Kirigami.InlineMessage {
            objectName: "searchHistoryError"
            Layout.fillWidth: true
            visible: page.showingHistory && text.length > 0
            type: Kirigami.MessageType.Error
            text: [page.history?.error, page.navigationHistory?.error].filter(error => error?.length).join("\n")
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    QQC.Dialog {
        id: deleteSelectedHistory
        title: qsTr("Delete selected history?")
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        onAccepted: page.removeHistoryRows(page.selectedHistoryRows)
        QQC.Label { text: qsTr("Remove the selected places from history?") }
    }

    ListView {
        id: list
        objectName: "searchResults"

        model: page.choosingCategory ? categoryRows : placeRows
        section.property: page.showingHistory && page.historySortMode === 0 ? "historySection" : ""
        section.delegate: QQC.Label {
            required property string section
            width: list.width
            text: section
            padding: Kirigami.Units.smallSpacing
            font.bold: true
        }
        reuseItems: true
        keyNavigationEnabled: false

        Keys.onPressed: event => {
            if (event.modifiers !== Qt.NoModifier || !currentItem?.activeFocus)
                return
            if (event.key === Qt.Key_Up && currentIndex === 0) {
                query.forceActiveFocus(Qt.BacktabFocusReason)
                event.accepted = true
            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                const next = currentIndex + (event.key === Qt.Key_Up ? -1 : 1)
                if (next >= 0 && next < count) {
                    currentIndex = next
                    currentItem?.forceActiveFocus(Qt.TabFocusReason)
                } else if (event.key === Qt.Key_Down && footerItem?.searchMoreButton.visible
                           && footerItem.searchMoreButton.enabled) {
                    positionViewAtEnd()
                    footerItem.searchMoreButton.forceActiveFocus(Qt.TabFocusReason)
                }
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                currentItem.clicked()
                event.accepted = true
            }
        }

        header: Column {
            width: list.width
            visible: page.matchingHistory.length > 0
            QQC.Label {
                text: qsTr("Recent")
                Accessible.role: Accessible.Heading
                leftPadding: Kirigami.Units.smallSpacing
            }
            Repeater {
                model: page.matchingHistory
                QQC.ItemDelegate {
                    required property var modelData
                    objectName: "matchingSearchHistoryEntry"
                    width: list.width
                    text: modelData.title
                    Accessible.description: modelData.detail
                    onClicked: {
                        if (modelData.requiresSource)
                            page.openHistorySource(modelData.trackFile ?? "")
                        else {
                            const entry = modelData
                            page.accessHistoryEntry(entry.historyNavigation, entry.historyEntryToken)
                            page.placeChosen(entry.location, entry.title,
                                             entry.detail, false, entry.historyPoiDetails ?? ({}), true, "", false, ({}), false,
                                             entry.historyPointType === "address" ? (entry.historyAddressName ?? "") : "", 0)
                        }
                    }
                }
            }
        }

        footer: Column {
            property alias searchMoreButton: morePlaces
            width: list.width
            visible: page.search.canSearchMore && !page.choosingCategory && !page.showingHistory
            QQC.Label {
                id: searchMoreEmptyMessage
                objectName: "searchMoreEmptyMessage"
                width: parent.width
                visible: list.count === 0 && page.matchingHistory.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                padding: Kirigami.Units.largeSpacing
                text: qsTr("No places found nearby. Search further or try a different name.")
            }
            QQC.Button {
                id: morePlaces
                objectName: "searchMorePlaces"
                width: parent.width
                text: qsTr("Search further")
                Accessible.description: searchMoreEmptyMessage.visible ? searchMoreEmptyMessage.text : ""
                Keys.onUpPressed: event => {
                    if (list.count > 0) {
                        list.currentIndex = list.count - 1
                        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
                        list.currentItem?.forceActiveFocus(Qt.BacktabFocusReason)
                    } else {
                        query.forceActiveFocus(Qt.BacktabFocusReason)
                    }
                    event.accepted = true
                }
                onClicked: page.search.searchMore()
            }
        }

        Kirigami.PlaceholderMessage {
            objectName: "searchPlaceholder"
            anchors.centerIn: parent
            width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, implicitWidth)
            visible: list.count === 0 && page.matchingHistory.length === 0 && !page.search.busy
                && !(page.search.canSearchMore && !page.choosingCategory && !page.showingHistory)
            icon.name: page.showingHistory ? "document-open-recent" : "edit-find"
            text: page.showingHistory
                ? (page.anyHistoryEnabled ? qsTr("No history") : qsTr("History is disabled"))
                : page.search.category.length ? qsTr("No places in this category nearby")
                : page.search.addressScope.length ? qsTr("No matching addresses")
                : page.search.addressMode === MapSearch.Postcode && !page.search.query.trim().length
                    ? qsTr("Enter a postcode")
                : page.search.addressMode !== MapSearch.Everywhere && !page.search.query.trim().length
                    ? qsTr("No nearby cities or towns")
                : page.search.query.trim().length < 2 ? qsTr("Search by name or coordinates") : qsTr("No matching places")
            explanation: page.showingHistory
                ? (page.anyHistoryEnabled ? qsTr("Places you open from search or navigation will appear here.")
                                        : qsTr("Turn on recording in History settings to see past places."))
                : page.search.category.length ? qsTr("Move the map closer to where you want to search.")
                : page.search.addressMode === MapSearch.Postcode && !page.search.query.trim().length ? ""
                : page.search.query.trim().length < 2 && page.search.addressMode === MapSearch.Everywhere
                    ? qsTr("Enter a name or a latitude and longitude.")
                                                     : qsTr("Try a different name or open another region.")
        }
    }

    ListModel { id: combinedHistoryModel }

    function refreshCombinedHistory() {
        combinedHistoryModel.clear()
        for (const entry of combinedHistory)
            combinedHistoryModel.append(entry)
    }

    DelegateModel {
        id: placeRows
        model: page.showingHistory ? combinedHistoryModel : page.search
        delegate: resultDelegate
    }

    DelegateModel {
        id: categoryRows
        model: page.search.categories
        delegate: categoryDelegate
    }

    Component {
        id: resultDelegate

        QQC.ItemDelegate {
            id: row
            objectName: page.showingHistory ? "searchHistoryEntry" : "searchResult"

            required property int index
            required property string placeTitle
            required property string placeDetail
            required property point placeLocation
            required property bool canEnterAddress
            readonly property bool canEnterGroup: !page.showingHistory && (model.favoriteGroupResult ?? false)
            readonly property bool canEnterCategory: !page.showingHistory && (model.categorySuggestion ?? false)
            required property var model
            readonly property string historyAlternateName: page.showingHistory ? (model.historyAlternateName ?? "") : ""
            readonly property string detailText: [placeDetail, historyAlternateName].filter(s => s.length).join(" • ")
            readonly property string resultDistance: {
                if (canEnterGroup || canEnterCategory || (model.historyRequiresSource ?? false))
                    return ""
                const origin = !page.showingHistory && page.search.resultUsesMapCenter
                    ? QtPositioning.coordinate(page.search.resultOrigin.y, page.search.resultOrigin.x)
                    : page.deviceCoordinate
                const destination = QtPositioning.coordinate(placeLocation.y, placeLocation.x)
                if (!origin || !origin.isValid || !destination.isValid)
                    return ""
                const meters = origin.distanceTo(destination)
                return Number.isFinite(meters)
                    ? UnitFormatter.distance(meters, page.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
                    : ""
            }

            width: ListView.view.width
            text: placeTitle
            Accessible.role: Accessible.Button
            Accessible.name: placeTitle
            Accessible.description: [placeDetail, historyAlternateName, resultDistance].filter(s => s.length).join(", ")
            Accessible.onPressAction: row.clicked()
            onClicked: {
                if (page.showingHistory && page.selectingHistory) {
                    const rows = page.selectedHistoryRows.slice()
                    const position = rows.indexOf(index)
                    if (position < 0) rows.push(index)
                    else rows.splice(position, 1)
                    page.selectedHistoryRows = rows
                } else if (page.showingHistory && (model.historyRequiresSource ?? false)) {
                    page.openHistorySource(model.historyTrackFile ?? "")
                } else if (canEnterCategory) {
                    query.focus = false
                    page.search.enterCategorySuggestion(index)
                } else if (canEnterGroup) {
                    query.focus = false
                    page.search.enterFavoriteGroup(index)
                } else if (canEnterAddress) {
                    query.focus = false
                    page.search.enterAddress(index)
                } else {
                    if (page.showingHistory) {
                        const location = placeLocation
                        const title = placeTitle
                        const detail = placeDetail
                        const poiDetails = model.historyPoiDetails ?? ({})
                        page.accessHistoryEntry(model.historyNavigation, model.historyEntryToken)
                        page.placeChosen(location, title, detail, false, poiDetails, true, "", false, ({}), false,
                                         model.historyPointType === "address" ? (model.historyAddressName ?? "") : "", 0)
                    } else {
                        page.placeChosen(placeLocation, placeTitle, placeDetail,
                                         page.search.hasWikipedia(index), page.search.osmPoi(index), false,
                                         page.search.resultAddress(index), page.search.resultFavorite(index),
                                         page.search.historyPoiMetadata(index), model.coordinateResult, model.navigationAddress ?? "", page.search.resultPreferredZoom(index))
                    }
                }
            }

            contentItem: RowLayout {
                QQC.CheckBox {
                    objectName: "selectSearchHistoryEntry"
                    visible: page.showingHistory && page.selectingHistory
                    checked: page.selectedHistoryRows.indexOf(row.index) >= 0
                    onClicked: row.clicked()
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    QQC.Label {
                        Layout.fillWidth: true
                        text: row.placeTitle
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        objectName: "searchResultDetail"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: row.detailText
                        elide: Text.ElideRight
                        color: row.historyAlternateName.length > 0
                               ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
                    }
                }
                QQC.Label {
                    objectName: "searchResultDistance"
                    visible: row.resultDistance.length > 0
                    text: row.resultDistance
                    color: Kirigami.Theme.textColor
                }
                QQC.ToolButton {
                    objectName: "removeSearchHistoryEntry"
                    visible: page.showingHistory && !page.selectingHistory
                    icon.name: "edit-delete"
                    text: qsTr("Remove")
                    Accessible.name: qsTr("Remove %1 from history").arg(row.placeTitle)
                    display: QQC.AbstractButton.TextBesideIcon
                    onClicked: page.removeHistoryRows([row.index])
                }
                Kirigami.Icon {
                    visible: row.canEnterAddress || row.canEnterGroup || row.canEnterCategory
                    source: "go-next"
                    implicitWidth: Kirigami.Units.iconSizes.small
                    implicitHeight: implicitWidth
                }
            }
        }
    }

    Component {
        id: categoryDelegate

        QQC.ItemDelegate {
            id: categoryRow
            required property var modelData
            objectName: "searchCategory-" + modelData.key
            width: ListView.view.width
            text: modelData.title
            onClicked: page.search.selectCategory(modelData.key)
            contentItem: RowLayout {
                QQC.Label {
                    Layout.fillWidth: true
                    text: categoryRow.text
                    elide: Text.ElideRight
                }
                QQC.ToolButton {
                    objectName: "editCustomPoiFilter-" + categoryRow.modelData.key
                    visible: categoryRow.modelData.custom ?? false
                    text: qsTr("Edit %1").arg(categoryRow.text)
                    display: QQC.AbstractButton.IconOnly
                    icon.name: "document-edit"
                    onClicked: filterEditor.edit(categoryRow.modelData.key)
                }
                QQC.ToolButton {
                    objectName: "removeCustomPoiFilter-" + categoryRow.modelData.key
                    visible: categoryRow.modelData.custom ?? false
                    text: qsTr("Remove %1").arg(categoryRow.text)
                    display: QQC.AbstractButton.IconOnly
                    icon.name: "edit-delete"
                    onClicked: {
                        removeFilter.filterId = categoryRow.modelData.key
                        removeFilter.open()
                    }
                }
            }
        }
    }

}
