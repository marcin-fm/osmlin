pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC

QQC.ComboBox {
    id: optionCombo
    required property string optionObjectNamePrefix
    required property string optionObjectNameRole
    property bool highlightCurrent: true

    delegate: QQC.ItemDelegate {
        required property int index
        required property var modelData
        objectName: optionCombo.optionObjectNamePrefix + modelData[optionCombo.optionObjectNameRole]
        width: optionCombo.width
        text: modelData[optionCombo.textRole]
        highlighted: optionCombo.highlightCurrent && optionCombo.highlightedIndex === index
    }
}
