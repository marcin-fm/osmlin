import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    id: turn

    required property string code
    required property string instruction
    required property string accessibleName
    property string distance: ""
    property bool compact: false
    property bool repeatEnabled: false
    signal repeatRequested()
    readonly property string exitNumber: code.startsWith("RND") || code.startsWith("RNL") ? code.slice(4) : ""

    visible: code.length > 0
    Accessible.role: repeatEnabled ? Accessible.Button : Accessible.StaticText
    Accessible.name: accessibleName
    Accessible.onPressAction: if (repeatEnabled) repeatRequested()

    TapHandler {
        enabled: turn.repeatEnabled
        onTapped: turn.repeatRequested()
    }

    Item {
        Accessible.ignored: true
        Layout.preferredWidth: Kirigami.Units.gridUnit * (turn.compact ? 1.5 : 2.25)
        Layout.preferredHeight: width

        TurnArrow {
            anchors.fill: parent
            code: turn.code
        }

        QQC.Label {
            anchors.centerIn: parent
            visible: text.length > 0
            text: turn.exitNumber
            font.pixelSize: parent.height * 0.3
            font.bold: true
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0

        QQC.Label {
            Accessible.ignored: true
            Layout.fillWidth: true
            text: turn.distance
            visible: text.length > 0
            font.bold: true
        }
        QQC.Label {
            Accessible.ignored: true
            Layout.fillWidth: true
            text: turn.instruction
            wrapMode: Text.Wrap
        }
    }
}
