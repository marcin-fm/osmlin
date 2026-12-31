pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QtObject {
    id: chooser
    required property MapView mapView
    property MapDownloads downloads
    property OnlineRasterSources onlineRasterSources
    required property real pageWidth
    required property real pageHeight
    required property real dialogWidth
    required property Item popupParent

    component ScopeLabel: QQC.Label {
        objectName: "rasterSelectionScope"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTranslate("ConfigureMapPage", "Selection applies to all profiles.")
    }

    property int selectionGeneration: 0
    property var activePicker: null
    function chooseLocal(role) { selectionGeneration++; rasterSourceDialog.choose(role) }
    function chooseOnline(role) { selectionGeneration++; onlineSourcesDialog.choose(role) }
    function cancelPicker() {
        selectionGeneration++
        if (activePicker) {
            const picker = activePicker
            picker.close()
            if (activePicker === picker)
                finishPicker(picker)
        }
    }
    function cancelSelection() {
        cancelPicker()
        rasterSourceDialog.reject()
        onlineSourcesDialog.reject()
    }
    function openPicker(component) {
        if (activePicker)
            return
        const picker = component.createObject(chooser, { generation: selectionGeneration })
        activePicker = picker
        picker.open()
    }
    function finishPicker(picker) {
        if (picker.finished)
            return
        picker.finished = true
        if (activePicker === picker)
            activePicker = null
        picker.destroy()
    }

    function activate(role, source) {
        if (role === MapView.BaseRaster)
            mapView.mapSource = source
        else if (role === MapView.OverlayRaster)
            mapView.rasterOverlay = true
        else
            mapView.rasterUnderlay = true
    }

    property Component filePicker: Component { FileDialog {
        id: fileDialog
        property int generation
        property bool finished: false
        objectName: "rasterDatabasePicker"
        title: qsTranslate("ConfigureMapPage", "Choose an OsmAnd raster database")
        nameFilters: [qsTranslate("ConfigureMapPage", "OsmAnd raster databases (*.sqlitedb)")]
        onAccepted: { rasterSourceDialog.useSourceForRequest(selectedFile, generation); chooser.finishPicker(fileDialog) }
        onRejected: chooser.finishPicker(fileDialog)
    } }

    property Component folderPicker: Component { FolderDialog {
        id: folderDialog
        property int generation
        property bool finished: false
        objectName: "rasterFolderPicker"
        title: qsTranslate("ConfigureMapPage", "Choose a folder containing downloaded tiles")
        onAccepted: { rasterSourceDialog.useSourceForRequest(selectedFolder, generation); chooser.finishPicker(folderDialog) }
        onRejected: chooser.finishPicker(folderDialog)
    } }

    property QQC.Dialog localDialog: QQC.Dialog {
        id: rasterSourceDialog
        objectName: "rasterSourceDialog"
        onAboutToHide: chooser.cancelPicker()
        property int role: MapView.BaseRaster
        property string sourceError
        property var downloadedSources: []

        function choose(role) {
            rasterSourceDialog.role = role
            sourceError = ""
            downloadedSources = (chooser.downloads ? chooser.downloads.installedRasterSources() : [])
                .concat(chooser.mapView.pluginRasterSources())
            open()
        }

        function useSource(url) {
            useSourceForRequest(url, chooser.selectionGeneration)
        }
        function useSourceForRequest(url, generation) {
            if (generation !== chooser.selectionGeneration)
                return
            if (!chooser.mapView.setLocalRasterSource(role, url)) {
                sourceError = qsTranslate("ConfigureMapPage", "No readable OsmAnd tiles were found in this source.")
                return
            }
            chooser.activate(role, url ? MapView.LocalRaster : MapView.OsmAndHd)
            accept()
        }

        title: role === MapView.BaseRaster ? qsTranslate("ConfigureMapPage", "Raster map source")
            : role === MapView.OverlayRaster ? qsTranslate("ConfigureMapPage", "Overlay source") : qsTranslate("ConfigureMapPage", "Underlay source")
        modal: true
        parent: chooser.popupParent
        anchors.centerIn: QQC.Overlay.overlay
        margins: Kirigami.Units.largeSpacing
        width: chooser.dialogWidth
        height: Math.min(implicitHeight, (QQC.Overlay.overlay?.height ?? chooser.pageHeight) - 2 * margins)
        standardButtons: QQC.Dialog.Cancel
        contentItem: QQC.ScrollView {
            implicitHeight: sourceColumn.implicitHeight
            contentWidth: availableWidth
            ColumnLayout {
            id: sourceColumn
            width: parent.width
            ScopeLabel { Layout.leftMargin: Kirigami.Units.largeSpacing }
            Repeater {
                model: rasterSourceDialog.downloadedSources
                QQC.Button {
                    required property var modelData
                    objectName: "downloadedRasterSource"
                    Layout.fillWidth: true
                    text: modelData.title
                    onClicked: rasterSourceDialog.useSource(modelData.url)
                }
            }
            QQC.Button {
                objectName: "chooseRasterDatabase"
                Layout.fillWidth: true
                text: qsTranslate("ConfigureMapPage", "Open OsmAnd raster database…")
                onClicked: chooser.openPicker(chooser.filePicker)
            }
            QQC.Button {
                objectName: "chooseRasterFolder"
                Layout.fillWidth: true
                text: qsTranslate("ConfigureMapPage", "Open tile folder…")
                onClicked: chooser.openPicker(chooser.folderPicker)
            }
            QQC.Button {
                objectName: "resetRasterSource"
                Layout.fillWidth: true
                text: qsTranslate("ConfigureMapPage", "Use OsmAnd HD (online)")
                onClicked: rasterSourceDialog.useSource("")
            }
            QQC.Button {
                objectName: "browseOnlineRaster"
                Layout.fillWidth: true
                visible: chooser.onlineRasterSources !== null
                text: qsTranslate("ConfigureMapPage", "Online map sources…")
                onClicked: {
                    rasterSourceDialog.close()
                    onlineSourcesDialog.choose(rasterSourceDialog.role)
                }
            }
            QQC.Label {
                objectName: "rasterSourceError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: rasterSourceDialog.sourceError
                wrapMode: Text.Wrap
            }
            }
        }
    }

    property QQC.Dialog onlineDialog: QQC.Dialog {
        id: onlineSourcesDialog
        objectName: "onlineSourcesDialog"
        property int role: MapView.BaseRaster
        property bool requested: false

        function choose(role) {
            onlineSourcesDialog.role = role
            open()
            if (!requested) {
                requested = true
                chooser.onlineRasterSources.refresh()
            }
        }

        function select(name) {
            if (!chooser.onlineRasterSources.install(name)
                    || !chooser.mapView.setOnlineRasterSource(role, chooser.onlineRasterSources, name))
                return
            chooser.activate(role, MapView.OnlineRaster)
            accept()
        }

        title: qsTranslate("ConfigureMapPage", "Online map sources")
        modal: true
        parent: chooser.popupParent
        anchors.centerIn: QQC.Overlay.overlay
        margins: Kirigami.Units.largeSpacing
        width: Math.min(chooser.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        height: Math.min((QQC.Overlay.overlay?.height ?? chooser.pageHeight) - 2 * margins,
                         Kirigami.Units.gridUnit * 30)
        padding: Kirigami.Units.largeSpacing
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            ScopeLabel { }
            RowLayout {
                QQC.Button {
                    objectName: "refreshOnlineRaster"
                    text: qsTranslate("ConfigureMapPage", "Refresh sources")
                    enabled: chooser.onlineRasterSources && !chooser.onlineRasterSources.loading
                    onClicked: chooser.onlineRasterSources.refresh()
                }
                QQC.BusyIndicator {
                    visible: running
                    running: onlineSourcesDialog.visible && !!chooser.onlineRasterSources && chooser.onlineRasterSources.loading
                }
            }
            QQC.Label {
                objectName: "onlineRasterError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: chooser.onlineRasterSources ? chooser.onlineRasterSources.error : ""
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: onlineSourcesDialog.visible ? chooser.onlineRasterSources : null
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
                delegate: QQC.ItemDelegate {
                    required property string sourceName
                    required property string sourceId
                    required property bool installed
                    objectName: "onlineRasterSource-" + sourceId
                    width: ListView.view.width
                    text: installed ? sourceName : qsTranslate("ConfigureMapPage", "Install %1").arg(sourceName)
                    onClicked: onlineSourcesDialog.select(sourceId)
                }
            }
        }
    }

}
