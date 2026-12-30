pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtPositioning
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "searchPage"

    required property MapSearch search
    required property bool compactLayout
    property bool focusQueryOnOpen: false
    property var nearbyOrigin: null
    property ApplicationProfiles profiles
    property SearchHistory history
    property SearchHistory navigationHistory
    // Choosing an ordinary route point does not access Search history in OsmAnd.
    property bool selectingRoutePoint: false
    property MapLocation historyLocation
    property point historyMapCenter
    property Tracks tracks
    property var offlineMapsAction: null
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
    SearchHistoryState {
        id: historyState
        search: page.search
        history: page.history
        navigationHistory: page.navigationHistory
        tracks: page.tracks
        showingHistory: page.showingHistory
        selectingRoutePoint: page.selectingRoutePoint
        deviceCoordinate: page.deviceCoordinate
        mapCoordinate: page.mapCoordinate
    }
    readonly property var matchingHistory: {
        const revision = historyState.revision
        return history && tabs.currentIndex !== 1 && search.addressMode === MapSearch.Everywhere
            && !search.favoriteScope.length && search.query.trim().length
            ? history.matchingWithNavigation(search.query, navigationHistory, !search.category.length) : []
    }

    Component.onCompleted: {
        if (nearbyOrigin !== null)
            tabs.currentIndex = 1
        const useMapCenter = !deviceCoordinate?.isValid
            || (!historyLocation.following && !(deviceDistanceFromMapCenter < 50))
        search.beginOriginSession(page, nearbyOrigin !== null ? nearbyOrigin
            : useMapCenter ? historyMapCenter
            : Qt.point(deviceCoordinate.longitude, deviceCoordinate.latitude), nearbyOrigin !== null || useMapCenter)
        if (focusQueryOnOpen)
            Qt.callLater(() => query.forceActiveFocus(Qt.ShortcutFocusReason))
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

title: qsTr("Search offline maps")
    actions: Kirigami.Action {
        objectName: "closeSearchAction"
        text: page.selectingRoutePoint ? qsTr("Back to route stops") : qsTr("Back to map")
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

    CustomPoiFilterWorkflow {
        id: poiFilterWorkflow
        search: page.search
        availableWidth: page.width
        availableHeight: page.height
        onCategoryChosen: filterId => {
            page.search.query = ""
            page.search.selectCategory(filterId)
        }
    }

    SearchHistorySettingsWorkflow {
        id: historySettingsWorkflow
        history: page.history
        search: page.search
        dialogWidth: poiFilterWorkflow.filterEditor.width
    }

    component SearchTab: QQC.TabButton {
        leftPadding: Kirigami.Units.smallSpacing
        rightPadding: Kirigami.Units.smallSpacing
        width: visible ? implicitWidth + tabs.extraWidth : 0
    }

    header: ColumnLayout {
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
                    event.accepted = results.focusFirstResult()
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
                id: clearQuery
                objectName: "clearPlaceQuery"
                visible: page.compactLayout && page.search.query.length > 0
                onVisibleChanged: {
                    if (!visible && activeFocus && tabs.visible)
                        tabs.currentItem?.forceActiveFocus(Qt.TabFocusReason)
                }
                Layout.minimumWidth: Kirigami.Units.gridUnit * 2
                Layout.minimumHeight: query.height
                text: qsTr("Clear search query")
                Accessible.name: text
                display: QQC.AbstractButton.IconOnly
                icon.source: Qt.resolvedUrl(LayoutMirroring.enabled ? "clear-text-rtl.svg" : "clear-text.svg")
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
            onVisibleChanged: {
                if (!visible && contentChildren.some(tab => tab.activeFocus))
                    clearQuery.forceActiveFocus(Qt.TabFocusReason)
            }
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            spacing: 0
            clip: true

            // Share spare space after fitting each label. Longer translations
            // can still scroll horizontally using the TabBar's own list.
            readonly property real extraWidth: {
                let remaining = availableWidth
                let visibleCount = 0
                for (const tab of contentChildren) {
                    if (tab.visible) {
                        remaining -= tab.implicitWidth
                        ++visibleCount
                    }
                }
                return visibleCount ? Math.max(0, remaining / visibleCount) : 0
            }

            Component.onCompleted: {
                if (page.search.category.length)
                    currentIndex = 1
                else if (page.search.addressMode !== MapSearch.Everywhere)
                    currentIndex = 3
                else if (page.history && !page.search.query.trim().length)
                    currentIndex = 2
            }
            SearchTab {
                objectName: "searchEverywhere"
                text: qsTr("Search")
                onClicked: page.search.browseAddresses(MapSearch.Everywhere)
            }
            SearchTab {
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
            SearchTab {
                objectName: "searchHistoryTab"
                visible: page.history !== null
                text: qsTr("History")
                onClicked: {
                    tabs.currentIndex = 2
                    query.focus = false
                    page.search.query = ""
                    page.search.browseAddresses(MapSearch.Everywhere)
                }
            }
            SearchTab {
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

        QQC.Button {
            objectName: "backAddressScope"
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.search.addressMode !== MapSearch.Everywhere
                && (page.search.addressScope.length > 0 || page.search.addressMode !== MapSearch.Address)
            icon.name: "go-previous"
            text: page.search.addressScope.length ? page.search.addressScope : qsTr("Back to addresses")
            onClicked: page.search.leaveAddress()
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
            onClicked: poiFilterWorkflow.edit("")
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

        Kirigami.InlineMessage {
            objectName: "searchFilterError"
            Layout.fillWidth: true
            visible: (page.choosingCategory || page.showingHistory) && !poiFilterWorkflow.filterEditor.visible && text.length > 0
            type: Kirigami.MessageType.Error
            text: page.search.filterError
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    // Address choices scroll with settlements on short screens.
    readonly property Component addressControls: ColumnLayout {
        width: results.width
        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.search.addressMode !== MapSearch.Everywhere
            columns: page.compactLayout ? 1 : 2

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

    }

    // History filters can wrap across several rows. Scroll them together with the entries.
    readonly property Component historyControls: ColumnLayout {
        width: results.width

        ClearableSearchField {
            id: historyFilter
            objectName: "searchHistoryFilter"
            Layout.fillWidth: true
            // Leave the overlay scrollbar's touch target clear of the action.
            Layout.rightMargin: Kirigami.Units.gridUnit * 2
            placeholderText: qsTr("Search history")
            text: historyState.filter
            onTextEdited: historyState.filter = text
            onClearedByAction: historyState.filter = ""
            // The header shares ListView's focus scope with its current delegate.
            // Explicitly clear the current row while editing so model refreshes
            // cannot move focus from the filter to an automatically selected row.
            onActiveFocusChanged: {
                if (activeFocus)
                    results.currentIndex = -1
            }

            // Mobile cursor handles are not clipped with the scrolling history header.
            Connections {
                target: results
                enabled: historyFilter.activeFocus
                function onContentYChanged() {
                    const top = historyFilter.mapToItem(results, 0, 0).y
                    if (top + historyFilter.height <= 0 || top >= results.height)
                        historyFilter.focus = false
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            visible: historyState.combined.length > 0
            QQC.Button {
                objectName: "selectSearchHistory"
                text: historyState.selecting ? qsTr("Cancel") : qsTr("Select")
                onClicked: {
                    historyState.selecting = !historyState.selecting
                    historyState.selectedRows = []
                }
            }
            QQC.Button {
                objectName: "selectAllSearchHistory"
                visible: historyState.selecting
                text: qsTr("Select all")
                onClicked: historyState.selectedRows = Array.from({length: historyState.combined.length}, (_, i) => i)
            }
            QQC.Button {
                objectName: "deleteSelectedSearchHistory"
                visible: historyState.selecting
                enabled: historyState.selectedRows.length > 0
                text: qsTr("Delete selected")
                onClicked: deleteSelectedHistory.open()
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            spacing: Kirigami.Units.smallSpacing

            QQC.ComboBox {
                objectName: "searchHistorySourceFilter"
                // Refreshing the history model must not move focus into a row
                // while this control is being used.
                onActiveFocusChanged: if (activeFocus) results.currentIndex = -1
                visible: page.history && page.navigationHistory
                enabled: (page.history?.enabled ?? false) && (page.navigationHistory?.enabled ?? false)
                model: [qsTr("All history"), qsTr("Search"), qsTr("Navigation")]
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property var modelData
                    objectName: "searchHistorySourceChoice-" + index
                    width: ListView.view.width
                    text: modelData
                    highlighted: parent && index === historyState.sourceFilter
                }
                currentIndex: enabled ? historyState.sourceFilter
                                      : (page.navigationHistory?.enabled ? 2 : page.history?.enabled ? 1 : 0)
                onActivated: index => historyState.sourceFilter = index
                Accessible.name: qsTr("History source")
            }
            QQC.ComboBox {
                objectName: "searchHistorySort"
                onActiveFocusChanged: if (activeFocus) results.currentIndex = -1
                model: [qsTr("Recent"), qsTr("My location"), qsTr("Map center")]
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property var modelData
                    objectName: "searchHistorySortChoice-" + index
                    width: ListView.view.width
                    text: modelData
                }
                currentIndex: historyState.sortMode
                onActivated: index => historyState.sortMode = index
                Accessible.name: qsTr("Sort history")
            }
            QQC.Button {
                objectName: "openSearchHistorySettings"
                text: qsTr("History settings")
                icon.name: "settings-configure"
                onClicked: historySettingsWorkflow.open()
            }
        }
        QQC.Label {
            objectName: "searchHistoryLocationSortFallback"
            visible: historyState.locationSortUnavailable
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Location unavailable. Showing recent history.")
        }
        Flow {
            objectName: "searchHistoryCategory"
            visible: historyState.categories.length > 0
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: historyState.categories
                delegate: QQC.Button {
                    required property int index
                    required property string modelData
                    objectName: "searchHistoryCategoryChoice-" + index
                    text: modelData
                    checkable: true
                    checked: historyState.selectedCategories.includes(modelData)
                    onClicked: {
                        const selected = historyState.selectedCategories
                        historyState.selectedCategories = checked
                            ? selected.concat([modelData]) : selected.filter(name => name !== modelData)
                    }
                }
            }
        }
        Kirigami.InlineMessage {
            objectName: "searchHistoryError"
            Layout.fillWidth: true
            visible: text.length > 0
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
        onAccepted: historyState.removeRows(historyState.selectedRows)
        QQC.Label { text: qsTr("Remove the selected places from history?") }
    }

    SearchResultsView {
        offlineMapsAction: page.offlineMapsAction
        onCategorySuggestionChosen: {
            if (tabs.currentIndex === 2)
                tabs.currentIndex = 1
        }
        id: results
        search: page.search
        historyHeader: page.historyControls
        addressHeader: page.addressControls
        historyState: historyState
        profiles: page.profiles
        deviceCoordinate: page.deviceCoordinate
        matchingHistory: page.matchingHistory
        choosingCategory: page.choosingCategory
        showingHistory: page.showingHistory
        queryField: query
        onPlaceChosen: (location, title, detail, wikipedia, osmPoi, historical, address, favorite, historyPoi, coordinateResult, navigationAddress, zoom) =>
            page.placeChosen(location, title, detail, wikipedia, osmPoi, historical, address, favorite, historyPoi, coordinateResult, navigationAddress, zoom)
        onHistorySourceRequested: file => page.openHistorySource(file)
        onEditFilterRequested: filterId => poiFilterWorkflow.edit(filterId)
        onRemoveFilterRequested: filterId => poiFilterWorkflow.remove(filterId)
    }

}
