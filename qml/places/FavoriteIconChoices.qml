pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

RowLayout {
    id: choices
    property string value
    property string objectPrefix
    signal selected(string icon)

    QQC.ButtonGroup { id: iconGroup }
    Repeater {
        model: [
            { value: "special_star", glyph: "★" },
            { value: "special_heart", glyph: "♥" }
        ]
        delegate: QQC.Button {
            required property var modelData
            readonly property string label: modelData.value === "special_star"
                ? qsTranslate("FavoritesPage", "Star") : qsTranslate("FavoritesPage", "Heart")
            objectName: choices.objectPrefix + "IconChoice-" + modelData.value
            Layout.fillWidth: true
            text: modelData.glyph + "  " + label
            checkable: true
            QQC.ButtonGroup.group: iconGroup
            checked: choices.value === modelData.value
            Accessible.name: label
            onClicked: choices.selected(modelData.value)
        }
    }
}
