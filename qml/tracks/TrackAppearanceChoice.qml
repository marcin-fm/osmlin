pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

QQC.ComboBox {
    id: control

    Layout.fillWidth: true
    textRole: "name"
    valueRole: "value"
    delegate: QQC.ItemDelegate {
        required property var modelData
        objectName: control.objectName + "-" + modelData.value
        width: control.width
        text: modelData.name
    }
}
