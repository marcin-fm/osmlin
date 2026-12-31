pragma ComponentBehavior: Bound
pragma Translator: "SearchPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtQml.Models
import QtPositioning
import org.kde.kirigami as Kirigami
import Osmlin
import "FocusVisibility.js" as FocusVisibility

ListView {
    id: list
    required property MapSearch search
    required property SearchHistoryState historyState
    required property Component addressHeader
    required property Component historyHeader
    required property ApplicationProfiles profiles
    required property var deviceCoordinate
    required property var matchingHistory
    required property bool choosingCategory
    required property bool showingHistory
    required property Item queryField
    property var offlineMapsAction: null

    signal placeChosen(point location, string title, string detail, bool wikipedia, var osmPoi, bool historical, string address, bool favorite, var historyPoi, bool coordinateResult, string navigationAddress, int zoom)
    signal historySourceRequested(string file)
    signal editFilterRequested(string filterId)
    signal removeFilterRequested(string filterId)
    signal categorySuggestionChosen()

    function focusFirstResult() {
        if (count > 0) {
            currentIndex = 0
            currentItem?.forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        if (footerItem?.searchMoreButton.visible && footerItem.searchMoreButton.enabled) {
            footerItem.searchMoreButton.forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        return false
    }

        objectName: "searchResults"

        model: list.choosingCategory ? categoryRows : placeRows
        section.property: list.showingHistory && list.historyState.sortingByRecent ? "historySection" : ""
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
                list.queryField.forceActiveFocus(Qt.BacktabFocusReason)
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

        header: list.showingHistory ? list.historyHeader
            : list.search.addressMode === MapSearch.Address && !list.search.addressScope.length
              ? list.addressHeader : recentMatches
        function resetToBeginning() {
            // positionViewAtBeginning() does not reposition an empty ListView's header.
            list.contentY = (list.headerItem?.y ?? list.originY) - list.topMargin
        }
        onHeaderItemChanged: Qt.callLater(list.resetToBeginning)
        property bool initialHistoryLayout: false
        onShowingHistoryChanged: {
            initialHistoryLayout = showingHistory
            if (showingHistory)
                Qt.callLater(list.resetToBeginning)
        }
        Connections {
            target: list.headerItem
            function onHeightChanged() {
                if (list.showingHistory && list.initialHistoryLayout) {
                    list.initialHistoryLayout = false
                    Qt.callLater(list.resetToBeginning)
                }
            }
        }

        readonly property Component recentMatches: Column {
            width: list.width
            visible: list.matchingHistory.length > 0
            height: visible ? implicitHeight : 0
            QQC.Label {
                text: qsTr("Recent")
                Accessible.role: Accessible.Heading
                leftPadding: Kirigami.Units.smallSpacing
            }
            Repeater {
                model: list.matchingHistory
                QQC.ItemDelegate {
                    required property var modelData
                    objectName: "matchingSearchHistoryEntry"
                    width: list.width
                    text: modelData.title
                    Accessible.description: modelData.detail
                    onClicked: {
                        if (modelData.requiresSource)
                            list.historySourceRequested(modelData.trackFile ?? "")
                        else {
                            const location = modelData.location
                            const title = modelData.title
                            const detail = modelData.detail
                            const poiDetails = modelData.historyPoiDetails ?? ({})
                            const navigationAddress = modelData.historyPointType === "address"
                                ? (modelData.historyAddressName ?? "") : ""
                            list.historyState.accessEntry(modelData.historyNavigation, modelData.historyEntryToken)
                            list.placeChosen(location, title, detail, false, poiDetails, true, "", false, ({}), false,
                                             navigationAddress, 0)
                        }
                    }
                }
            }
        }

        footer: Column {
            id: footer
            property alias searchMoreButton: morePlaces
            readonly property bool offerMore: list.search.canSearchMore && !list.choosingCategory && !list.showingHistory
            width: list.width
            // Center short messages, but include the full wrapped text in the scroll range.
            topPadding: placeholder.visible ? Math.max(Kirigami.Units.largeSpacing,
                (list.height - list.topMargin - list.bottomMargin - (list.headerItem?.height ?? 0)
                 - placeholder.height) / 2) : 0
            bottomPadding: topPadding
            QQC.Label {
                id: searchMoreEmptyMessage
                objectName: "searchMoreEmptyMessage"
                width: parent.width
                visible: footer.offerMore && list.count === 0 && list.matchingHistory.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                padding: Kirigami.Units.largeSpacing
                text: qsTr("No places found nearby. Search further or try a different name.")
            }
            QQC.Button {
                id: morePlaces
                objectName: "searchMorePlaces"
                visible: footer.offerMore
                width: parent.width
                text: qsTr("Search further")
                Accessible.description: searchMoreEmptyMessage.visible ? searchMoreEmptyMessage.text : ""
                Keys.onUpPressed: event => {
                    if (list.count > 0) {
                        list.currentIndex = list.count - 1
                        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
                        list.currentItem?.forceActiveFocus(Qt.BacktabFocusReason)
                    } else {
                        list.queryField.forceActiveFocus(Qt.BacktabFocusReason)
                    }
                    event.accepted = true
                }
                onClicked: list.search.searchMore()
            }
            ColumnLayout {
                id: placeholder
                objectName: "searchPlaceholder"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, implicitWidth)
                visible: list.count === 0 && list.matchingHistory.length === 0 && !list.search.busy && !footer.offerMore
                spacing: Kirigami.Units.largeSpacing
                readonly property string text: list.showingHistory
                    ? (!list.historyState.anyEnabled ? qsTr("History is disabled")
                       : list.historyState.filter.trim().length ? qsTr("No matches in history")
                       : (list.historyState.history?.enabled && !list.historyState.navigationHistory?.enabled)
                         || (list.historyState.history?.enabled && list.historyState.sourceFilter === 1
                             && list.historyState.navigationHistory?.enabled) ? qsTr("No search history")
                       : (list.historyState.navigationHistory?.enabled && !list.historyState.history?.enabled)
                         || (list.historyState.navigationHistory?.enabled && list.historyState.sourceFilter === 2
                             && list.historyState.history?.enabled) ? qsTr("No navigation history")
                       : qsTr("No history"))
                    : list.search.category.length && !list.search.hasOfflineMap ? qsTr("No offline map open")
                    : list.search.category.length ? qsTr("No places in this category nearby")
                    : list.search.addressScope.length ? qsTr("No matching addresses")
                    : list.search.addressMode === MapSearch.Postcode && !list.search.query.trim().length
                        ? qsTr("Enter a postcode")
                    : list.search.addressMode !== MapSearch.Everywhere && !list.search.query.trim().length
                        ? qsTr("No nearby cities or towns")
                    : list.search.query.trim().length < 2 ? qsTr("Search by name or coordinates") : qsTr("No matching places")
                readonly property string explanation: list.showingHistory
                    ? (list.historyState.anyEnabled ? (list.historyState.filter.trim().length
                                                       ? qsTr("Try a different search.")
                                                       : qsTr("Places you open from search or navigation will appear here."))
                                                   : qsTr("Turn on recording in History settings to see past places."))
                    : list.search.category.length && !list.search.hasOfflineMap
                        ? qsTr("Open an offline map to search for places in this category.")
                    : list.search.category.length ? qsTr("Move the map closer to where you want to search.")
                    : list.search.addressMode === MapSearch.Postcode && !list.search.query.trim().length ? ""
                    : list.search.query.trim().length < 2 && list.search.addressMode === MapSearch.Everywhere
                         ? qsTr("Enter a name or a latitude and longitude.")
                         : qsTr("Try a different name or open another region.")
                function announce() {
                    if (visible && Accessible.announce) {
                        if (text.length > 0)
                            Accessible.announce(text)
                        if (explanation.length > 0)
                            Accessible.announce(explanation)
                    }
                }
                Component.onCompleted: announce()
                onVisibleChanged: announce()
                Kirigami.Icon {
                    source: list.showingHistory ? "document-open-recent" : "edit-find"
                    opacity: 0.75
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: Math.round(Kirigami.Units.iconSizes.huge * 1.5)
                    Layout.preferredHeight: Layout.preferredWidth
                }
                Kirigami.Heading {
                    text: placeholder.text
                    type: Kirigami.Heading.Primary
                    opacity: 0.75
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            QQC.Label {
                objectName: "searchPlaceholderExplanation"
                text: placeholder.explanation
                    visible: text.length > 0
                    opacity: 0.75
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "searchOfflineMaps"
                visible: list.search.category.length > 0 && !list.search.hasOfflineMap
                         && list.offlineMapsAction !== null
                text: qsTr("Offline maps")
                Layout.alignment: Qt.AlignHCenter
                onClicked: list.offlineMapsAction.trigger()
            }
            }
        }

    DelegateModel {
        id: placeRows
        model: list.showingHistory ? list.historyState.model : list.search
        delegate: resultDelegate
    }

    DelegateModel {
        id: categoryRows
        model: list.search.categories
        delegate: categoryDelegate
    }

    Component {
        id: resultDelegate

        QQC.ItemDelegate {
            id: row
            objectName: list.showingHistory ? "searchHistoryEntry" : "searchResult"

            required property int index
            required property string placeTitle
            required property string placeDetail
            required property point placeLocation
            required property bool canEnterAddress
            readonly property bool canEnterGroup: !list.showingHistory && (model.favoriteGroupResult ?? false)
            readonly property bool canEnterCategory: !list.showingHistory && (model.categorySuggestion ?? false)
            required property var model
            readonly property string historyAlternateName: list.showingHistory ? (model.historyAlternateName ?? "") : ""
            readonly property string detailText: [placeDetail, historyAlternateName].filter(s => s.length).join(" • ")
            readonly property string resultDistance: {
                if (canEnterGroup || canEnterCategory || (model.historyRequiresSource ?? false))
                    return ""
                const origin = !list.showingHistory && list.search.resultUsesMapCenter
                    ? QtPositioning.coordinate(list.search.resultOrigin.y, list.search.resultOrigin.x)
                    : list.deviceCoordinate
                const destination = QtPositioning.coordinate(placeLocation.y, placeLocation.x)
                if (!origin || !origin.isValid || !destination.isValid)
                    return ""
                const meters = origin.distanceTo(destination)
                return Number.isFinite(meters)
                    ? UnitFormatter.distance(meters, list.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
                    : ""
            }

            width: ListView.view.width
            text: placeTitle
            Accessible.role: Accessible.Button
            Accessible.name: placeTitle
            Accessible.description: [placeDetail, historyAlternateName, resultDistance].filter(s => s.length).join(", ")
            Accessible.onPressAction: row.clicked()
            onClicked: {
                if (list.showingHistory && list.historyState.selecting) {
                    const rows = list.historyState.selectedRows.slice()
                    const position = rows.indexOf(index)
                    if (position < 0) rows.push(index)
                    else rows.splice(position, 1)
                    list.historyState.selectedRows = rows
                } else if (list.showingHistory && (model.historyRequiresSource ?? false)) {
                    list.historySourceRequested(model.historyTrackFile ?? "")
                } else if (canEnterCategory) {
                    list.queryField.focus = false
                    list.categorySuggestionChosen()
                    list.search.enterCategorySuggestion(index)
                } else if (canEnterGroup) {
                    list.queryField.focus = false
                    list.search.enterFavoriteGroup(index)
                } else if (canEnterAddress) {
                    list.queryField.focus = false
                    list.search.enterAddress(index)
                } else {
                    if (list.showingHistory) {
                        const location = placeLocation
                        const title = placeTitle
                        const detail = placeDetail
                        const poiDetails = model.historyPoiDetails ?? ({})
                        const navigationAddress = model.historyPointType === "address" ? (model.historyAddressName ?? "") : ""
                        list.historyState.accessEntry(model.historyNavigation, model.historyEntryToken)
                        list.placeChosen(location, title, detail, false, poiDetails, true, "", false, ({}), false, navigationAddress, 0)
                    } else {
                        list.placeChosen(placeLocation, placeTitle, placeDetail,
                                         list.search.hasWikipedia(index), list.search.osmPoi(index), false,
                                         list.search.resultAddress(index), list.search.resultFavorite(index),
                                         list.search.historyPoiMetadata(index), model.coordinateResult, model.navigationAddress ?? "", list.search.resultPreferredZoom(index))
                    }
                }
            }

            contentItem: RowLayout {
                QQC.CheckBox {
                    id: historySelection
                    objectName: "selectSearchHistoryEntry"
                    visible: list.showingHistory && list.historyState.selecting
                    checked: list.historyState.selectedRows.indexOf(row.index) >= 0
                    onActiveFocusChanged: FocusVisibility.reveal(list, historySelection, row)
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
                    visible: list.showingHistory && !list.historyState.selecting
                    icon.name: "edit-delete"
                    text: qsTr("Remove")
                    Accessible.name: qsTr("Remove %1 from history").arg(row.placeTitle)
                    display: QQC.AbstractButton.TextBesideIcon
                    onClicked: list.historyState.removeRows([row.index])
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
            onClicked: list.search.selectCategory(modelData.key)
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
                    onClicked: list.editFilterRequested(categoryRow.modelData.key)
                }
                QQC.ToolButton {
                    objectName: "removeCustomPoiFilter-" + categoryRow.modelData.key
                    visible: categoryRow.modelData.custom ?? false
                    text: qsTr("Remove %1").arg(categoryRow.text)
                    display: QQC.AbstractButton.IconOnly
                    icon.name: "edit-delete"
                    onClicked: {
                        list.removeFilterRequested(categoryRow.modelData.key)
                    }
                }
            }
        }
    }

}
