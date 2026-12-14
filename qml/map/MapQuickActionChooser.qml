pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

QQC.Dialog {
    id: dialog
    objectName: "mapQuickActionChooser"

    required property real windowWidth
    required property var choices
    property string actionId: ""
    signal optionChosen(string action, string option)

    anchors.centerIn: parent
    width: Math.min(windowWidth - 32, 400)
    modal: true
    standardButtons: QQC.Dialog.Cancel
    contentItem: ColumnLayout {
        Repeater {
            model: dialog.choices
            delegate: QQC.Button {
                required property var modelData
                Layout.fillWidth: true
                objectName: "mapQuickActionChoose-" + modelData.id
                text: modelData.name
                onClicked: {
                    const action = dialog.actionId
                    const option = modelData.id
                    dialog.close()
                    dialog.optionChosen(action, option)
                }
            }
        }
    }
}
