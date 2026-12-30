pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    id: choices
    property string value
    property string objectPrefix
    required property var favorites
    readonly property color selectedColor: favorites ? favorites.appearanceColor(value, "transparent") : "transparent"
    signal selected(string color)

    QQC.ButtonGroup { id: colorGroup }
    Repeater {
        model: ["#d00d0d", "#ff5425", "#eecc22", "#87e030", "#00862a", "#00ffff"]
        delegate: QQC.ToolButton {
            id: swatch
            required property string modelData
            required property int index
            objectName: choices.objectPrefix + "ColorChoice-" + index
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            checkable: true
            QQC.ButtonGroup.group: colorGroup
            checked: choices.selectedColor == Qt.color(modelData)
            Accessible.name: qsTranslate("FavoritesPage", "Set favorite color to %1").arg(modelData)
            onClicked: choices.selected(modelData)
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height, 32)
                    height: width
                    radius: width / 2
                    color: swatch.modelData
                    border.width: swatch.checked ? 2 : 0
                    border.color: Kirigami.Theme.textColor
                }
            }
        }
    }
}
