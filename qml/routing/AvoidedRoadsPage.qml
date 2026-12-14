pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: roadsPage

    required property RoutePlanner planner
    required property bool compactLayout
    signal closeRequested()
    signal showPlaceRequested(point location)

    objectName: "avoidedRoadsPage"
    title: qsTranslate("Main", "Avoided roads")
    actions: Kirigami.Action {
        objectName: "closeAvoidedRoads"
        text: roadsPage.compactLayout
            ? qsTranslate("Main", "Back")
            : qsTranslate("Main", "Back to route options")
        icon.name: "go-previous"
        onTriggered: roadsPage.closeRequested()
    }

    ListView {
        model: roadsPage.planner.avoidedRoads
        header: QQC.Label {
            width: roadsPage.availableWidth
            padding: Kirigami.Units.smallSpacing
            wrapMode: Text.Wrap
            text: qsTranslate("Main", "Hold a point on the map and choose Avoid this road to exclude a specific road for this profile.")
        }
        delegate: RowLayout {
            id: roadRow
            required property var modelData
            required property int index
            width: ListView.view.width

            QQC.ItemDelegate {
                Layout.fillWidth: true
                text: roadRow.modelData.name
                onClicked: roadsPage.showPlaceRequested(roadRow.modelData.location)
            }
            QQC.ToolButton {
                objectName: "removeAvoidedRoad" + roadRow.index
                text: qsTranslate("Main", "Remove")
                icon.name: "list-remove"
                enabled: !roadsPage.planner.guiding && !roadsPage.planner.guidancePaused
                Accessible.name: qsTranslate("Main", "Stop avoiding %1").arg(roadRow.modelData.name)
                onClicked: roadsPage.planner.removeAvoidedRoad(roadRow.index)
            }
        }
    }
}
