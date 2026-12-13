import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog

    required property string message
    required property string cancelObjectName
    required property string confirmObjectName

    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    modal: true

    contentItem: QQC.Label {
        text: dialog.message
        wrapMode: Text.Wrap
    }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: dialog.cancelObjectName
            text: qsTranslate("Main", "Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
        QQC.Button {
            objectName: dialog.confirmObjectName
            text: qsTranslate("Main", "Download")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
        }
    }
}
