import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.SwitchDelegate {
    id: control

    // Keep the track and thumb the same size in both states.
    indicator: Rectangle {
        id: track

        readonly property color outlineColor: control.checked || control.visualFocus
            ? control.Kirigami.Theme.highlightColor : Qt.alpha(control.Kirigami.Theme.textColor, 0.65)

        implicitWidth: Kirigami.Units.gridUnit * 2
        implicitHeight: Kirigami.Units.gridUnit
        x: control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: height / 2
        color: control.checked ? Qt.alpha(outlineColor, 0.3) : "transparent"
        border.color: outlineColor
        opacity: control.enabled ? 1 : 0.55
        Accessible.ignored: true

        Rectangle {
            objectName: "switchThumb"
            x: control.visualPosition * (track.width - width)
            width: track.height
            height: width
            radius: height / 2
            color: control.Kirigami.Theme.backgroundColor
            border.color: track.outlineColor
        }
    }
}
