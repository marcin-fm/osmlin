import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "saveRouteDialog"

    required property var planner
    required property var tracks
    signal routeSaved(string name)

    function openForName(name) {
        routeName.text = name
        showSavedRoute.checked = true
        saveRouteError.visible = false
        open()
    }

    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2,
                    Kirigami.Units.gridUnit * 22)
    modal: true
    title: qsTranslate("Main", "Save as GPX")
    standardButtons: QQC.Dialog.Cancel
    onOpened: {
        routeName.forceActiveFocus()
        routeName.selectAll()
    }

    contentItem: ColumnLayout {
        QQC.TextField {
            id: routeName
            objectName: "routeTrackName"
            Layout.fillWidth: true
            placeholderText: qsTranslate("Main", "Track name")
            Accessible.name: placeholderText
            onAccepted: saveRouteButton.clicked()
        }
        QQC.CheckBox {
            id: showSavedRoute
            objectName: "showSavedRoute"
            text: qsTranslate("Main", "Show on map")
        }
        Kirigami.InlineMessage {
            id: saveRouteError
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            text: dialog.tracks && dialog.tracks.error.length > 0
                ? dialog.tracks.error : qsTranslate("Main", "No calculated route is available.")
        }
        QQC.Button {
            id: saveRouteButton
            objectName: "saveRouteButton"
            Layout.alignment: Qt.AlignRight
            text: qsTranslate("Main", "Save")
            enabled: routeName.text.trim().length > 0
            onClicked: {
                if (enabled && dialog.planner.saveTrack(dialog.tracks, routeName.text, showSavedRoute.checked)) {
                    dialog.close()
                    dialog.routeSaved(routeName.text.trim())
                } else {
                    saveRouteError.visible = true
                }
            }
        }
    }
}
