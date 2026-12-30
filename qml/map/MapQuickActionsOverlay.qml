pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.ToolButton {
    id: quickActionsButton

    required property var profiles
    required property var pluginPackages
    required property Item overlayParent
    required property real mapWidth
    required property var actionName
    required property var actionEnabled

    signal actionSelected(var type, var confirmStop, var manualLocation, var simulation)
    signal addActionRequested()

    objectName: "quickActionsButton"
    readonly property bool available: (profiles?.quickActionsEnabled ?? false)
        || (pluginPackages?.quickActions.length ?? 0) > 0
    readonly property var actions: (profiles?.quickActionsEnabled ? profiles.quickActions : [])
        .map(id => ({key: id, type: id, name: ""})).concat(pluginPackages?.quickActions ?? [])
    visible: available
    Layout.fillWidth: true
    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
    text: "⋯"
    Accessible.name: qsTranslate("Main", "Quick actions")
    onClicked: {
        if (quickActionsMenu.opened) {
            quickActionsMenu.visible = false
        } else {
            quickActionsMenu.anchorPosition = quickActionsButton.mapToItem(
                overlayParent, quickActionsButton.width, 0)
            quickActionsMenu.visible = true
            quickActionsMenu.forceActiveFocus()
        }
    }

    Rectangle {
        id: quickActionsMenu
        objectName: "quickActionsMenu"
        parent: quickActionsButton.overlayParent
        property point anchorPosition
        readonly property bool opened: visible
        readonly property Item contentItem: actionList
        visible: false
        z: 100
        x: Math.max(0, anchorPosition.x - width)
        y: Math.max(0, anchorPosition.y - height)
        width: Math.min(quickActionsButton.mapWidth, Kirigami.Units.gridUnit * 13)
        height: Math.min(actionList.implicitHeight, Math.max(anchorPosition.y, width))
        color: Kirigami.Theme.backgroundColor
        border.color: Kirigami.Theme.disabledTextColor
        radius: Kirigami.Units.cornerRadius
        Keys.onEscapePressed: visible = false

        QQC.ScrollView {
            objectName: "quickActionsScroll"
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth
            Column {
                id: actionList
                width: parent.width
                Repeater {
                    model: quickActionsButton.actions
                    delegate: QQC.ItemDelegate {
                        required property var modelData
                        width: actionList.width
                        objectName: "quickActionRun-" + modelData.key
                        text: modelData.name || quickActionsButton.actionName(modelData.type)
                        enabled: quickActionsButton.actionEnabled(modelData.type)
                        onClicked: {
                            quickActionsMenu.visible = false
                            quickActionsButton.actionSelected(modelData.type, modelData.confirmStop,
                                                              modelData.manualLocation, modelData.simulation)
                        }
                    }
                }
                QQC.ItemDelegate {
                    objectName: "quickActionAddFirst"
                    width: actionList.width
                    visible: quickActionsButton.actions.length === 0
                    text: qsTranslate("Main", "Add action")
                    onClicked: {
                        quickActionsMenu.visible = false
                        quickActionsButton.addActionRequested()
                    }
                }
            }
        }
    }
}
