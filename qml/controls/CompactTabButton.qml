import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.TabButton {
    id: tab

    property int labelPadding: 32
    property int minimumLabelWidth: 0

    width: implicitWidth
    implicitWidth: Math.max(minimumLabelWidth, label.implicitWidth + labelPadding)
    implicitHeight: 48

    contentItem: QQC.Label {
        id: label
        text: tab.text
        font.capitalization: Font.AllUppercase
        font.pixelSize: 13
        font.weight: Font.DemiBold
        color: tab.checked ? Kirigami.Theme.textColor : Qt.alpha(Kirigami.Theme.textColor, 0.65)
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        color: tab.down || tab.visualFocus ? Qt.alpha(Kirigami.Theme.textColor, 0.1) : "transparent"

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            visible: tab.checked
            color: Kirigami.Theme.backgroundColor.hslLightness < 0.5 ? "#398dff" : "#1267cd"
        }
    }
}
