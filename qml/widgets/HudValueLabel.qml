import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Label {
    required property var modelData
    objectName: "mapWidget-" + modelData.id
    Layout.alignment: Qt.AlignRight
    padding: Kirigami.Units.smallSpacing
    Accessible.name: qsTranslate("Main", "%1: %2").arg(modelData.label).arg(text)
    background: Rectangle {
        color: Kirigami.Theme.backgroundColor
        radius: Kirigami.Units.cornerRadius
    }
}
