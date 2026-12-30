import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

Kirigami.SearchField {
    id: root

    signal clearedByAction()

    rightActions: []
    rightPadding: root.LayoutMirroring.enabled ? Kirigami.Units.iconSizes.sizeForLabels + Kirigami.Units.smallSpacing * 3
                                 : (clearButton.visible ? clearButton.width : 0) + Kirigami.Units.smallSpacing
    leftPadding: root.LayoutMirroring.enabled ? (clearButton.visible ? clearButton.width : 0) + Kirigami.Units.smallSpacing
                                : Kirigami.Units.iconSizes.sizeForLabels + Kirigami.Units.smallSpacing * 3

    // The clear button appears immediately, so its text inset must not animate.
    Behavior on leftPadding { enabled: false }
    Behavior on rightPadding { enabled: false }

    QQC.ToolButton {
        id: clearButton
        objectName: "clearSearchAction"
        anchors.right: root.mirrored ? undefined : parent.right
        anchors.left: root.mirrored ? parent.left : undefined
        anchors.verticalCenter: parent.verticalCenter
        height: parent.height
        width: Math.max(height, Kirigami.Units.gridUnit * 2)
        visible: root.text.length > 0
        text: qsTr("Clear search")
        display: QQC.AbstractButton.IconOnly
        contentItem: Canvas {
            id: clearIcon
            implicitWidth: Kirigami.Units.iconSizes.smallMedium
            implicitHeight: implicitWidth
            readonly property color foreground: Kirigami.Theme.textColor
            onForegroundChanged: requestPaint()
            Connections {
                target: root
                function onMirroredChanged() { clearIcon.requestPaint() }
            }
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const scale = Math.min(width, height) / 24
                ctx.translate((width - 24 * scale) / 2, (height - 24 * scale) / 2)
                ctx.scale(scale, scale)
                if (root.mirrored) {
                    ctx.translate(24, 0)
                    ctx.scale(-1, 1)
                }
                ctx.strokeStyle = foreground
                ctx.lineWidth = 2
                ctx.lineCap = "round"
                ctx.lineJoin = "round"
                ctx.beginPath()
                ctx.moveTo(9, 5); ctx.lineTo(20, 5); ctx.lineTo(20, 19)
                ctx.lineTo(9, 19); ctx.lineTo(3, 12); ctx.closePath()
                ctx.moveTo(12, 9); ctx.lineTo(17, 15)
                ctx.moveTo(17, 9); ctx.lineTo(12, 15)
                ctx.stroke()
            }
        }
        Accessible.name: text
        onClicked: {
            root.clear()
            root.clearedByAction()
            root.accepted()
            root.forceActiveFocus()
        }
    }
}
