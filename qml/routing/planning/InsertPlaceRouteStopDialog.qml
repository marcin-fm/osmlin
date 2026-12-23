pragma ComponentBehavior: Bound
pragma Translator: "PlacePanel"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "insertStopDialog"
    title: qsTr("Add destination")
    modal: true
    width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                    Kirigami.Units.gridUnit * 24)
    standardButtons: QQC.Dialog.Cancel

    property point selectedLocation
    signal positionRequested(point location, int position)

    function openFor(location: point) {
        selectedLocation = location
        open()
    }

    contentItem: ColumnLayout {
        QQC.Button {
            objectName: "insertFirstStop"
            text: qsTr("Add as first intermediate destination")
            onClicked: dialog.requestPosition(0)
        }
        QQC.Button {
            objectName: "insertLastStop"
            text: qsTr("Add as last intermediate destination")
            onClicked: dialog.requestPosition(1)
        }
        QQC.Button {
            objectName: "insertSubsequentDestination"
            text: qsTr("Keep and add destination")
            onClicked: dialog.requestPosition(2)
        }
    }

    function requestPosition(position: int) {
        positionRequested(selectedLocation, position)
        close()
    }
}
