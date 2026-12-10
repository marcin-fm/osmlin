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
    property bool selectionMode: false
    property var selectedMaps: []
    property string batchResult: ""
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

    function setSelectionMode(enabled) {
        selectionMode = enabled
        selectedMaps = []
    }
    function selectView(view: int) {
        if (view !== MapDownloads.AllMaps && firstRun && (nearbyOffer || nearbyFallback))
            browseAllRequested()
        if (view !== MapDownloads.LocalMaps)
            setSelectionMode(false)
        downloads.view = view
    }
    function selectedIndex(name, backedUp) {
        return selectedMaps.findIndex(item => item.name === name && item.backedUp === backedUp)
    }
    function toggleSelection(name, backedUp) {
        let items = selectedMaps.slice()
        const index = selectedIndex(name, backedUp)
        if (index < 0)
            items.push({name: name, backedUp: backedUp})
        else
            items.splice(index, 1)
        selectedMaps = items
    }
    function runBatch(operation) {
        const targets = selectedMaps.filter(item => operation === MapDownloads.Delete
            || item.backedUp === (operation === MapDownloads.Restore))
        const result = downloads.changeLocalMaps(targets, operation)
        selectedMaps = selectedMaps.filter(item => !result.succeeded.some(done =>
            done.name === item.name && done.backedUp === item.backedUp))
        batchResult = result.failures.length
            ? qsTr("%1 succeeded; %2 failed:\n%3").arg(result.succeeded.length).arg(result.failures.length)
                .arg(result.failures.map(item => item.name + ": " + item.error).join("\n"))
            : qsTr("%n map(s) processed.", "", result.succeeded.length)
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

        QQC.Label {
            objectName: "regionBoundariesUnavailable"
            Layout.fillWidth: true
            visible: !page.downloads.regionBoundariesAvailable
            wrapMode: Text.Wrap
            text: qsTr("Region boundaries are unavailable at %1. The catalog will be shown without regional grouping.")
                .arg(page.downloads.regionBoundariesPath)
        }

        QQC.Button {
            objectName: "downloadRegionBoundaries"
            visible: !page.downloads.regionBoundariesAvailable
            enabled: !page.downloads.regionDownloadActive
            text: page.downloads.regionDownloadActive ? qsTr("Downloading region data…")
                : qsTr("Download region data")
            onClicked: page.downloads.downloadRegionBoundaries()
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.downloads.regionDownloadError.length > 0
            wrapMode: Text.Wrap
            text: qsTr("Region data download failed: %1").arg(page.downloads.regionDownloadError)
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
            visible: page.downloads.view === MapDownloads.LocalMaps && !page.selectionMode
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
                text: page.selectionMode ? qsTr("Cancel selection") : qsTr("Select")
                onClicked: page.setSelectionMode(!page.selectionMode)
            }
            QQC.Label {
                visible: page.selectionMode
                text: qsTr("%1 selected").arg(page.selectedMaps.length)
            }
            QQC.Button {
                objectName: "batchBackupMapsButton"
                visible: page.selectionMode
                enabled: !page.downloads.activity.length && page.selectedMaps.some(item => !item.backedUp)
                text: qsTr("Back up")
                onClicked: page.runBatch(MapDownloads.Backup)
            }
            QQC.Button {
                objectName: "batchRestoreMapsButton"
                visible: page.selectionMode
                enabled: !page.downloads.activity.length && page.selectedMaps.some(item => item.backedUp)
                text: qsTr("Restore")
                onClicked: page.runBatch(MapDownloads.Restore)
            }
            QQC.Button {
                objectName: "batchDeleteMapsButton"
                visible: page.selectionMode
                enabled: !page.downloads.activity.length && page.selectedMaps.length > 0
                text: qsTr("Delete")
                onClicked: confirmBatchDelete.open()
            }
        }
        Kirigami.InlineMessage {
            objectName: "offlineBatchResult"
            Layout.fillWidth: true
            visible: page.batchResult.length > 0
            text: page.batchResult
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            showCloseButton: true
            onVisibleChanged: if (!visible) page.batchResult = ""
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
            currentIndex: page.downloads.view
            spacing: 0
            padding: 0
            background: Rectangle { color: Kirigami.Theme.backgroundColor }

            CatalogTab {
                text: qsTr("Downloads")
                onClicked: page.selectView(MapDownloads.AllMaps)
            }
            CatalogTab {
                objectName: "localMapsTab"
                text: qsTr("Local")
                onClicked: page.selectView(MapDownloads.LocalMaps)
            }
            CatalogTab {
                objectName: "mapUpdatesTab"
                text: page.updatesTabLabel
                onClicked: page.selectView(MapDownloads.Updates)
            }
        }
    }

    component CatalogTab: QQC.TabButton {
        id: tab
        width: implicitWidth
        implicitWidth: Math.max(66, compactLabel.implicitWidth + 26)
        implicitHeight: 50

        contentItem: QQC.Label {
            id: compactLabel
            text: tab.text
            font.capitalization: Font.AllUppercase
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: tab.checked ? Kirigami.Theme.textColor : Qt.alpha(Kirigami.Theme.textColor, 0.65)
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }

        background: Rectangle {
            color: tab.down || tab.visualFocus ? Qt.alpha(Kirigami.Theme.textColor, 0.1) : "transparent"

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                visible: tab.checked
                color: Kirigami.Theme.backgroundColor.hslLightness < 0.5 ? "#398dff" : "#1267cd"
            }
        }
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
        modal: true
        title: qsTr("Delete selected maps?")
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: page.runBatch(MapDownloads.Delete)
        QQC.Label {
            text: qsTr("Permanently delete %n selected map(s)?", "", page.selectedMaps.length)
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

    QQC.Dialog {
        id: itemDetails
        objectName: "offlineMapDetailsDialog"
        property string archiveName: ""
        readonly property var details: {
            page.downloads.activity
            page.downloads.regionTitle
            return page.downloads.itemDetails(archiveName)
        }
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, page.height - 2 * Kirigami.Units.largeSpacing)
        modal: true
        title: details.title || qsTr("Map details")
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "offlineMapDetailsClose"
                text: qsTr("Close")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
        }
        contentItem: QQC.ScrollView {
            objectName: "offlineMapDetailsScroll"
            clip: true
            contentWidth: availableWidth
            implicitHeight: detailsBody.implicitHeight
            ColumnLayout {
                id: detailsBody
                width: parent.width
                QQC.Label { text: itemDetails.details.type || ""; Layout.fillWidth: true; wrapMode: Text.Wrap }
                QQC.Label {
                    objectName: "offlineMapDetailsDeprecated"
                    visible: !!itemDetails.details.deprecated
                    text: qsTr("This map is no longer supported.")
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    objectName: "offlineMapDetailsSource"
                    visible: !!itemDetails.details.sourceName
                    text: visible ? qsTr("Source: %1").arg(itemDetails.details.sourceName) : ""
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    objectName: "offlineMapDetailsDescription"
                    text: itemDetails.details.description || ""
                    visible: text.length > 0
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                QQC.Label {
                    text: qsTr("Download size: %1").arg(itemDetails.details.downloadSize || qsTr("Unknown"))
                    Layout.fillWidth: true
                }
                QQC.Label {
                    text: qsTr("Installed size: %1").arg(itemDetails.details.installedSize || qsTr("Unknown"))
                    Layout.fillWidth: true
                }
                QQC.Label {
                    objectName: "offlineMapDetailsDate"
                    readonly property var date: itemDetails.details.timestamp
                    visible: date instanceof Date && !isNaN(date.getTime())
                    text: visible ? qsTr("Map date: %1").arg(date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)) : ""
                    Layout.fillWidth: true
                }
                QQC.Label {
                    text: itemDetails.details.installed ? qsTr("Installed") : qsTr("Not installed")
                    Layout.fillWidth: true
                }
                Repeater {
                    model: itemDetails.details.descriptionLinks || []
                    delegate: QQC.Button {
                        required property var modelData
                        objectName: "offlineMapDescriptionLink"
                        Layout.fillWidth: true
                        text: modelData.label
                        onClicked: {
                            descriptionLink.catalogId = itemDetails.archiveName
                            descriptionLink.regionId = itemDetails.details.regionId
                            descriptionLink.destination = modelData.url
                            descriptionLink.open()
                        }
                    }
                }
                QQC.Button {
                    objectName: "offlineMapDetailsDownload"
                    visible: !!itemDetails.details.archiveName && !itemDetails.details.deprecated
                              && !(itemDetails.details.installed && !itemDetails.details.updateAvailable
                                   && !(itemDetails.details.fileName || "").toLowerCase().endsWith(".obf")
                                   && !(itemDetails.details.fileName || "").toLowerCase().endsWith(".tifsqlite"))
                    enabled: !page.downloads.activity.length
                    text: {
                        if (itemDetails.details.installed && !itemDetails.details.updateAvailable)
                            return qsTr("Open")
                        return itemDetails.details.downloadActionLabel
                            || (itemDetails.details.updateAvailable ? qsTr("Update") : qsTr("Download"))
                    }
                    onClicked: {
                        if (itemDetails.details.installed && !itemDetails.details.updateAvailable) {
                            if ((itemDetails.details.fileName || "").toLowerCase().endsWith(".tifsqlite"))
                                page.openWeather(itemDetails.details.localUrl)
                            else
                                page.openMap(itemDetails.details.localUrl)
                            itemDetails.close()
                        } else {
                            page.requestDownload(itemDetails.archiveName)
                            itemDetails.close()
                        }
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: descriptionLink
        objectName: "offlineMapDescriptionLinkConfirmation"
        property string catalogId
        property string regionId
        property string destination
        anchors.centerIn: QQC.Overlay.overlay
        width: itemDetails.width
        modal: true
        title: qsTr("Open external link?")
        onAccepted: {
            const details = page.downloads.itemDetails(catalogId)
            const links = details.descriptionLinks || []
            if (details.regionId !== regionId || !links.some(link => link.url === destination)) {
                itemDetails.close()
                page.batchResult = qsTr("This link is no longer available.")
            } else if (!Qt.openUrlExternally(destination)) {
                itemDetails.close()
                page.batchResult = qsTr("Could not open the link.")
            }
        }
        contentItem: QQC.Label {
            text: descriptionLink.destination
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "offlineMapDescriptionLinkCancel"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "offlineMapDescriptionLinkOpen"
                text: qsTr("Open link")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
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
                } else if (managing && page.selectionMode)
                    page.toggleSelection(fileName, backedUp)
                else if (installed && fileName.toLowerCase().endsWith(".obf"))
                    page.openMap(localUrl)
                else if (installed && fileName.toLowerCase().endsWith(".tifsqlite"))
                    page.openWeather(localUrl)
                else if (!installed && !managing)
                    page.requestDownload(archiveName)
            }

            contentItem: RowLayout {
                QQC.CheckBox {
                    objectName: "localMapSelection"
                    visible: row.managing && page.selectionMode
                    checked: page.selectedIndex(row.fileName, row.backedUp) >= 0
                    Accessible.name: qsTr("Select %1").arg(row.mapTitle)
                    onClicked: page.toggleSelection(row.fileName, row.backedUp)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.Button {
                        id: firstRunOpenMap
                        objectName: "openFirstRunLocalMap"
                        visible: page.firstRun && row.managing && row.installed && !page.selectionMode
                                 && row.fileName.toLowerCase().endsWith(".obf")
                        flat: true
                        text: qsTr("Open %1").arg(row.mapTitle)
                        onClicked: page.openMap(row.localUrl)
                    }
                    QQC.Label {
                        objectName: "offlineMapTitle"
                        Layout.fillWidth: true
                        visible: !firstRunOpenMap.visible
                        text: row.text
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
                        visible: row.liveAvailable && !page.selectionMode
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
                    visible: row.isRegion || (!row.managing && !row.updateAvailable)
                    text: row.isRegion ? "›" : row.installed
                          ? (!row.fileName.toLowerCase().endsWith(".obf") ? qsTr("Installed") : qsTr("Open"))
                          : qsTr("Download · %1").arg(row.sizeLabel)
                }
                QQC.Button {
                    objectName: "offlineMapDetailsButton"
                    visible: !row.managing && row.archiveName.length > 0
                    text: qsTr("Details")
                    Accessible.name: qsTr("Details for %1").arg(row.mapTitle)
                    onClicked: {
                        itemDetails.archiveName = row.archiveName
                        itemDetails.open()
                    }
                }
                QQC.Button {
                    objectName: "updateMapButton"
                    visible: row.updateAvailable && !page.selectionMode
                    enabled: !page.downloads.activity.length
                    text: row.sizeLabel.length ? qsTr("Update · %1").arg(row.sizeLabel) : qsTr("Update")
                    Accessible.name: qsTr("Update %1").arg(row.mapTitle)
                    Accessible.description: row.sizeLabel
                    onClicked: page.requestDownload(row.archiveName)
                }
                QQC.Button {
                    objectName: "backupRestoreMapButton"
                    visible: row.managing && !page.selectionMode
                    enabled: !page.downloads.activity.length
                    text: row.backedUp ? qsTr("Restore") : qsTr("Back up")
                    Accessible.name: row.backedUp ? qsTr("Restore %1").arg(row.mapTitle)
                                                  : qsTr("Back up %1").arg(row.mapTitle)
                    onClicked: page.downloads.changeLocalMap(row.fileName, row.backedUp,
                        row.backedUp ? MapDownloads.Restore : MapDownloads.Backup)
                }
                QQC.Button {
                    objectName: "deleteMapButton"
                    visible: row.managing && !page.selectionMode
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
