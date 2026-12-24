pragma Translator: "MeasureRoutePanel"
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "measurementSegmentDialog"
    required property MeasureRoute editor
    required property real panelWidth
    readonly property int selectedPoint: editor.selectedIndex
    readonly property bool innerBoundary: editor.canEditPoint(selectedPoint, MeasureRoute.JoinSegments)

    signal segmentEdited

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(panelWidth - 16, Kirigami.Units.gridUnit * 22)
    title: qsTr("Edit segments")
    modal: true
    standardButtons: QQC.Dialog.Close

    contentItem: ColumnLayout {
        Repeater {
            model: [
                { id: "TrimBefore", operation: MeasureRoute.TrimBefore, label: qsTr("Trim before") },
                { id: "TrimAfter", operation: MeasureRoute.TrimAfter, label: qsTr("Trim after") },
                { id: "SplitBefore", operation: MeasureRoute.SplitBefore, label: qsTr("Split before") },
                { id: "SplitAfter", operation: MeasureRoute.SplitAfter, label: qsTr("Split after") },
                { id: "JoinSegments", operation: MeasureRoute.JoinSegments, label: qsTr("Join segments") },
                { id: "NewSegment", operation: MeasureRoute.NewSegment, label: qsTr("Add new segment") }
            ]
            QQC.ItemDelegate {
                required property var modelData
                objectName: "measurement" + modelData.id
                Layout.fillWidth: true
                visible: {
                    switch (modelData.operation) {
                    case MeasureRoute.TrimBefore:
                    case MeasureRoute.TrimAfter:
                        return true
                    case MeasureRoute.NewSegment:
                        return dialog.selectedPoint > 0
                            && dialog.selectedPoint === dialog.editor.points.length - 1
                    case MeasureRoute.JoinSegments:
                        return dialog.selectedPoint > 0
                            && dialog.selectedPoint < dialog.editor.points.length - 1
                            && dialog.innerBoundary
                    default:
                        return dialog.selectedPoint > 0
                            && dialog.selectedPoint < dialog.editor.points.length - 1
                            && !dialog.innerBoundary
                    }
                }
                enabled: dialog.editor.canEditPoint(dialog.selectedPoint, modelData.operation)
                text: modelData.label
                onClicked: {
                    if (dialog.editor.editPoint(dialog.editor.selectedIndex, modelData.operation)) {
                        dialog.segmentEdited()
                        dialog.close()
                    }
                }
            }
        }
    }
}
