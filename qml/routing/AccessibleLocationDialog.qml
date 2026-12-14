import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "accessibleLocationDialog"

    signal showPositionRequested()
    signal showDetailsRequested()

    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 20)
    modal: true
    title: qsTranslate("Main", "My location")
    onOpened: showPosition.forceActiveFocus(Qt.PopupFocusReason)

    contentItem: ColumnLayout {
        QQC.Button {
            id: showPosition
            objectName: "accessibleShowPosition"
            Layout.fillWidth: true
            text: qsTranslate("Main", "Show your position")
            Accessible.name: text
            onClicked: {
                dialog.close()
                dialog.showPositionRequested()
            }
        }
        QQC.Button {
            objectName: "accessibleShowLocationDetails"
            Layout.fillWidth: true
            text: qsTranslate("Main", "Show details")
            Accessible.name: text
            onClicked: {
                dialog.close()
                dialog.showDetailsRequested()
            }
        }
    }
}
