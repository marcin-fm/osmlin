pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: picker
    objectName: "mapFilePicker"

    required property MapView mapView
    required property var downloads

    property alias action: openMapsAction

    function acceptSelectedMaps(selectedFiles) {
        const installed = picker.downloads ? picker.downloads.installedMaps() : []
        picker.mapView.openMaps(selectedFiles.concat(installed))
    }

    Kirigami.Action {
        id: openMapsAction
        objectName: "openMapsAction"
        text: qsTranslate("Main", "Open maps…")
        icon.name: "document-open"
        shortcut: StandardKey.Open
        onTriggered: mapPicker.open()
    }

    FileDialog {
        id: mapPicker
        objectName: "mapFileDialog"

        title: qsTranslate("Main", "Open offline maps")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTranslate("Main", "OsmAnd maps (*.obf)")]
        onAccepted: picker.acceptSelectedMaps(selectedFiles)
    }
}
