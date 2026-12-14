import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog

    required property var downloads

    objectName: "duplicateMapDialog"
    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    modal: true
    title: qsTranslate("Main", "A map for this region is already installed")

    Connections {
        target: dialog.downloads
        function onDuplicateMapConfirmationRequested() { dialog.open() }
    }

    onAccepted: dialog.downloads?.confirmDuplicateMap(true)
    onClosed: dialog.downloads?.confirmDuplicateMap(false)

    contentItem: QQC.Label {
        text: qsTranslate("Main", "A standard or roads-only map for this region is already installed. Downloading this map will keep both.")
        wrapMode: Text.Wrap
    }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "cancelDuplicateMap"
            text: qsTranslate("Main", "Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
        QQC.Button {
            objectName: "keepBothMaps"
            text: qsTranslate("Main", "Keep both")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
        }
    }
}
