pragma Translator: "MeasureRoutePanel"
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "measurementRoutingDialog"
    required property MeasureRoute editor
    required property real panelWidth

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(panelWidth - 16, Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, Math.max(0, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing))
    title: qsTr("Route between points")
    modal: true

    function openForCurrentState() {
        profile.currentIndex = profile.indexOfValue(editor.routingProfile)
        scope.currentIndex = editor.points.length > 1 ? 1 : 0
        open()
    }

    contentItem: QQC.ScrollView {
      clip: true
      contentWidth: availableWidth
      ColumnLayout {
        width: parent.width
        QQC.ComboBox {
            id: profile
            objectName: "measurementRouteProfile"
            Layout.fillWidth: true
            Accessible.name: qsTr("Routing profile")
            textRole: "name"
            valueRole: "id"
            model: [{ name: qsTr("Straight line"), id: "" }].concat(
                dialog.editor.routingProfiles.filter(profile => profile.offlineRouter))
        }
        QQC.ComboBox {
            id: scope
            objectName: "measurementRouteScope"
            Layout.fillWidth: true
            Accessible.name: qsTr("Apply to")
            textRole: "label"
            valueRole: "value"
            model: {
                const choices = [
                    { label: qsTr("New points"), value: MeasureRoute.NewPoints }
                ]
                if (dialog.editor.points.length > 1)
                    choices.push({ label: qsTr("Entire route"), value: MeasureRoute.EntireRoute })
                if (dialog.editor.pointRoutingRestricted)
                    return choices
                const hasIncomingLeg = dialog.editor.hasLegAt(dialog.editor.selectedIndex, true)
                const hasOutgoingLeg = dialog.editor.hasLegAt(dialog.editor.selectedIndex, false)
                if (hasIncomingLeg)
                    choices.push({ label: qsTr("Before selected point"), value: MeasureRoute.BeforePoint })
                if (hasOutgoingLeg)
                    choices.push({ label: qsTr("After selected point"), value: MeasureRoute.AfterPoint })
                if (hasIncomingLeg)
                    choices.push({ label: qsTr("Previous leg only"), value: MeasureRoute.IncomingLeg })
                if (hasOutgoingLeg)
                    choices.push({ label: qsTr("Next leg only"), value: MeasureRoute.OutgoingLeg })
                return choices
            }
        }
        QQC.Button {
            objectName: "recalculateMeasurementRoute"
            Layout.fillWidth: true
            text: qsTr("Recalculate route")
            enabled: dialog.editor.canRecalculate
            onClicked: {
                dialog.editor.recalculateAll()
                dialog.close()
            }
        }
      }
    }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "cancelMeasurementRouting"
            text: qsTr("Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
        QQC.Button {
            objectName: "applyMeasurementRouting"
            text: qsTr("Apply")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
            onClicked: {
                dialog.editor.setRoutingProfile(profile.currentValue, scope.currentValue)
                dialog.close()
            }
        }
    }
}
