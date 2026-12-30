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
    readonly property bool compact: parent.width < Kirigami.Units.gridUnit * 36
    readonly property bool hasSelection: settingsGroup.selected + placesGroup.selected + resourcesGroup.selected > 0
    readonly property var verticalScrollBar: contentItem.QQC.ScrollBar.vertical
    standardButtons: Kirigami.Dialog.NoButton
    closePolicy: QQC.Popup.CloseOnEscape
    padding: compact ? 0 : Kirigami.Units.largeSpacing
    preferredWidth: compact ? parent.width : Kirigami.Units.gridUnit * 22
    preferredHeight: compact ? parent.height : -1
    width: compact ? parent.width : implicitWidth
    height: compact ? parent.height : implicitHeight
    margins: compact ? 0 : -1
    y: compact ? 0 : Math.round((parent.height - height) / 2)
    property PlaceBackup backup
    property url externalFile
    property string externalName
    readonly property bool importingExternal: externalName.length > 0
    property bool firstRunRestorePending: false
    signal firstRunRestoreClosed
    // Cloud operations share the backend. Only display this dialog's own result.
    property string errorText
    property string resultText

    function openManual() {
        open()
    }

    function openForFirstRunRestore() {
        firstRunRestorePending = true
        open()
    }

    function openExternalBackup(file: url, name: string) {
        externalFile = file
        externalName = name
        open()
    }

    function clearFeedback() {
        errorText = ""
        resultText = ""
    }

    function importFile(file) {
        const imported = backup.importSelected(file, favorites.checked, tracks.checked,
                                               smartFolders.checked, profile.checked, history.checked,
                                               styles.checked, maps.checked, roads.checked, navigationHistory.checked)
        errorText = backup.error
        resultText = backup.result
        return imported
    }

    onExternalFileChanged: {
        if (externalFile.toString().length > 0)
            clearFeedback()
    }

    onAboutToShow: {
        clearFeedback()
        settingsGroup.expanded = !compact
        placesGroup.expanded = !compact
        resourcesGroup.expanded = !compact
        contentItem.contentItem.contentY = 0
    }

    onClosed: {
        externalFile = ""
        externalName = ""
        if (firstRunRestorePending) {
            firstRunRestorePending = false
            firstRunRestoreClosed()
        }
    }

    header: QQC.Pane {
        padding: Kirigami.Units.largeSpacing
        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC.ToolButton {
                objectName: "placeBackupDialogClose"
                icon.name: "window-close"
                Accessible.name: qsTr("Close")
                onClicked: dialog.close()
            }
            Kirigami.Heading {
                Layout.fillWidth: true
                level: 2
                text: dialog.title
                wrapMode: Text.Wrap
            }
        }
    }

    FileDialog {
        id: importPicker
        objectName: "importPlaceBackupPicker"
        title: qsTr("Import OsmAnd backup")
        nameFilters: [qsTr("OsmAnd backup (*.osf *.osf.zip)")]
        onAccepted: dialog.importFile(selectedFile)
    }

    FileDialog {
        id: exportPicker
        objectName: "exportPlaceBackupPicker"
        title: qsTr("Export OsmAnd backup")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "osf"
        nameFilters: [qsTr("OsmAnd backup (*.osf)")]
        onAccepted: {
            dialog.backup.exportSelected(selectedFile, favorites.checked, tracks.checked,
                                         smartFolders.checked, profile.checked, history.checked,
                                         styles.checked, maps.checked, roads.checked, navigationHistory.checked)
            dialog.errorText = dialog.backup.error
            dialog.resultText = dialog.backup.result
        }
    }

    component BackupCategory: QQC.CheckDelegate {
        property bool available: true
        activeFocusOnTab: true
        visible: available
        Layout.fillWidth: true
        implicitHeight: Math.max(implicitContentHeight + topPadding + bottomPadding,
                                 Kirigami.Units.gridUnit * 3)
        leftPadding: Kirigami.Units.largeSpacing * 2
        rightPadding: leftPadding
        icon.width: Kirigami.Units.gridUnit
        icon.height: Kirigami.Units.gridUnit
    }

    component BackupGroup: ColumnLayout {
        id: group
        required property string title
        required property string controlName
        required property list<BackupCategory> categories
        property bool expanded: false
        default property alias rows: entries.data
        readonly property var available: categories.filter(row => row.available)
        readonly property int selected: available.filter(row => row.checked).length
        Layout.fillWidth: true
        // The ScrollView overlays its vertical scrollbar on the content.
        // Keep both the heading and its selection target out of that lane.
        Layout.rightMargin: dialog.verticalScrollBar.visible ? dialog.verticalScrollBar.width : 0
        visible: available.length > 0
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            QQC.ItemDelegate {
                id: heading
                activeFocusOnTab: true
                objectName: group.controlName
                Layout.fillWidth: true
                implicitHeight: Kirigami.Units.gridUnit * 3.5
                leftPadding: Kirigami.Units.largeSpacing * 2
                spacing: Kirigami.Units.gridUnit
                text: group.title
                Accessible.description: group.expanded ? qsTr("Expanded") : qsTr("Collapsed")
                onClicked: group.expanded = !group.expanded

                background: Rectangle {
                    color: heading.down ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
                    border.width: heading.visualFocus ? 2 : 0
                    border.color: Kirigami.Theme.highlightColor
                }
                contentItem: RowLayout {
                    spacing: heading.spacing
                    Kirigami.Icon {
                        source: group.expanded ? "go-up" : "go-down"
                        Layout.preferredWidth: Kirigami.Units.gridUnit
                        Layout.preferredHeight: Layout.preferredWidth
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing
                        QQC.Label {
                            Layout.fillWidth: true
                            text: heading.text
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }
                        QQC.Label {
                            Layout.fillWidth: true
                            text: group.selected ? qsTr("%1/%2").arg(group.selected).arg(group.available.length) : qsTr("None")
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.72)
                        }
                    }
                }
            }
            QQC.CheckDelegate {
                activeFocusOnTab: true
                objectName: group.controlName + "Selection"
                Accessible.name: qsTr("Select all: %1").arg(group.title)
                Layout.minimumWidth: Kirigami.Units.gridUnit * 3
                Layout.minimumHeight: Kirigami.Units.gridUnit * 3
                leftPadding: Kirigami.Units.largeSpacing * 2
                rightPadding: leftPadding
                tristate: true
                checkState: group.selected === 0 ? Qt.Unchecked
                    : group.selected === group.available.length ? Qt.Checked : Qt.PartiallyChecked
                onClicked: {
                    const select = group.selected !== group.available.length
                    for (const row of group.available)
                        row.checked = select
                }
            }
        }
        Kirigami.Separator {
            Layout.fillWidth: true
            visible: group.expanded
        }
        ColumnLayout {
            id: entries
            Layout.fillWidth: true
            visible: group.expanded
            spacing: 0
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            objectName: "backupFileDescription"
            textFormat: Text.PlainText
            text: dialog.importingExternal
                ? qsTr("Choose what to import from %1. Importing keeps existing items.").arg(dialog.externalName)
                : qsTr("Back up your data in OsmAnd’s .osf format. Importing keeps existing items.")
            wrapMode: Text.Wrap
        }

        BackupGroup {
            id: settingsGroup
            title: qsTr("Settings")
            controlName: "backupSettingsGroup"
            categories: [profile, roads]

            BackupCategory {
                id: profile
                objectName: "backupProfile"
                available: dialog.backup?.supportsProfiles ?? false
                text: dialog.importingExternal ? qsTr("App profiles") : qsTr("App profiles (export the active profile)")
                icon.name: "user-identity"
            }
            BackupCategory {
                id: roads
                objectName: "backupAvoidedRoads"
                available: dialog.backup?.supportsAvoidedRoads ?? false
                text: qsTr("Avoided roads")
                icon.name: "dialog-warning"
            }
            QQC.Label {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                visible: roads.checked
                text: qsTr("Restore avoided roads separately from other categories. Unsupported profiles and directional restrictions are skipped.")
                wrapMode: Text.Wrap
            }
        }

        BackupGroup {
            id: placesGroup
            title: qsTr("My Places")
            controlName: "backupPlacesGroup"
            categories: [favorites, tracks, smartFolders, history, navigationHistory]

            BackupCategory {
                id: favorites
                objectName: "backupFavorites"
                text: qsTr("Favorites")
                icon.name: "bookmarks"
                checked: true
            }
            BackupCategory {
                id: tracks
                objectName: "backupTracks"
                text: qsTr("Tracks")
                icon.name: "draw-polyline"
                checked: true
            }
            BackupCategory {
                id: smartFolders
                objectName: "backupSmartFolders"
                text: qsTr("Smart folders")
                icon.name: "folder"
                checked: true
            }
            BackupCategory {
                id: history
                objectName: "backupSearchHistory"
                available: dialog.backup?.supportsSearchHistory ?? false
                text: qsTr("Search history")
                icon.name: "edit-find"
            }
            BackupCategory {
                id: navigationHistory
                objectName: "backupNavigationHistory"
                available: dialog.backup?.supportsNavigationHistory ?? false
                text: qsTr("Navigation history")
                icon.name: "route"
            }
        }

        BackupGroup {
            id: resourcesGroup
            title: qsTr("Resources")
            controlName: "backupResourcesGroup"
            categories: [styles, maps]

            BackupCategory {
                id: styles
                objectName: "backupStyles"
                available: dialog.backup?.supportsStyles ?? false
                text: qsTr("Custom map styles")
                icon.name: "draw-brush"
            }
            BackupCategory {
                id: maps
                objectName: "backupMaps"
                available: dialog.backup?.supportsMaps ?? false
                text: qsTr("Offline maps")
                icon.name: "map-flat"
            }
        }

        Kirigami.InlineMessage {
            objectName: "placeBackupError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: text.length > 0
            text: dialog.errorText
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        Kirigami.InlineMessage {
            objectName: "placeBackupResult"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Positive
            visible: text.length > 0
            text: dialog.resultText
        }
    }

    footer: QQC.Pane {
        padding: Kirigami.Units.largeSpacing
        contentItem: GridLayout {
            columns: dialog.importingExternal ? 1 : 2
            QQC.Button {
                Layout.fillWidth: true
                objectName: "importPlaceBackup"
                text: dialog.importingExternal ? qsTr("Import backup") : qsTr("Import backup…")
                enabled: dialog.hasSelection
                onClicked: {
                    if (!dialog.importingExternal) {
                        dialog.clearFeedback()
                        importPicker.open()
                    } else if (dialog.importFile(dialog.externalFile)) {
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
                highlighted: true
                enabled: dialog.hasSelection
                onClicked: {
                    dialog.clearFeedback()
                    exportPicker.open()
                }
            }
        }
    }
}
