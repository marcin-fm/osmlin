pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: navigation

    required property PlaceBackup placeBackup
    required property CloudBackup cloudBackup
    required property var layers
    required property var overlay
    required property bool drawerIsMenu
    required property url backupIcon

    readonly property alias placeBackupAction: localAction
    readonly property alias cloudBackupAction: cloudAction
    signal fileRestoreClosed()
    signal cloudRestoreClosed()

    function openExternalBackup(file, name) {
        localDialog.openExternalBackup(file, name)
    }

    function openFileRestore() {
        localDialog.openForFirstRunRestore()
    }

    function openCloudRestore() {
        layers.push(cloudPage)
    }

    Kirigami.Action {
        id: localAction
        objectName: "placeBackupAction"
        text: qsTranslate("Main", "Backup and restore")
        icon.name: navigation.drawerIsMenu ? "document-export" : ""
        icon.source: navigation.backupIcon
        visible: navigation.placeBackup !== null
        onTriggered: localDialog.openManual()
    }

    PlaceBackupDialog {
        id: localDialog
        parent: navigation.overlay
        backup: navigation.placeBackup
        onFirstRunRestoreClosed: navigation.fileRestoreClosed()
    }

    Kirigami.Action {
        id: cloudAction
        objectName: "cloudBackupAction"
        text: qsTranslate("Main", "OsmAnd Cloud")
        icon.name: "folder-cloud"
        visible: navigation.cloudBackup !== null
        onTriggered: navigation.openCloudRestore()
    }

    Component {
        id: cloudPage
        CloudBackupPage {
            backup: navigation.cloudBackup
            onCloseRequested: {
                navigation.layers.pop()
                navigation.cloudRestoreClosed()
            }
        }
    }
}
