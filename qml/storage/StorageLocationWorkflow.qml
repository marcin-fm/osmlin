pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: workflow
    objectName: "storageLocationWorkflow"

    required property StorageLocation storage
    required property var pageStack
    required property bool backgroundBusy
    property bool restartForStorage: false

    signal storageClosed()
    signal restartRequested()
    signal messageRequested(string message)

    readonly property alias action: storageAction

    function requestRestart() {
        if (backgroundBusy) {
            messageRequested(qsTr("Stop navigation, recording and downloads before changing storage."))
            return false
        }
        restartForStorage = true
        restartRequested()
        return true
    }

    Kirigami.Action {
        id: storageAction
        objectName: "storageAction"
        text: qsTr("Data storage")
        icon.name: "drive-harddisk"
        visible: workflow.storage !== null
        onTriggered: workflow.pageStack.push(storagePage)
    }

    Component {
        id: storagePage
        StorageLocationPage {
            objectName: "storageLocationPage"
            storage: workflow.storage
            onRestartRequested: workflow.requestRestart()
            onCloseRequested: {
                workflow.pageStack.pop()
                workflow.storageClosed()
            }
        }
    }

}
