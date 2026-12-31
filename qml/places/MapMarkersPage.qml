pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "markersPage"

    required property MapMarkers markers
    required property Favorites favorites
    required property Tracks tracks
    required property var mapView
    required property var layers
    required property var savedPlaces
    required property bool canStartFromLocation
    required property var mapLocation

    function closeRequested() {
        layers.pop()
    }

    function openSavedTrack(row) {
        savedPlaces.openTrackOverview(row, tracks.name(row))
    }

    function showMarker(location, title, markerId) {
        savedPlaces.showMarker(location, title, markerId)
    }

    title: qsTr("Map markers")
    actions: [
        Kirigami.Action {
            objectName: "planMarkerRouteAction"
            text: qsTr("Plan route")
            icon.name: "map-globe"
            visible: page.mapView.mapName.length > 0
            enabled: page.markers.hasActive
            onTriggered: routeDialog.open()
        },
        Kirigami.Action {
            text: qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            objectName: "favoriteMarkerGroupsAction"
            text: qsTr("Favorite groups")
            icon.name: "bookmarks"
            visible: page.favorites !== null
            onTriggered: groupsDialog.open()
        },
        Kirigami.Action {
            objectName: "waypointMarkerGroupsAction"
            text: qsTr("Track waypoints")
            icon.name: "document-multiple"
            visible: page.markers.waypointTracks.length > 0
            onTriggered: waypointDialog.open()
        },
        Kirigami.Action {
            objectName: "sortMarkersAction"
            text: qsTr("Sort by")
            icon.name: "view-sort-ascending"
            enabled: page.markers.hasActive
            onTriggered: sortDialog.open()
        },
        Kirigami.Action {
            objectName: "saveMarkersAsTrackAction"
            text: qsTr("Save as new track")
            icon.name: "document-save-as"
            visible: page.tracks !== null
            enabled: page.markers.hasActive
            onTriggered: exportDialog.open()
        },
        Kirigami.Action {
            objectName: "moveAllMarkersToHistoryAction"
            text: qsTr("Move all to history")
            icon.name: "view-history"
            enabled: page.markers.hasActive
            onTriggered: page.markers.moveActiveToHistory()
        },
        Kirigami.Action {
            objectName: "clearStandaloneMarkerHistoryAction"
            text: qsTr("Clear standalone marker history")
            icon.name: "edit-delete"
            onTriggered: clearHistoryDialog.open()
        }
    ]

    header: ColumnLayout {
        spacing: 0
        Kirigami.InlineMessage {
            objectName: "markersError"
            Layout.fillWidth: true
            visible: page.markers.error.length > 0
            text: page.markers.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: page.markers.canUndoMoveToHistory
            text: qsTr("Markers moved to history")
            actions: Kirigami.Action {
                objectName: "undoMoveAllMarkersAction"
                text: qsTr("Undo")
                onTriggered: page.markers.undoMoveToHistory()
            }
        }
    }

    QQC.Dialog {
        id: clearHistoryDialog
        objectName: "clearStandaloneMarkerHistoryDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Clear standalone marker history?")
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        onAccepted: page.markers.clearStandaloneHistory()
        contentItem: QQC.Label {
            text: qsTr("Passed standalone markers will be removed. Favorite and track waypoint history will be kept.")
            wrapMode: Text.WordWrap
        }
    }

    QQC.Dialog {
        id: routeDialog
        objectName: "planMarkerRouteDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
        modal: true
        title: qsTr("Plan route")
        property var choices: []
        property var selected: []
        property string error: ""
        property bool locationRetry: false

        onAboutToShow: {
            choices = page.markers.activeRouteChoices()
            selected = []
            fromLocation.checked = false
            roundTrip.checked = false
            error = ""
            locationRetry = false
        }

        Connections {
            target: page.markers
            function onModelReset() {
                if (routeDialog.visible) {
                    routeDialog.choices = page.markers.activeRouteChoices()
                    routeDialog.selected = []
                    routeDialog.locationRetry = false
                    routeDialog.error = qsTr("Markers changed. Select them again.")
                }
            }
        }

        contentItem: QQC.ScrollView {
            objectName: "markerRouteOptions"
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
            width: routeDialog.availableWidth
            QQC.CheckBox {
                id: fromLocation
                objectName: "markerRouteFromLocation"
                Layout.fillWidth: true
                visible: page.canStartFromLocation
                text: qsTr("Start from my location")
                onToggled: {
                    routeDialog.locationRetry = false
                    routeDialog.error = ""
                }
            }
            QQC.CheckBox {
                id: roundTrip
                objectName: "markerRouteRoundTrip"
                Layout.fillWidth: true
                text: qsTr("Make a round trip")
            }
            QQC.Button {
                objectName: "markerRouteSelectAll"
                text: routeDialog.selected.length === routeDialog.choices.length ? qsTr("Deselect all") : qsTr("Select all")
                enabled: routeDialog.choices.length > 0
                onClicked: {
                    routeDialog.selected = routeDialog.selected.length === routeDialog.choices.length
                        ? [] : Array.from(routeDialog.choices, (choice, index) => index)
                    routeDialog.locationRetry = false
                }
            }
            Column {
                id: routeRows
                Layout.fillWidth: true
                    Repeater {
                        model: routeDialog.choices
                        QQC.CheckDelegate {
                            required property int index
                            required property var modelData
                            objectName: "markerRouteChoice" + index
                            width: routeRows.width
                            text: modelData.name || qsTr("%1, %2")
                                .arg(modelData.location.y.toFixed(5)).arg(modelData.location.x.toFixed(5))
                            checked: routeDialog.selected.includes(index)
                            onToggled: {
                                const selection = routeDialog.selected
                                const row = index
                                routeDialog.selected = checked ? [...selection, row]
                                    : selection.filter(selectedRow => selectedRow !== row)
                                routeDialog.error = ""
                                routeDialog.locationRetry = false
                            }
                        }
                    }
            }
            Kirigami.InlineMessage {
                objectName: "markerRouteLocationStatus"
                Layout.fillWidth: true
                visible: routeDialog.locationRetry
                readonly property bool available: page.mapLocation?.coordinate.isValid ?? false
                readonly property string locationMessage: page.mapLocation?.message ?? ""
                readonly property bool failed: !available && locationMessage.length > 0
                    && !(page.mapLocation?.waiting ?? false)
                type: failed ? Kirigami.MessageType.Error : Kirigami.MessageType.Information
                text: available ? qsTr("Location available. Tap Navigate to try again.")
                    : failed ? locationMessage
                    : qsTr("Waiting for your location. When it is available, tap Navigate again.")
            }
            Kirigami.InlineMessage {
                objectName: "markerRouteError"
                Layout.fillWidth: true
                visible: routeDialog.error.length > 0
                type: Kirigami.MessageType.Error
                text: routeDialog.error
            }
            }
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            Component.onCompleted: standardButton(QQC.DialogButtonBox.Cancel).objectName = "cancelMarkerRoute"
            QQC.Button {
                objectName: "navigateThroughMarkers"
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                text: qsTr("Navigate")
                enabled: routeDialog.selected.length >= (fromLocation.checked ? 1 : 2)
                onClicked: {
                    routeDialog.locationRetry = false
                    routeDialog.error = ""
                    const result = page.savedPlaces.planMarkerRoute(
                        routeDialog.selected, fromLocation.checked, roundTrip.checked)
                    if (result.error) {
                        if (result.waiting)
                            routeDialog.locationRetry = true
                        else
                            routeDialog.error = result.error
                        return
                    }
                    routeDialog.close()
                    page.closeRequested()
                }
            }
        }
    }

    QQC.Dialog {
        id: exportDialog
        objectName: "saveMarkersAsTrackDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, Math.max(0, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing))
        modal: true
        title: qsTr("Save as new track")
        onAboutToShow: {
            exportName.text = qsTr("Markers_%1").arg(Qt.formatDate(new Date(), "yyyy-MM-dd"))
            exportError.visible = false
        }

        function save() {
            const row = page.markers.saveAsTrack(exportName.text)
            if (row < 0) {
                exportError.visible = true
                return
            }
            close()
            page.openSavedTrack(row)
        }

        contentItem: QQC.ScrollView {
          clip: true
          contentWidth: availableWidth
          ColumnLayout {
            width: parent.width
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Save the active markers as GPX waypoints.")
                wrapMode: Text.WordWrap
            }
            QQC.TextField {
                id: exportName
                objectName: "markerTrackName"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track name")
                onTextChanged: exportError.visible = false
                onAccepted: if (saveButton.enabled) exportDialog.save()
            }
            Kirigami.InlineMessage {
                id: exportError
                objectName: "markerTrackExportError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: page.tracks?.error || qsTr("Could not save markers.")
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
          }
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelMarkerTrack"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                id: saveButton
                objectName: "saveMarkerTrack"
                text: qsTr("Save")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                enabled: exportName.text.trim().length > 0 && page.markers.hasActive
                onClicked: exportDialog.save()
            }
        }
    }

    QQC.Dialog {
        id: sortDialog
        objectName: "sortMarkersDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
        modal: true
        title: qsTr("Sort active markers")
        standardButtons: QQC.Dialog.Cancel
        onOpened: standardButton(QQC.Dialog.Cancel).objectName = "cancelMarkerSort"

        contentItem: QQC.ScrollView {
            id: sortScroll
            objectName: "markerSortScroll"
            clip: true
            contentWidth: availableWidth
            implicitHeight: sortOptions.implicitHeight
            ColumnLayout {
                id: sortOptions
                width: sortScroll.availableWidth
                Repeater {
                    model: [
                        { label: qsTr("Name"), order: MapMarkers.ByName },
                        { label: qsTr("Nearest first"), order: MapMarkers.NearestFirst },
                        { label: qsTr("Farthest first"), order: MapMarkers.FarthestFirst },
                        { label: qsTr("Newest first"), order: MapMarkers.NewestFirst },
                        { label: qsTr("Oldest first"), order: MapMarkers.OldestFirst }
                    ]
                    QQC.ItemDelegate {
                        required property var modelData
                        objectName: "markerSortOption" + modelData.order
                        Layout.fillWidth: true
                        text: modelData.label
                        onClicked: {
                            page.savedPlaces.sortMarkers(modelData.order)
                            sortDialog.close()
                        }
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: waypointDialog
        objectName: "waypointMarkerGroups"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Track waypoints")
        standardButtons: QQC.Dialog.Cancel
        property var categories: []
        property var selected: []

        function loadCategories() {
            categories = page.markers.waypointCategories(trackPicker.currentText)
            const saved = page.markers.selectedWaypointCategories(trackPicker.currentText)
            selected = Array.from(saved.length > 0 ? saved : categories)
        }

        onAboutToShow: loadCategories()

        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: trackPicker
                Layout.fillWidth: true
                Accessible.name: qsTr("GPX track")
                model: page.markers.waypointTracks
                onCurrentTextChanged: waypointDialog.loadCategories()
            }
            QQC.ScrollView {
                id: waypointScroll
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(waypointRows.implicitHeight, page.height / 2)
                contentWidth: availableWidth
                Column {
                    id: waypointRows
                    width: waypointScroll.availableWidth
                    Repeater {
                        model: waypointDialog.categories
                        QQC.CheckDelegate {
                            required property string modelData
                            objectName: "waypointMarkerCategory"
                            width: waypointRows.width
                            text: modelData.length ? qsTr("Category: %1").arg(modelData)
                                                   : qsTr("No category")
                            checked: waypointDialog.selected.includes(modelData)
                            onToggled: {
                                const selection = waypointDialog.selected
                                waypointDialog.selected = checked ? [...selection, modelData]
                                    : selection.filter(category => category !== modelData)
                            }
                        }
                    }
                }
            }
            Kirigami.InlineMessage {
                objectName: "waypointMarkerGroupsError"
                Layout.fillWidth: true
                visible: page.markers.error.length > 0
                text: page.markers.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "applyWaypointMarkers"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Apply")
                enabled: trackPicker.currentIndex >= 0
                onClicked: {
                    if (page.markers.setWaypointCategories(trackPicker.currentText, waypointDialog.selected))
                        waypointDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: groupsDialog
        objectName: "favoriteMarkerGroups"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Favorite groups")
        standardButtons: QQC.Dialog.Close

        contentItem: ColumnLayout {
            QQC.ScrollView {
                id: favoriteScroll
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(groupRows.implicitHeight, page.height / 2)
                visible: groups.count > 0
                contentWidth: availableWidth

                Column {
                    id: groupRows
                    width: favoriteScroll.availableWidth

                    Repeater {
                        id: groups
                        model: page.favorites ? page.favorites.groups : []
                        QQC.CheckDelegate {
                            required property string modelData
                            objectName: "favoriteMarkerGroup"
                            width: groupRows.width
                            text: modelData || qsTr("Favorites")
                            leftPadding: mirrored ? indicator.width + spacing + Kirigami.Units.largeSpacing
                                                  : Kirigami.Units.largeSpacing
                            rightPadding: mirrored ? Kirigami.Units.largeSpacing
                                                   : indicator.width + spacing + Kirigami.Units.largeSpacing
                            contentItem: QQC.Label {
                                objectName: "favoriteMarkerGroupLabel"
                                text: parent.text
                                wrapMode: Text.Wrap
                                verticalAlignment: Text.AlignVCenter
                            }
                            checked: page.markers.favoriteGroups.includes(modelData)
                            onToggled: {
                                if (!page.markers.setFavoriteGroupEnabled(modelData, checked))
                                    checked = Qt.binding(() => page.markers.favoriteGroups.includes(modelData))
                            }
                        }
                    }
                }
            }
            QQC.Label {
                visible: groups.count === 0
                text: qsTr("No favorite groups")
            }
            Kirigami.InlineMessage {
                objectName: "favoriteMarkerGroupsError"
                Layout.fillWidth: true
                visible: page.markers.error.length > 0
                text: page.markers.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }

    ListView {
        id: list
        objectName: "mapMarkersList"
        model: page.markers
        clip: true
        function closeRowActions() {
            for (let i = 0; i < count; ++i)
                itemAtIndex(i)?.closeActions()
        }
        onVisibleChanged: if (!visible) closeRowActions()
        onCountChanged: closeRowActions()
        onContentYChanged: closeRowActions()
        section.property: "markerPassed"
        section.delegate: Kirigami.ListSectionHeader {
            required property string section
            width: ListView.view.width
            text: section === "true" ? qsTr("History") : qsTr("Active")
        }

        delegate: QQC.ItemDelegate {
            id: entry
            required property int index
            required property string markerName
            required property string markerId
            required property point markerLocation
            required property color markerColor
            required property bool markerPassed
            required property bool fromFavorite
            required property string favoriteGroup
            required property string trackFile
            required property string trackGroup
            function closeActions() { markerMenu.close() }
            ListView.onPooled: markerMenu.close()
            onMarkerIdChanged: markerMenu.close()
            onIndexChanged: markerMenu.close()
            readonly property string accessibleMarkerName: text + " (" + (index + 1) + ")"

            objectName: "mapMarkerEntry"
            width: ListView.view.width
            implicitHeight: Math.max(Kirigami.Units.gridUnit * 2.5,
                                     contentItem.implicitHeight + topPadding + bottomPadding)
            rightPadding: controls.width + Kirigami.Units.largeSpacing
            text: markerName || qsTr("%1, %2").arg(markerLocation.y.toFixed(5)).arg(markerLocation.x.toFixed(5))
            onClicked: page.showMarker(markerLocation, text, markerId)

            contentItem: RowLayout {
                Kirigami.Icon {
                    objectName: "mapMarkerFlag"
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                    source: Qt.resolvedUrl("marker-flag.svg")
                    isMask: true
                    color: entry.markerPassed ? Kirigami.Theme.disabledTextColor : entry.markerColor
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.Label {
                        Layout.fillWidth: true
                        text: entry.text
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        objectName: "mapMarkerSubtitle"
                        visible: entry.fromFavorite || entry.trackFile.length > 0
                        text: entry.fromFavorite ? (entry.favoriteGroup || qsTr("Favorites")) : entry.trackGroup
                        font: Kirigami.Theme.smallFont
                        wrapMode: Text.Wrap
                    }
                }
            }

            Row {
                id: controls
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter

                QQC.ToolButton {
                    objectName: "toggleMarkerPassed"
                    width: Kirigami.Units.gridUnit * 2.5
                    height: width
                    Accessible.name: entry.markerPassed ? qsTr("Restore marker %1").arg(entry.accessibleMarkerName)
                                                        : qsTr("Mark %1 as passed").arg(entry.accessibleMarkerName)
                    contentItem: Kirigami.Icon {
                        objectName: "markerPassedIcon"
                        source: Qt.resolvedUrl(entry.markerPassed ? "marker-restore.svg" : "marker-passed.svg")
                        isMask: true
                        color: Kirigami.Theme.textColor
                    }
                    background: Rectangle {
                        objectName: "markerPassedCircle"
                        anchors.centerIn: parent
                        width: Kirigami.Units.gridUnit * 1.5
                        height: width
                        radius: width / 2
                        color: parent.down ? parent.palette.mid : parent.palette.alternateBase
                    }
                    onClicked: page.markers.setPassed(entry.index, !entry.markerPassed)
                }
                QQC.ToolButton {
                    objectName: "markerActions"
                    width: Kirigami.Units.gridUnit * 2.5
                    height: width
                    icon.name: "view-more-symbolic"
                    Accessible.name: qsTr("Actions for marker %1").arg(entry.accessibleMarkerName)
                    onClicked: markerMenu.open()

                    QQC.Menu {
                        id: markerMenu
                        objectName: "markerRowMenu"
                        QQC.MenuItem {
                            text: qsTr("Move to top")
                            enabled: !entry.markerPassed && entry.index > 0
                            onTriggered: page.markers.moveToTop(entry.index)
                        }
                        QQC.MenuItem {
                            objectName: "removeMarkerAction"
                            text: qsTr("Remove")
                            visible: !entry.fromFavorite && entry.trackFile.length === 0
                            height: visible ? implicitHeight : 0
                            onTriggered: page.markers.remove(entry.index)
                        }
                    }
                }
            }
        }

        header: Item {
            width: list.width
            height: list.count === 0 ? Math.max(list.height, emptyState.implicitHeight + 2 * Kirigami.Units.largeSpacing) : 0
            visible: list.count === 0

            ColumnLayout {
                id: emptyState
                objectName: "markersEmptyState"
                anchors.centerIn: parent
                width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 20)
                spacing: Kirigami.Units.largeSpacing
                Image {
                    objectName: "markersEmptyImage"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 172
                    Layout.preferredHeight: 172
                    source: Kirigami.Theme.backgroundColor.hslLightness < 0.5
                            ? "markers-empty-night.svg" : "markers-empty-day.svg"
                    fillMode: Image.PreserveAspectFit
                }
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("Create map markers!")
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    objectName: "markersEmptyInstructions"
                    Layout.fillWidth: true
                    text: qsTr("Tap or press and hold a location on the map, then tap the marker flag button.")
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
