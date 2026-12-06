pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.Dialog {
    id: dialog
    objectName: "placeBackupDialog"
    title: qsTr("Backup and restore")
    standardButtons: Kirigami.Dialog.Close
    closePolicy: QQC.Popup.CloseOnEscape
    padding: Kirigami.Units.largeSpacing
    preferredWidth: Kirigami.Units.gridUnit * 22
    property PlaceBackup backup
    property url externalFile
    property string externalName
    readonly property bool importingExternal: externalName.length > 0

    onClosed: {
        externalFile = ""
        externalName = ""
    }

    FileDialog {
        id: importPicker
        objectName: "importPlaceBackupPicker"
        title: qsTr("Import OsmAnd backup")
        nameFilters: [qsTr("OsmAnd backup (*.osf *.osf.zip)")]
        onAccepted: dialog.backup.importSelected(selectedFile, favorites.checked, tracks.checked,
                                                smartFolders.checked, profile.checked, history.checked, styles.checked, maps.checked, roads.checked, navigationHistory.checked)
    }

    FileDialog {
        id: exportPicker
        objectName: "exportPlaceBackupPicker"
        title: qsTr("Export OsmAnd backup")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "osf"
        nameFilters: [qsTr("OsmAnd backup (*.osf)")]
        onAccepted: dialog.backup.exportSelected(selectedFile, favorites.checked, tracks.checked,
                                                 smartFolders.checked, profile.checked, history.checked, styles.checked, maps.checked, roads.checked, navigationHistory.checked)
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            objectName: "backupFileDescription"
            textFormat: Text.PlainText
            text: dialog.importingExternal
                ? qsTr("Choose what to import from %1. Importing keeps existing items.").arg(dialog.externalName)
                : qsTr("Back up your data in OsmAnd’s .osf format. Importing keeps existing items.")
            wrapMode: Text.Wrap
        }

        QQC.Label {
            text: qsTr("Categories")
        }

        QQC.CheckBox {
            id: favorites
            objectName: "backupFavorites"
            text: qsTr("Favorites")
            checked: true
        }
        QQC.CheckBox {
            id: tracks
            objectName: "backupTracks"
            text: qsTr("Tracks")
            checked: true
        }
        QQC.CheckBox {
            id: smartFolders
            objectName: "backupSmartFolders"
            text: qsTr("Smart folders")
            checked: true
        }
        QQC.CheckBox {
            id: roads
            objectName: "backupAvoidedRoads"
            visible: dialog.backup?.supportsAvoidedRoads ?? false
            text: qsTr("Avoided roads")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: roads.checked
            text: qsTr("Restore avoided roads separately from other categories. Unsupported profiles and directional restrictions are skipped.")
            wrapMode: Text.Wrap
        }
        QQC.CheckBox {
            id: history
            objectName: "backupSearchHistory"
            visible: dialog.backup?.supportsSearchHistory ?? false
            text: qsTr("Search history")
        }
        QQC.CheckBox {
            id: navigationHistory
            objectName: "backupNavigationHistory"
            visible: dialog.backup?.supportsNavigationHistory ?? false
            text: qsTr("Navigation history")
        }
        QQC.CheckBox {
            id: styles
            objectName: "backupStyles"
            visible: dialog.backup?.supportsStyles ?? false
            text: qsTr("Custom map styles")
        }
        QQC.CheckBox {
            id: maps
            objectName: "backupMaps"
            visible: dialog.backup?.supportsMaps ?? false
            text: qsTr("Offline maps")
        }
        QQC.CheckBox {
            id: profile
            objectName: "backupProfile"
            visible: dialog.backup?.supportsProfiles ?? false
            text: dialog.importingExternal ? qsTr("App profiles") : qsTr("App profiles (export the active profile)")
        }

        QQC.Button {
            Layout.fillWidth: true
            objectName: "importPlaceBackup"
            text: dialog.importingExternal ? qsTr("Import backup") : qsTr("Import backup…")
            icon.name: "document-open"
            enabled: favorites.checked || tracks.checked || smartFolders.checked || profile.checked || history.checked || styles.checked || maps.checked || roads.checked || navigationHistory.checked
            onClicked: {
                if (!dialog.importingExternal) {
                    importPicker.open()
                } else if (dialog.backup.importSelected(dialog.externalFile, favorites.checked, tracks.checked,
                                                        smartFolders.checked, profile.checked, history.checked, styles.checked, maps.checked, roads.checked, navigationHistory.checked)) {
                    dialog.externalFile = ""
                    dialog.externalName = ""
                }
            }
        }

        QQC.Button {
            Layout.fillWidth: true
            objectName: "exportPlaceBackup"
            visible: !dialog.importingExternal
            text: qsTr("Export backup…")
            icon.name: "document-save"
            enabled: favorites.checked || tracks.checked || smartFolders.checked || profile.checked || history.checked || styles.checked || maps.checked || roads.checked || navigationHistory.checked
            onClicked: exportPicker.open()
        }

        Kirigami.InlineMessage {
            objectName: "placeBackupError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: text.length > 0
            text: dialog.backup?.error ?? ""
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            type: Kirigami.MessageType.Positive
            visible: text.length > 0
            text: dialog.backup?.result ?? ""
        }
    }
}
