pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page

    required property MapDownloads downloads
    property bool compactLayout: false
    property bool firstRun: false
    property bool nearbyOffer: false
    property bool nearbyFallback: false
    property bool storageAvailable: false

    signal openMap(url file)
    signal openWeather(url file)
    signal closeRequested
    signal skipSetupRequested
    signal storageRequested
    signal browseAllRequested
    signal cancelNearbyRequested

    function requestDownload(archiveName) {
        if (firstRun && nearbyFallback)
            cancelNearbyRequested()
        downloads.download(archiveName)
    }

    function selectView(view: int) {
        if (view !== MapDownloads.AllMaps && firstRun && (nearbyOffer || nearbyFallback))
            browseAllRequested()
        if (view !== MapDownloads.LocalMaps)
            localSelection.setSelectionMode(false)
        downloads.view = view
    }

    LocalMapSelectionController {
        id: localSelection
        downloads: page.downloads
    }

    readonly property bool compactCatalog: compactLayout && !firstRun

    title: compactCatalog ? qsTr("Maps & Resources") : qsTr("Offline maps")
    actions: Kirigami.Action {
        objectName: "closeOfflineMapsAction"
        text: qsTr("Back to map")
        icon.source: Qt.resolvedUrl(page.Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                    ? "back-dark.svg" : "back-light.svg")
        onTriggered: page.closeRequested()
    }

    header: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Loader {
            Layout.fillWidth: true
            active: page.compactCatalog
            visible: active
            sourceComponent: compactTabs
        }

        QQC.Button {
            objectName: "skipFirstRunDownload"
            visible: page.firstRun
            text: page.downloads.canCancel ? qsTr("Continue") : qsTr("Skip download")
            onClicked: page.skipSetupRequested()
        }

        QQC.Label {
            objectName: "firstRunNearbyFallback"
            Layout.fillWidth: true
            visible: page.firstRun && page.nearbyFallback
            wrapMode: Text.Wrap
            text: qsTr("No nearby map could be identified. Browse all regions below; these maps are not necessarily nearby.")
        }

        RegionDataPrompt {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            downloads: page.downloads
        }

        QQC.Button {
            objectName: "firstRunBrowseAll"
            visible: page.firstRun && (page.nearbyOffer || page.nearbyFallback)
            text: page.nearbyFallback ? qsTr("Browse regions manually") : qsTr("Choose another region")
            onClicked: page.browseAllRequested()
        }

        QQC.TabBar {
            Layout.fillWidth: true
            visible: !page.compactCatalog
            currentIndex: page.downloads.view

            QQC.TabButton {
                text: qsTr("All maps")
                onClicked: page.selectView(MapDownloads.AllMaps)
            }
            QQC.TabButton {
                objectName: page.compactCatalog ? "" : "localMapsTab"
                text: qsTr("Local")
                onClicked: page.selectView(MapDownloads.LocalMaps)
            }
            QQC.TabButton {
                objectName: page.compactCatalog ? "" : "mapUpdatesTab"
                text: page.updatesTabLabel
                onClicked: page.selectView(MapDownloads.Updates)
            }
        }

        ColumnLayout {
            id: storageBanner
            objectName: "offlineStorageSummary"
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            visible: !page.firstRun && page.downloads.view !== MapDownloads.LocalMaps
                     && page.downloads.activity.length === 0
            property var summary: ({})
            function refreshStorage() {
                if (visible)
                    summary = page.downloads.storageSummary()
            }
            onVisibleChanged: refreshStorage()
            Component.onCompleted: refreshStorage()
            Connections {
                target: page.downloads
                function onViewChanged() { storageBanner.refreshStorage() }
                function onRegionChanged() { storageBanner.refreshStorage() }
                function onTransferFinished() { storageBanner.refreshStorage() }
            }

            RowLayout {
                Layout.fillWidth: true
                QQC.Label {
                    text: qsTr("Device memory")
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    objectName: "offlineStorageAvailable"
                    text: storageBanner.summary.freeSpace
                          ? qsTr("Free %1").arg(storageBanner.summary.freeSpace)
                          : qsTr("Storage unavailable")
                }
            }
            QQC.ProgressBar {
                objectName: "offlineStorageUsage"
                Layout.fillWidth: true
                visible: storageBanner.summary.usedFraction !== undefined
                value: storageBanner.summary.usedFraction ?? 0
                Accessible.name: qsTr("Device memory used")
            }
        }

        QQC.Switch {
            objectName: "automaticLiveUpdates"
            visible: page.downloads.view === MapDownloads.LocalMaps && !localSelection.selectionMode
            text: qsTr("Automatic live updates")
            checked: page.downloads.automaticLiveUpdates
            onToggled: page.downloads.automaticLiveUpdates = checked
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 3
            visible: page.downloads.view === MapDownloads.LocalMaps
            QQC.Button {
                objectName: "selectLocalMapsButton"
                text: localSelection.selectionMode ? qsTr("Cancel selection") : qsTr("Select")
                onClicked: localSelection.setSelectionMode(!localSelection.selectionMode)
            }
            QQC.Label {
                visible: localSelection.selectionMode
                text: qsTr("%1 selected").arg(localSelection.selectedMaps.length)
            }
            QQC.Button {
                objectName: "batchBackupMapsButton"
                visible: localSelection.selectionMode
                enabled: !page.downloads.activity.length && localSelection.selectedMaps.some(item => !item.backedUp)
                text: qsTr("Back up")
                onClicked: localSelection.runBatch(MapDownloads.Backup)
            }
            QQC.Button {
                objectName: "batchRestoreMapsButton"
                visible: localSelection.selectionMode
                enabled: !page.downloads.activity.length && localSelection.selectedMaps.some(item => item.backedUp)
                text: qsTr("Restore")
                onClicked: localSelection.runBatch(MapDownloads.Restore)
            }
            QQC.Button {
                objectName: "batchDeleteMapsButton"
                visible: localSelection.selectionMode
                enabled: !page.downloads.activity.length && localSelection.selectedMaps.length > 0
                text: qsTr("Delete")
                onClicked: confirmBatchDelete.open()
            }
        }
        Kirigami.InlineMessage {
            objectName: "offlineBatchResult"
            Layout.fillWidth: true
            visible: localSelection.batchResult.length > 0
            text: localSelection.batchResult
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            showCloseButton: true
            onVisibleChanged: if (!visible) localSelection.batchResult = ""
        }

        QQC.ComboBox {
            id: mapType
            objectName: "offlineMapType"
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.downloads.view === MapDownloads.AllMaps
            Accessible.name: qsTr("Map type")
            model: page.downloads.catalogTypes
            currentIndex: page.downloads.catalogType
            onActivated: {
                const selectedType = currentIndex
                if (page.firstRun && (page.nearbyOffer || page.nearbyFallback))
                    page.browseAllRequested()
                page.downloads.catalogType = selectedType
            }
            delegate: QQC.ItemDelegate {
                required property int index
                required property string modelData
                objectName: "offlineMapType" + index
                width: mapType.width
                text: modelData
                highlighted: mapType.highlightedIndex === index
            }
        }

        QQC.ComboBox {
            id: localSort
            objectName: "offlineLocalSort"
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.downloads.view === MapDownloads.LocalMaps
            Accessible.name: qsTr("Sort local resources")
            model: [qsTr("Name"), qsTr("Largest first within groups"), qsTr("Name Z–A within groups")]
            currentIndex: page.downloads.localSort
            onActivated: index => page.downloads.localSort = index
            delegate: QQC.ItemDelegate {
                required property int index
                required property string modelData
                objectName: "offlineLocalSort" + index
                width: localSort.width
                text: modelData
                highlighted: localSort.highlightedIndex === index
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing

            QQC.TextField {
                objectName: "regionFilter"
                Layout.fillWidth: true
                placeholderText: qsTr("Filter regions")
                Accessible.name: placeholderText
                text: page.downloads.filter
                onTextEdited: {
                    const editedText = text
                    if (page.firstRun && (page.nearbyOffer || page.nearbyFallback))
                        page.browseAllRequested()
                    page.downloads.filter = editedText
                }
            }
            QQC.Button {
                text: qsTr("Refresh")
                enabled: !page.downloads.activity.length
                onClicked: page.downloads.refresh()
            }
        }

        QQC.Button {
            objectName: "offlineRegionBack"
            visible: page.downloads.view === MapDownloads.AllMaps && page.downloads.canGoBack
                && !page.downloads.filter.length
            text: qsTr("Back · %1").arg(page.downloads.regionTitle)
            onClicked: page.downloads.backRegion()
        }

        QQC.Label {
            objectName: "offlineRegionDescription"
            Layout.fillWidth: true
            visible: page.downloads.view === MapDownloads.AllMaps && !page.downloads.filter.length
                     && text.length > 0
            text: page.downloads.regionDescription
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        Kirigami.InlineMessage {
            objectName: "offlineMapsError"
            Layout.fillWidth: true
            visible: page.downloads.error.length > 0
            text: page.downloads.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        RowLayout {
            Layout.fillWidth: true
            visible: page.downloads.recoverableDownload.length > 0 && !page.downloads.activity.length

            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Download did not finish: %1").arg(page.downloads.recoverableDownload)
            }
            QQC.Button {
                objectName: "retryOfflineDownload"
                text: qsTr("Retry")
                onClicked: page.downloads.retryRecoverableDownload()
            }
            QQC.Button {
                objectName: "discardOfflineDownload"
                text: qsTr("Discard")
                onClicked: page.downloads.discardRecoverableDownload()
            }
        }

        QQC.Button {
            objectName: "firstRunMapsStorage"
            visible: page.firstRun && page.storageAvailable
            enabled: !page.downloads.activity.length
            text: qsTr("Choose data storage")
            onClicked: page.storageRequested()
        }

        QQC.Button {
            objectName: "updateAllMapsButton"
            Layout.alignment: Qt.AlignRight
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: page.downloads.view === MapDownloads.Updates && page.downloads.updateCount > 0
            enabled: !page.downloads.activity.length
            text: qsTr("Update all")
            onClicked: {
                if (page.downloads.updateCount > 3)
                    confirmUpdates.open()
                else
                    page.downloads.updateAll()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            visible: page.downloads.activity.length > 0

            QQC.Label {
                Layout.fillWidth: true
                text: page.downloads.activity
                elide: Text.ElideRight
            }
            QQC.ProgressBar {
                objectName: "mapDownloadProgress"
                Layout.maximumWidth: Kirigami.Units.gridUnit * 4
                Accessible.name: page.downloads.activity
                indeterminate: page.downloads.progress < 0
                value: Math.max(0, page.downloads.progress)
            }
            QQC.Button {
                objectName: "cancelDownloadButton"
                visible: page.downloads.canCancel
                text: qsTr("Cancel")
                Accessible.name: qsTr("Cancel download")
                onClicked: confirmCancelDownload.open()
            }
        }
    }

    readonly property string updatesTabLabel: downloads.updateCount > 0
        ? qsTr("Updates (%1)").arg(downloads.updateCount) : qsTr("Updates")

    Component {
        id: compactTabs

        QQC.TabBar {
            id: catalogBar
            readonly property real widthScale: Math.min(1, availableWidth /
                (downloadsTab.implicitWidth + localTab.implicitWidth + updatesTab.implicitWidth))
            currentIndex: page.downloads.view
            spacing: 0
            padding: 0
            background: Rectangle { color: Kirigami.Theme.backgroundColor }

            CatalogTab {
                id: downloadsTab
                objectName: "mapDownloadsTab"
                width: implicitWidth * catalogBar.widthScale
                text: qsTr("Downloads")
                onClicked: page.selectView(MapDownloads.AllMaps)
            }
            CatalogTab {
                id: localTab
                objectName: "localMapsTab"
                width: implicitWidth * catalogBar.widthScale
                text: qsTr("Local")
                onClicked: page.selectView(MapDownloads.LocalMaps)
            }
            CatalogTab {
                id: updatesTab
                objectName: "mapUpdatesTab"
                width: implicitWidth * catalogBar.widthScale
                text: page.updatesTabLabel
                onClicked: page.selectView(MapDownloads.Updates)
            }
        }
    }

    component CatalogTab: CompactTabButton {
        horizontalPadding: 2
        fitLabel: true
        labelPadding: 26
        minimumLabelWidth: 66
        implicitHeight: 50
    }

    QQC.Dialog {
        id: confirmCancelDownload
        objectName: "confirmCancelDownloadDialog"
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        title: qsTr("Cancel")
        closePolicy: QQC.Popup.CloseOnEscape
        onAccepted: page.downloads.cancel()

        QQC.Label {
            text: qsTr("Cancel download?")
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "keepDownloadButton"
                text: qsTr("No")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: confirmCancelDownload.reject()
            }
            QQC.Button {
                objectName: "confirmCancelDownloadButton"
                text: qsTr("Yes")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
                onClicked: confirmCancelDownload.accept()
            }
        }
    }

    QQC.Dialog {
        id: confirmUpdates
        anchors.centerIn: parent
        modal: true
        title: qsTr("Update all maps?")
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: page.downloads.updateAll()

        QQC.Label {
            text: qsTr("Download updates for %1 regions?").arg(page.downloads.updateCount)
        }
    }

    QQC.Dialog {
        id: confirmBatchDelete
        objectName: "deleteSelectedMapsDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(QQC.Overlay.overlay.width - 4 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 16)
        modal: true
        title: qsTr("Delete selected maps?")
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: localSelection.runBatch(MapDownloads.Delete)
        QQC.Label {
            wrapMode: Text.Wrap
            text: localSelection.selectedMaps.length === 1
                ? qsTr("Permanently delete 1 selected map?")
                : qsTr("Permanently delete %Ln selected maps?", "", localSelection.selectedMaps.length)
        }
    }

    QQC.Dialog {
        id: confirmDelete
        objectName: "deleteMapDialog"

        property string fileName
        property string mapTitle
        property bool backedUp

        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        closePolicy: QQC.Popup.CloseOnEscape
        modal: true
        title: qsTr("Delete map?")
        onAccepted: page.downloads.changeLocalMap(fileName, backedUp, MapDownloads.Delete)

        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                objectName: "confirmDeleteMapButton"
                text: qsTr("Delete")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.DestructiveRole
                onClicked: confirmDelete.accept()
            }
        }

        QQC.Label {
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("Permanently delete %1?").arg(confirmDelete.mapTitle)
        }
    }

    LiveUpdatesDialog {
        id: liveUpdates
        downloads: page.downloads
    }

    CatalogDetailsDialog {
        id: itemDetails
        downloads: page.downloads
        hostWidth: page.width
        hostHeight: page.height
        onDownloadRequested: archiveName => page.requestDownload(archiveName)
        onOpenMap: file => page.openMap(file)
        onOpenWeather: file => page.openWeather(file)
        onLinkError: message => localSelection.batchResult = message
    }

    ListView {
        id: list
        objectName: "offlineMapsList"

        model: page.downloads
        reuseItems: true
        clip: true
        section.property: page.downloads.view === MapDownloads.LocalMaps ? "localGroup" : ""
        section.delegate: Kirigami.ListSectionHeader {
            required property string section
            objectName: "offlineLocalGroupHeader"
            width: ListView.view.width
            text: section
        }

        delegate: QQC.ItemDelegate {
            id: row
            objectName: "offlineMapRow"

            required property string mapTitle
            required property string archiveName
            required property url localUrl
            required property string sizeLabel
            required property string localSizeLabel
            required property bool updateAvailable
            required property string fileName
            required property bool backedUp
            required property string typeLabel
            required property string subName
            required property string sourceName
            required property bool liveAvailable
            required property bool isRegion
            required property string regionId
            readonly property bool managing: page.downloads.view === MapDownloads.LocalMaps
            readonly property bool installed: localUrl.toString().length > 0

            width: ListView.view.width
            enabled: isRegion || installed || !page.downloads.activity.length
            text: mapTitle
            onClicked: {
                if (isRegion) {
                    const selectedRegion = regionId
                    if (page.firstRun && page.nearbyFallback)
                        page.browseAllRequested()
                    page.downloads.enterRegion(selectedRegion)
                } else if (managing && localSelection.selectionMode)
                    localSelection.toggleSelection(fileName, backedUp)
                else if (installed && fileName.toLowerCase().endsWith(".obf"))
                    page.openMap(localUrl)
                else if (installed && fileName.toLowerCase().endsWith(".tifsqlite"))
                    page.openWeather(localUrl)
                else if (!installed && !managing)
                    page.requestDownload(archiveName)
            }

            contentItem: GridLayout {
                id: rowLayout
                readonly property bool stackStatus: !row.managing && !row.isRegion && !row.updateAvailable
                    && row.availableWidth < titleLabel.implicitWidth + statusLabel.implicitWidth
                        + (detailsButton.visible ? detailsButton.implicitWidth + columnSpacing : 0) + columnSpacing
                flow: GridLayout.TopToBottom
                rows: stackStatus ? 2 : 1
                rowSpacing: 0

                QQC.CheckBox {
                    objectName: "localMapSelection"
                    visible: row.managing && localSelection.selectionMode
                    checked: localSelection.selectedIndex(row.fileName, row.backedUp) >= 0
                    Accessible.name: qsTr("Select %1").arg(row.mapTitle)
                    onClicked: localSelection.toggleSelection(row.fileName, row.backedUp)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.Button {
                        id: firstRunOpenMap
                        objectName: "openFirstRunLocalMap"
                        visible: page.firstRun && row.managing && row.installed && !localSelection.selectionMode
                                 && row.fileName.toLowerCase().endsWith(".obf")
                        flat: true
                        text: qsTr("Open %1").arg(row.mapTitle)
                        onClicked: page.openMap(row.localUrl)
                    }
                    QQC.Label {
                        id: titleLabel
                        objectName: "offlineMapTitle"
                        Layout.fillWidth: true
                        visible: !firstRunOpenMap.visible
                        text: row.text
                        wrapMode: rowLayout.stackStatus ? Text.Wrap : Text.NoWrap
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        objectName: "offlineLocalSize"
                        Layout.fillWidth: true
                        visible: row.managing && row.localSizeLabel.length > 0
                        text: row.localSizeLabel
                        opacity: 0.75
                    }
                    QQC.Label {
                        objectName: "offlineMapSubName"
                        Layout.fillWidth: true
                        visible: row.subName.length > 0
                        text: row.subName
                        elide: Text.ElideRight
                        opacity: 0.75
                    }
                    QQC.Label {
                        objectName: "offlineMapSource"
                        Layout.fillWidth: true
                        visible: row.managing && row.sourceName.length > 0
                        text: qsTr("Source: %1").arg(row.sourceName)
                        elide: Text.ElideRight
                        opacity: 0.75
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        visible: row.typeLabel.length > 0 && page.downloads.view !== MapDownloads.AllMaps
                        text: row.typeLabel
                        elide: Text.ElideRight
                        opacity: 0.75
                    }
                    QQC.Button {
                        objectName: "updateLiveMapButton"
                        visible: row.liveAvailable && !localSelection.selectionMode
                        enabled: !page.downloads.activity.length
                        flat: true
                        text: qsTr("Live updates")
                        onClicked: {
                            liveUpdates.fileName = row.fileName
                            liveUpdates.mapTitle = row.mapTitle
                            liveUpdates.open()
                        }
                    }
                }
                QQC.Label {
                    id: statusLabel
                    objectName: "offlineMapStatus"
                    Layout.fillWidth: rowLayout.stackStatus
                    wrapMode: rowLayout.stackStatus ? Text.Wrap : Text.NoWrap
                    visible: row.isRegion || (!row.managing && !row.updateAvailable)
                    text: row.isRegion ? "›" : row.installed
                          ? (!row.fileName.toLowerCase().endsWith(".obf") ? qsTr("Installed") : qsTr("Open"))
                          : qsTr("Download · %1").arg(row.sizeLabel)
                }
                QQC.Button {
                    id: detailsButton
                    objectName: "offlineMapDetailsButton"
                    Layout.rowSpan: rowLayout.rows
                    visible: !row.managing && row.archiveName.length > 0
                    text: qsTr("Details")
                    Accessible.name: qsTr("Details for %1").arg(row.mapTitle)
                    onClicked: itemDetails.showCatalogItem(row.archiveName)
                }
                QQC.Button {
                    objectName: "updateMapButton"
                    visible: row.updateAvailable && !localSelection.selectionMode
                    enabled: !page.downloads.activity.length
                    text: row.sizeLabel.length ? qsTr("Update · %1").arg(row.sizeLabel) : qsTr("Update")
                    Accessible.name: qsTr("Update %1").arg(row.mapTitle)
                    Accessible.description: row.sizeLabel
                    onClicked: page.requestDownload(row.archiveName)
                }
                QQC.Button {
                    objectName: "backupRestoreMapButton"
                    visible: row.managing && !localSelection.selectionMode
                    enabled: !page.downloads.activity.length
                    text: row.backedUp ? qsTr("Restore") : qsTr("Back up")
                    Accessible.name: row.backedUp ? qsTr("Restore %1").arg(row.mapTitle)
                                                  : qsTr("Back up %1").arg(row.mapTitle)
                    onClicked: page.downloads.changeLocalMap(row.fileName, row.backedUp,
                        row.backedUp ? MapDownloads.Restore : MapDownloads.Backup)
                }
                QQC.Button {
                    objectName: "deleteMapButton"
                    visible: row.managing && !localSelection.selectionMode
                    enabled: !page.downloads.activity.length
                    text: qsTr("Delete")
                    Accessible.name: qsTr("Delete %1").arg(row.mapTitle)
                    onClicked: {
                        confirmDelete.fileName = row.fileName
                        confirmDelete.mapTitle = row.mapTitle
                        confirmDelete.backedUp = row.backedUp
                        confirmDelete.open()
                    }
                }
            }
        }

        Kirigami.PlaceholderMessage {
            objectName: "offlineMapsEmpty"
            anchors.centerIn: parent
            width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, implicitWidth)
            visible: list.count === 0 && !page.downloads.activity.length
            text: page.downloads.view === MapDownloads.Updates && !page.downloads.filter.length
                ? (page.downloads.error.length ? qsTr("Could not check for updates") : qsTr("No updates available"))
                : page.downloads.view === MapDownloads.LocalMaps && !page.downloads.filter.length
                    ? qsTr("No local maps") : qsTr("No matching maps")
            explanation: page.downloads.view === MapDownloads.AllMaps
                ? (page.nearbyOffer
                    ? qsTr("No nearby map is currently shown. Refresh the catalog or choose another region; other regions may not be nearby.")
                    : qsTr("Refresh the catalog or try another region name.")) : ""
        }
    }

    Component.onCompleted: downloads.refresh()
}
