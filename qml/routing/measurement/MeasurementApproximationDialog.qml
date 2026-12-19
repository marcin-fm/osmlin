pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "measurementApproximationDialog"

    required property MeasureRoute editor

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(parent.width - 16, Kirigami.Units.gridUnit * 22)
    title: qsTr("Approximate track")
    modal: true
    closePolicy: QQC.Popup.CloseOnEscape

    property bool pendingCalculation: false

    onOpened: recalculate()
    onClosed: {
        pendingCalculation = false
        editor.cancelApproximation()
    }

    function openForCurrentProfile() {
        const index = approximationProfile.indexOfValue(editor.routingProfile)
        approximationProfile.currentIndex = index >= 0 ? index : approximationProfile.indexOfValue("car")
        approximationDistance.value = 50
        open()
    }

    function recalculate() {
        if (!opened || approximationProfile.count === 0)
            return
        pendingCalculation = true
        editor.cancelApproximation()
        if (!editor.approximating) {
            pendingCalculation = false
            editor.previewApproximation(approximationProfile.currentValue, approximationDistance.value)
        }
    }

    Connections {
        target: dialog.editor
        function onChanged() {
            if (dialog.opened && dialog.pendingCalculation && !dialog.editor.approximating) {
                dialog.pendingCalculation = false
                dialog.editor.previewApproximation(approximationProfile.currentValue, approximationDistance.value)
            }
        }
    }

    contentItem: ColumnLayout {
        QQC.ComboBox {
            id: approximationProfile
            objectName: "approximationProfile"
            Layout.fillWidth: true
            Accessible.name: qsTr("Routing profile")
            textRole: "name"
            valueRole: "id"
            model: dialog.editor.routingProfiles.filter(profile => profile.offlineRouter)
            onActivated: dialog.recalculate()
        }
        QQC.Label { text: qsTr("Threshold distance: %1 m").arg(approximationDistance.value) }
        QQC.Slider {
            id: approximationDistance
            objectName: "approximationDistance"
            Layout.fillWidth: true
            Accessible.name: qsTr("Threshold distance (m)")
            from: 0
            to: 100
            stepSize: 5
            snapMode: QQC.Slider.SnapAlways
            value: 50
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) {
                    increase()
                } else if (event.key === Qt.Key_Minus) {
                    decrease()
                } else {
                    return
                }
                event.accepted = true
                dialog.recalculate()
            }
            onMoved: if (!pressed) dialog.recalculate()
            onPressedChanged: if (!pressed) dialog.recalculate()
        }
        QQC.ProgressBar {
            objectName: "approximationProgress"
            Layout.fillWidth: true
            visible: dialog.editor.approximating
            value: dialog.editor.approximationProgress
        }
        QQC.Label {
            objectName: "approximationStatus"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.editor.approximating ? qsTr("Calculating…") : dialog.editor.approximationError
        }
        RowLayout {
            QQC.Button {
                objectName: "cancelApproximation"
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }
            QQC.Button {
                objectName: "applyApproximation"
                text: qsTr("Apply")
                enabled: !dialog.editor.approximating && dialog.editor.approximationPreview
                onClicked: {
                    if (dialog.editor.applyApproximation())
                        dialog.close()
                }
            }
        }
    }
}
