pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Window
import Osmlin

Item {
    id: dialogs

    required property ApplicationProfiles profiles
    required property Window fileDialogWindow
    signal notificationRequested(string message)

    function openImport() {
        profilePicker.open()
    }

    function openExport() {
        profileExport.openForActiveProfile()
    }

    FileDialog {
        id: profilePicker
        objectName: "profileBackupPicker"
        parentWindow: dialogs.fileDialogWindow
        title: qsTranslate("Main", "Import app profiles")
        nameFilters: [qsTranslate("Main", "OsmAnd backups (*.osf *.osf.zip)")]
        onAccepted: profileImportChoice.open()
    }

    ProfileImportChoice {
        id: profileImportChoice
        parent: dialogs.fileDialogWindow.contentItem
        windowWidth: dialogs.fileDialogWindow.width
        onCopiesRequested: {
            const error = dialogs.profiles.importProfiles(profilePicker.selectedFile)
            dialogs.notificationRequested(error || qsTranslate("Main", "App profiles imported."))
        }
        onSkipExistingRequested: {
            const error = dialogs.profiles.importProfilesSkippingConflicts(profilePicker.selectedFile)
            dialogs.notificationRequested(error
                || qsTranslate("Main", "App profiles imported; existing profiles skipped."))
        }
    }

    FileDialog {
        id: profileExport
        objectName: "profileBackupExport"
        parentWindow: dialogs.fileDialogWindow
        title: qsTranslate("Main", "Export current profile")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTranslate("Main", "OsmAnd backups (*.osf)")]
        defaultSuffix: "osf"

        function openForActiveProfile() {
            const active = dialogs.profiles?.active
            const label = dialogs.profiles?.profiles.find(profile => profile.id === active)?.label
                          ?? active ?? "profile"
            const folder = currentFolder.toString().replace(/\/$/, "")
            currentFile = folder + "/" + encodeURIComponent(label.replace(/[\\/]/g, "_")) + ".osf"
            open()
        }

        onAccepted: {
            const error = dialogs.profiles.exportProfile(selectedFile)
            dialogs.notificationRequested(error || qsTranslate("Main", "App profile saved."))
        }
    }
}
