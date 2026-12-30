pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Item {
    id: chooser
    property color selectedColor
    property string title
    signal accepted()

    function open() {
        const overlay = QQC.Overlay.overlay
        if (overlay && (overlay.width < 650 || overlay.height < 500)) {
            red.value = Math.round(selectedColor.r * 255)
            green.value = Math.round(selectedColor.g * 255)
            blue.value = Math.round(selectedColor.b * 255)
            compact.open()
        } else {
            desktop.selectedColor = selectedColor
            desktop.open()
        }
    }

    ColorDialog {
        id: desktop
        title: chooser.title
        onAccepted: {
            chooser.selectedColor = selectedColor
            chooser.accepted()
        }
    }

    QQC.Dialog {
        id: compact
        objectName: "compactColorDialog"
        title: chooser.title
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                        Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
        standardButtons: QQC.DialogButtonBox.Ok | QQC.DialogButtonBox.Cancel
        onAccepted: {
            chooser.selectedColor = Qt.rgba(red.value / 255, green.value / 255, blue.value / 255,
                                            chooser.selectedColor.a)
            chooser.accepted()
        }
        contentItem: QQC.ScrollView {
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                Rectangle {
                    objectName: "compactColorPreview"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2
                    color: Qt.rgba(red.value / 255, green.value / 255, blue.value / 255,
                                   chooser.selectedColor.a)
                }
                RowLayout {
                    QQC.Label { text: qsTr("Red") }
                    QQC.Slider { id: red; objectName: "compactColorRed"; Accessible.name: qsTr("Red"); Layout.fillWidth: true; from: 0; to: 255; stepSize: 1 }
                    QQC.SpinBox { Accessible.name: qsTr("Red"); from: 0; to: 255; value: red.value; onValueModified: red.value = value }
                }
                RowLayout {
                    QQC.Label { text: qsTr("Green") }
                    QQC.Slider { id: green; objectName: "compactColorGreen"; Accessible.name: qsTr("Green"); Layout.fillWidth: true; from: 0; to: 255; stepSize: 1 }
                    QQC.SpinBox { Accessible.name: qsTr("Green"); from: 0; to: 255; value: green.value; onValueModified: green.value = value }
                }
                RowLayout {
                    QQC.Label { text: qsTr("Blue") }
                    QQC.Slider { id: blue; objectName: "compactColorBlue"; Accessible.name: qsTr("Blue"); Layout.fillWidth: true; from: 0; to: 255; stepSize: 1 }
                    QQC.SpinBox { Accessible.name: qsTr("Blue"); from: 0; to: 255; value: blue.value; onValueModified: blue.value = value }
                }
            }
        }
    }
}
