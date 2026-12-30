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
        icon.source: Qt.resolvedUrl(root.LayoutMirroring.enabled ? "clear-text-rtl.svg" : "clear-text.svg")
        Accessible.name: text
        onClicked: {
            root.clear()
            root.clearedByAction()
            root.accepted()
            root.forceActiveFocus()
        }
    }
}
