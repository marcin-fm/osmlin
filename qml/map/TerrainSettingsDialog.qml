pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: terrainSettings
    required property MapView mapView
    property MapDownloads downloads
    required property real pageWidth
    required property real pageHeight
    objectName: "terrainSettings"
    property bool invalidFiles: false
    title: qsTranslate("ConfigureMapPage", "Terrain overlay")
    onAboutToShow: terrainSettings.mapView.refreshTerrainPalettes()
    function currentPreview() {
        return terrainSettings.mapView.terrainPreviewActive(terrainAppearance.token)
    }
    onAboutToHide: {
        finishPicker(terrainPickerDialog, true)
        terrainAppearance.reject()
    }
    Connections {
        target: terrainSettings.mapView
        function onTerrainPreviewInvalidated() {
            terrainAppearance.reject()
        }
    }
    modal: true
    standardButtons: QQC.Dialog.Close
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(terrainSettings.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
    contentItem: QQC.ScrollView {
      id: terrainScroll
      objectName: "terrainSettingsScroll"
      contentWidth: availableWidth
      implicitHeight: terrainContent.implicitHeight
      clip: true
      ColumnLayout {
        id: terrainContent
        width: terrainScroll.availableWidth
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: terrainSettings.mapView.terrainFiles.length
                ? qsTranslate("ConfigureMapPage", "Elevation files: %1").arg(terrainSettings.mapView.terrainFiles.length)
                : qsTranslate("ConfigureMapPage", "Choose one or more Web Mercator (EPSG:3857) elevation GeoTIFFs.")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: terrainSettings.invalidFiles
            wrapMode: Text.Wrap
            text: qsTranslate("ConfigureMapPage", "Could not open the selected files as Web Mercator elevation GeoTIFFs.")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: terrainSettings.mapView.terrainMode !== MapView.NoTerrain && terrainSettings.mapView.terrainFiles.length === 0
            wrapMode: Text.Wrap
            text: qsTranslate("ConfigureMapPage", "Terrain data is unavailable. Choose elevation files to display the overlay.")
        }
        RowLayout {
            QQC.Button {
                objectName: "chooseTerrainFiles"
                text: qsTranslate("ConfigureMapPage", "Choose files")
                onClicked: {
                    if (!terrainSettings.opened || terrainSettings.terrainPickerDialog)
                        return
                    const picker = terrainPicker.createObject(terrainSettings)
                    terrainSettings.terrainPickerDialog = picker
                    picker.open()
                }
            }
            QQC.Button {
                text: qsTranslate("ConfigureMapPage", "Remove files")
                enabled: terrainSettings.mapView.terrainFiles.length > 0
                onClicked: {
                    terrainSettings.mapView.setTerrainFiles([])
                    terrainSettings.invalidFiles = false
                }
            }
        }
        QQC.Button {
            objectName: "useDownloadedElevationFiles"
            text: qsTranslate("ConfigureMapPage", "Use downloaded elevation files")
            enabled: terrainSettings.visible && terrainSettings.downloads && terrainSettings.downloads.installedElevationFiles().length > 0
            onClicked: terrainSettings.invalidFiles = !terrainSettings.mapView.setTerrainFiles(terrainSettings.downloads.installedElevationFiles())
        }
        MapOptionComboBox {
            id: terrainMode
            objectName: "terrainMode"
            optionObjectNamePrefix: "terrainMode"
            optionObjectNameRole: "mode"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("ConfigureMapPage", "Terrain mode")
            textRole: "name"
            valueRole: "mode"
            model: [
                { name: qsTranslate("ConfigureMapPage", "Off"), mode: MapView.NoTerrain },
                { name: qsTranslate("ConfigureMapPage", "Hillshade"), mode: MapView.Hillshade },
                { name: qsTranslate("ConfigureMapPage", "Slope"), mode: MapView.Slope },
                { name: qsTranslate("ConfigureMapPage", "Altitude"), mode: MapView.Altitude }
            ]
            currentValue: terrainSettings.mapView.terrainMode
            onActivated: terrainSettings.mapView.terrainMode = currentValue
        }
        QQC.Button {
            objectName: "terrainAppearance"
            Layout.fillWidth: true
            enabled: terrainSettings.mapView.terrainMode !== MapView.NoTerrain
            text: qsTranslate("ConfigureMapPage", "Adjust palette, opacity and zoom")
            onClicked: {
                if (!terrainAppearance.visible) {
                    terrainAppearance.token = terrainSettings.mapView.beginTerrainPreview()
                    if (terrainSettings.currentPreview())
                        terrainAppearance.open()
                }
            }
        }
      }
    }

    property FileDialog terrainPickerDialog: null
    function acceptFiles(picker, files) {
        if (finishPicker(picker, false) && opened)
            invalidFiles = !mapView.setTerrainFiles(files)
    }
    function finishPicker(picker, cancel) {
        if (!picker || picker !== terrainPickerDialog)
            return false
        terrainPickerDialog = null
        if (cancel)
            picker.close()
        picker.destroy()
        return true
    }
    Component {
        id: terrainPicker
        FileDialog {
            id: request
            title: qsTranslate("ConfigureMapPage", "Choose elevation GeoTIFFs")
            fileMode: FileDialog.OpenFiles
            nameFilters: [qsTranslate("ConfigureMapPage", "GeoTIFF files (*.tif *.tiff)")]
            onRejected: terrainSettings.finishPicker(request, false)
            onAccepted: terrainSettings.acceptFiles(request, selectedFiles)
        }
    }

    property QQC.Dialog terrainAppearanceDialog: QQC.Dialog {
        id: terrainAppearance
        parent: terrainSettings.parent
        objectName: "terrainAppearanceDialog"
        title: qsTranslate("ConfigureMapPage", "Terrain appearance")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(terrainSettings.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        standardButtons: QQC.Dialog.Apply | QQC.Dialog.Cancel
        property int token: 0
        function finish(apply) {
            const request = token
            token = 0
            if (request && terrainSettings.mapView)
                terrainSettings.mapView.finishTerrainPreview(request, apply)
        }
        onApplied: { finish(true); close() }
        onAboutToHide: {
            finish(false)
            terrainPalette.popup.close()
            terrainPaletteEditor.reject()
        }
        Component.onDestruction: finish(false)
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                visible: terrainSettings.mapView.requestedTerrainPalette !== "" && terrainSettings.mapView.terrainPalette === ""
                wrapMode: Text.Wrap
                text: qsTranslate("ConfigureMapPage", "The selected palette is unavailable. The default palette is shown.")
            }
            MapOptionComboBox {
                id: terrainPalette
                objectName: "terrainPalette"
                optionObjectNamePrefix: "terrainPaletteOption"
                optionObjectNameRole: "key"
                Layout.fillWidth: true
                visible: count > 1
                Accessible.name: qsTranslate("ConfigureMapPage", "Terrain palette")
                textRole: "name"
                valueRole: "key"
                model: terrainSettings.mapView.terrainPalettes
                currentValue: terrainSettings.mapView.terrainPalette
                onActivated: if (terrainSettings.currentPreview()) terrainSettings.mapView.terrainPalette = currentValue
            }
            QQC.Button {
                objectName: "editTerrainPalette"
                text: qsTranslate("ConfigureMapPage", "Edit palette")
                visible: terrainSettings.mapView.terrainPalette !== ""
                onClicked: if (terrainSettings.currentPreview()) terrainPaletteEditor.open()
            }
            RowLayout {
                enabled: terrainSettings.mapView.terrainMode !== MapView.NoTerrain
                QQC.Label { text: qsTranslate("ConfigureMapPage", "Opacity") }
                QQC.Slider {
                    objectName: "terrainOpacity"
                    Layout.fillWidth: true
                    Accessible.name: qsTranslate("ConfigureMapPage", "Terrain opacity")
                    from: 0
                    to: 100
                    stepSize: 1
                    value: terrainSettings.mapView.terrainOpacity
                    onMoved: if (terrainSettings.currentPreview()) terrainSettings.mapView.terrainOpacity = value
                }
                QQC.Label { text: qsTranslate("ConfigureMapPage", "%1%").arg(terrainSettings.mapView.terrainOpacity) }
            }
            RowLayout {
                enabled: terrainSettings.mapView.terrainMode !== MapView.NoTerrain
                QQC.Label { text: qsTranslate("ConfigureMapPage", "Zoom") }
                QQC.SpinBox {
                    objectName: "terrainMinimumZoom"
                    Accessible.name: qsTranslate("ConfigureMapPage", "Minimum terrain zoom")
                    from: 4
                    to: terrainSettings.mapView.terrainMaximumZoom
                    value: terrainSettings.mapView.terrainMinimumZoom
                    onValueModified: if (terrainSettings.currentPreview()) terrainSettings.mapView.terrainMinimumZoom = value
                }
                QQC.Label { text: qsTranslate("ConfigureMapPage", "to") }
                QQC.SpinBox {
                    objectName: "terrainMaximumZoom"
                    Accessible.name: qsTranslate("ConfigureMapPage", "Maximum terrain zoom")
                    from: terrainSettings.mapView.terrainMinimumZoom
                    to: 19
                    value: terrainSettings.mapView.terrainMaximumZoom
                    onValueModified: if (terrainSettings.currentPreview()) terrainSettings.mapView.terrainMaximumZoom = value
                }
            }
        }
    }

    property QQC.Dialog terrainPaletteEditorDialog: QQC.Dialog {
        id: terrainPaletteEditor
        parent: terrainSettings.parent
        objectName: "terrainPaletteEditor"
        title: qsTranslate("ConfigureMapPage", "Edit terrain palette")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(terrainSettings.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(terrainSettings.pageHeight - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 27)
        property bool secondary: false
        property int request: 0
        onAboutToShow: {
            request = terrainAppearance.token
            secondary = false
            paletteText.text = terrainSettings.mapView.terrainPaletteText(false)
            paletteError.visible = false
        }
        onAboutToHide: request = 0
        footer: QQC.DialogButtonBox {
            QQC.Button {
                text: qsTranslate("ConfigureMapPage", "Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: terrainPaletteEditor.close()
            }
            QQC.Button {
                objectName: "saveTerrainPalette"
                text: qsTranslate("ConfigureMapPage", "Save")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                onClicked: {
                    if (!terrainSettings.mapView.terrainPreviewActive(terrainPaletteEditor.request))
                        return
                    if (terrainSettings.mapView.saveTerrainPaletteText(paletteText.text, terrainPaletteEditor.secondary))
                        terrainPaletteEditor.close()
                    else {
                        paletteError.text = qsTranslate("ConfigureMapPage", "Could not save the palette. Check the values and file permissions.")
                        paletteError.visible = true
                    }
                }
            }
        }
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTranslate("ConfigureMapPage", "One value and RGB or RGBA components per line. Comments begin with #.")
            }
            QQC.ComboBox {
                visible: terrainSettings.mapView.terrainMode === MapView.Hillshade
                model: [qsTranslate("ConfigureMapPage", "Hillshade"), qsTranslate("ConfigureMapPage", "Hillshade color")]
                onActivated: {
                    if (paletteText.text !== terrainSettings.mapView.terrainPaletteText(terrainPaletteEditor.secondary)) {
                        paletteError.text = qsTranslate("ConfigureMapPage", "Save or cancel before changing the palette file.")
                        paletteError.visible = true
                        currentIndex = terrainPaletteEditor.secondary ? 1 : 0
                        return
                    }
                    terrainPaletteEditor.secondary = currentIndex === 1
                    paletteText.text = terrainSettings.mapView.terrainPaletteText(terrainPaletteEditor.secondary)
                    paletteError.visible = false
                }
            }
            QQC.Label {
                id: paletteError
                objectName: "terrainPaletteError"
                visible: false
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTranslate("ConfigureMapPage", "Could not save the palette. Check the values and file permissions.")
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                QQC.TextArea {
                    id: paletteText
                    objectName: "terrainPaletteText"
                    selectByMouse: true
                    wrapMode: TextEdit.NoWrap
                }
            }
        }
    }
}
