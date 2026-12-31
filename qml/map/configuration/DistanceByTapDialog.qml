pragma Translator: "ConfigureMapPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import Osmlin

QQC.Dialog {
    id: dialog
    required property MapView mapView
    required property real dialogWidth
    objectName: "distanceByTapDialog"
    title: qsTr("Distance by tap")
    anchors.centerIn: QQC.Overlay.overlay
    width: dialog.dialogWidth
    modal: true
    standardButtons: QQC.Dialog.Close

    ColumnLayout {
        width: parent.width
        QQC.Switch {
            objectName: "showDistanceByTap"
            text: qsTr("Show distance by tap")
            checked: dialog.mapView.distanceByTap
            VerticalTouchSwipeGuard { id: distanceSwipe }
            onToggled: {
                if (distanceSwipe.swiped) {
                    checked = Qt.binding(() => dialog.mapView.distanceByTap)
                    return
                }
                dialog.mapView.distanceByTap = checked
            }
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Tap the map to measure from your location, or tap with two fingers to measure between them.")
        }
        QQC.ComboBox {
            objectName: "distanceByTapTextSize"
            Accessible.name: qsTr("Text size")
            enabled: dialog.mapView.distanceByTap
            model: [qsTr("Normal"), qsTr("Large")]
            currentIndex: dialog.mapView.distanceByTapLarge ? 1 : 0
            onActivated: index => dialog.mapView.distanceByTapLarge = index === 1
        }
    }
}
