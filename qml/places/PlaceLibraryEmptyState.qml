pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: message

    required property string title
    required property string description

    signal importRequested()

    spacing: Kirigami.Units.smallSpacing * 2

    Kirigami.Icon {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: Kirigami.Units.gridUnit * 2
        Layout.bottomMargin: Kirigami.Units.largeSpacing
        Layout.preferredWidth: Kirigami.Units.iconSizes.huge
        Layout.preferredHeight: Kirigami.Units.iconSizes.huge
        source: "folder-open-symbolic"
        color: Kirigami.Theme.textColor
        opacity: 0.45
        Accessible.ignored: true
    }

    QQC.Label {
        Layout.fillWidth: true
        text: message.title
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        font.bold: true
    }

    QQC.Label {
        Layout.fillWidth: true
        text: message.description
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        opacity: 0.75
    }

    QQC.Button {
        objectName: "importEmptyPlaceLibrary"
        Layout.fillWidth: true
        Layout.minimumHeight: 40
        Layout.topMargin: Kirigami.Units.smallSpacing
        Layout.bottomMargin: Kirigami.Units.largeSpacing
        text: qsTr("Import")
        onClicked: message.importRequested()
    }
}
