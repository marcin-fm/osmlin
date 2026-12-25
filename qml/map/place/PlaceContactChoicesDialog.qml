pragma Translator: "PlacePanel"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "poiContactChoices"
    title: qsTr("Choose contact")
    modal: true
    width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                    Kirigami.Units.gridUnit * 24)
    standardButtons: QQC.Dialog.Cancel

    property var choices: []

    function showChoices(items) {
        choices = items
        open()
    }

    contentItem: ColumnLayout {
        Repeater {
            model: dialog.choices
            delegate: QQC.Button {
                required property var modelData
                Layout.fillWidth: true
                text: modelData.text
                enabled: (modelData.url ?? "").length > 0
                onClicked: {
                    dialog.close()
                    Qt.openUrlExternally(modelData.url)
                }
            }
        }
    }
}
