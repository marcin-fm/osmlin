import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog

    required property var downloads
    property var presentations: []
    property double presentation: 0

    objectName: "duplicateMapDialog"
    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Kirigami.Units.gridUnit, Kirigami.Units.gridUnit * 22)
    modal: true
    title: qsTranslate("Main", "A map for this region is already installed")

    header: Kirigami.Heading {
        objectName: "duplicateMapHeading"
        text: dialog.title
        level: 2
        wrapMode: Text.Wrap
        padding: Kirigami.Units.gridUnit
        bottomPadding: 0
    }

    Connections {
        target: dialog.downloads
        function onDuplicateMapConfirmationRequested(value) {
            presentations = presentations.concat([value])
            if (!dialog.opened && presentations.length === 1) {
                presentation = value
                dialog.open()
            }
        }
    }

    onAccepted: dialog.downloads?.confirmDuplicateMap(presentation, true)
    onClosed: {
        dialog.downloads?.confirmDuplicateMap(presentation, false)
        presentations = presentations.slice(1)
        if (presentations.length) {
            presentation = presentations[0]
            open()
        }
    }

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
