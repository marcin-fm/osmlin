pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: chooser
    objectName: "routePointChooser"

    property string pointType: "stop"
    property bool fromPlanner: false
    signal searchRequested(bool address)

    parent: QQC.Overlay.overlay
    x: 0
    y: parent.height - height
    width: parent.width
    margins: 0
    padding: Kirigami.Units.largeSpacing
    modal: true
    closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
    standardButtons: QQC.Dialog.Close
    title: pointType === "start" ? qsTr("Change start")
        : pointType === "destination" ? qsTr("Change destination") : qsTr("Add stop")

    contentItem: RowLayout {
        QQC.Button {
            objectName: "routePointSearch"
            Layout.fillWidth: true
            text: qsTr("Search")
            icon.name: "search"
            onClicked: {
                chooser.close()
                chooser.searchRequested(false)
            }
        }
        QQC.Button {
            objectName: "routePointAddress"
            Layout.fillWidth: true
            text: qsTr("Address")
            icon.name: "find-location"
            onClicked: {
                chooser.close()
                chooser.searchRequested(true)
            }
        }
    }
}
