pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "WidgetPanels.js" as WidgetPanels

Kirigami.ScrollablePage {
    id: page
    objectName: "widgetPanelPage"
    required property ApplicationProfiles profiles
    required property string initialPanel
    required property string layout
    property string selectedPanel: initialPanel
    readonly property var panels: WidgetPanels.panels()
    // The catalog is an explicit dependency so compiled QML reevaluates after edits.
    readonly property var orderedWidgets: ordered(profiles.widgets, layout)
    signal closeRequested

    function ordered(catalog, orientation) {
        return catalog.length ? profiles.widgetsForLayout(orientation) : []
    }

    title: panels.find(panel => panel.id === selectedPanel)?.title ?? qsTr("Widgets")
    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    QQC.Dialog {
        id: addDialog
        objectName: "addPanelWidgetDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        height: Math.min(parent.height - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 30)
        title: qsTr("Add widget")
        modal: true
        standardButtons: QQC.Dialog.Close
        contentItem: ListView {
            clip: true
            model: page.profiles.widgets.filter(widget => widget.placement !== undefined && !widget.enabled)
            delegate: QQC.ItemDelegate {
                required property var modelData
                width: ListView.view.width
                text: modelData.label
                objectName: "addPanelWidget-" + modelData.id
                onClicked: {
                    page.profiles.setWidgetPlacement(modelData.id, page.selectedPanel)
                    page.profiles.setWidgetVisible(modelData.id, true)
                    addDialog.close()
                }
            }
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
        }
    }

    ColumnLayout {
        width: page.availableWidth
        QQC.TabBar {
            Layout.fillWidth: true
            currentIndex: page.panels.findIndex(panel => panel.id === page.selectedPanel)
            Repeater {
                model: page.panels
                QQC.TabButton {
                    required property var modelData
                    text: modelData.title
                    objectName: "panelEditorTab-" + modelData.id
                    onClicked: page.selectedPanel = modelData.id
                }
            }
        }
        Kirigami.Heading {
            level: 2
            text: qsTr("Page 1")
        }
        Repeater {
            model: page.orderedWidgets.filter(widget => widget.enabled && widget.placement === page.selectedPanel)
            RowLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                QQC.Label {
                    Layout.fillWidth: true
                    text: parent.modelData.label
                    wrapMode: Text.Wrap
                }
                QQC.ToolButton {
                    objectName: "panelEditorMoveUp-" + parent.modelData.id
                    icon.name: "go-up"
                    Accessible.name: qsTr("Move %1 up").arg(parent.modelData.label)
                    enabled: parent.index > 0
                    onClicked: page.profiles.moveWidgetInPanel(parent.modelData.id, -1, page.layout)
                }
                QQC.ToolButton {
                    objectName: "panelEditorMoveDown-" + parent.modelData.id
                    icon.name: "go-down"
                    Accessible.name: qsTr("Move %1 down").arg(parent.modelData.label)
                    onClicked: page.profiles.moveWidgetInPanel(parent.modelData.id, 1, page.layout)
                }
            }
        }
        QQC.Button {
            objectName: "addPanelWidget"
            text: qsTr("Add widget")
            icon.name: "list-add"
            onClicked: addDialog.open()
        }
    }
}
