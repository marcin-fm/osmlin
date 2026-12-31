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
    property bool recordingAvailable: false
    property bool vehicleMetricsAvailable: false
    property bool externalSensorsAvailable: false
    property bool developmentAvailable: false
    property string selectedPanel: initialPanel
    readonly property var activeProfile: profiles.profiles.find(profile => profile.id === profiles.active)
    readonly property var panels: WidgetPanels.panels()
    // The catalog is an explicit dependency so compiled QML reevaluates after edits.
    readonly property var orderedWidgets: ordered(profiles.widgets, layout)
    readonly property var visibleWidgets: orderedWidgets.filter(widget => widget.enabled && widget.placement === selectedPanel)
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
    header: QQC.Button {
        objectName: "widgetPanelProfile"
        text: qsTr("Profile: %1").arg(page.activeProfile?.label ?? "")
        Accessible.name: text
        onClicked: profileNameDialog.open()
        contentItem: QQC.Label {
            text: parent.text
            elide: Text.ElideMiddle
        }
    }

    QQC.Dialog {
        id: profileNameDialog
        objectName: "widgetProfileNameDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        title: qsTr("Profile")
        modal: true
        standardButtons: QQC.Dialog.Close
        contentItem: QQC.Label {
            objectName: "widgetProfileFullName"
            text: page.activeProfile?.label ?? ""
            wrapMode: Text.Wrap
        }
    }

    QQC.Dialog {
        id: addDialog
        property string selectedCategory: ""
        objectName: "addPanelWidgetDialog"
        parent: QQC.Overlay.overlay
        margins: Kirigami.Units.largeSpacing
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        width: Math.max(0, Math.min(parent.width - 2 * margins, Kirigami.Units.gridUnit * 24))
        height: Math.max(0, Math.min(parent.height - 2 * margins, Kirigami.Units.gridUnit * 30))
        title: qsTr("Add widget — %1").arg(page.title)
        modal: true
        onAboutToShow: {
            selectedCategory = ""
            catalogSearch.clear()
            catalogList.positionViewAtBeginning()
        }
        standardButtons: QQC.Dialog.Close
        contentItem: ColumnLayout {
            QQC.Button {
                objectName: "widgetCatalogProfile"
                Layout.fillWidth: true
                text: qsTr("Profile: %1").arg(page.activeProfile?.label ?? "")
                Accessible.name: text
                onClicked: profileNameDialog.open()
                contentItem: QQC.Label {
                    text: parent.text
                    elide: Text.ElideMiddle
                }
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.ToolButton {
                    objectName: "widgetCatalogGroupBack"
                    visible: addDialog.selectedCategory.length > 0
                    icon.name: "go-previous"
                    Accessible.name: qsTr("All widget groups")
                    onClicked: {
                        addDialog.selectedCategory = ""
                        catalogList.positionViewAtBeginning()
                    }
                }
                QQC.TextField {
                    id: catalogSearch
                    objectName: "widgetCatalogSearch"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search widgets")
                    onTextChanged: catalogList.positionViewAtBeginning()
                }
                QQC.ToolButton {
                    objectName: "widgetCatalogClear"
                    icon.name: "edit-clear"
                    Accessible.name: qsTr("Clear search")
                    enabled: catalogSearch.length > 0
                    onClicked: catalogSearch.clear()
                }
            }
            QQC.Label {
                objectName: "widgetCatalogEmpty"
                Layout.fillWidth: true
                visible: catalogList.count === 0
                text: catalogSearch.text.trim().length ? qsTr("No matching widgets") : qsTr("No widgets available")
                wrapMode: Text.Wrap
            }
            ListView {
                id: catalogList
                objectName: "widgetCatalogList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: WidgetPanels.categories().map(category => ({
                    key: category.key, title: category.title,
                    matches: page.profiles.widgets.filter(widget =>
                        widget.panel === category.key && widget.placement !== undefined && !widget.enabled
                        && WidgetPanels.available(widget.panel, page.recordingAvailable, page.vehicleMetricsAvailable,
                                                  page.externalSensorsAvailable, page.developmentAvailable)
                        && (!catalogSearch.text.trim().length
                            || widget.label.toLocaleLowerCase().includes(catalogSearch.text.trim().toLocaleLowerCase())
                            || category.title.toLocaleLowerCase().includes(catalogSearch.text.trim().toLocaleLowerCase())))
                })).filter(category => category.matches.length
                    && (!addDialog.selectedCategory.length || category.key === addDialog.selectedCategory))
                delegate: Column {
                    required property var modelData
                    width: ListView.view.width
                    QQC.ItemDelegate {
                        objectName: "widgetCatalogGroup-" + parent.modelData.key
                        width: parent.width
                        text: parent.modelData.title
                        onClicked: {
                            addDialog.selectedCategory = parent.modelData.key
                            catalogList.positionViewAtBeginning()
                        }
                    }
                    Repeater {
                        model: parent.modelData.matches
                        QQC.ItemDelegate {
                            required property var modelData
                            width: parent ? parent.width : 0
                            text: modelData.label
                            objectName: "addPanelWidget-" + modelData.id
                            onClicked: {
                                const id = modelData.id
                                page.profiles.setWidgetPlacement(id, page.selectedPanel)
                                page.profiles.setWidgetVisible(id, true)
                                addDialog.close()
                            }
                        }
                    }
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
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
                    icon.name: modelData.id === "left" ? "go-previous"
                             : modelData.id === "right" ? "go-next"
                             : modelData.id === "top" ? "go-up" : "go-down"
                    Accessible.name: modelData.title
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
            model: page.visibleWidgets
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
                    onClicked: page.profiles.moveVisibleWidgetInPanel(parent.modelData.id, -1, page.layout)
                }
                QQC.ToolButton {
                    objectName: "panelEditorMoveDown-" + parent.modelData.id
                    icon.name: "go-down"
                    Accessible.name: qsTr("Move %1 down").arg(parent.modelData.label)
                    enabled: parent.index + 1 < page.visibleWidgets.length
                    onClicked: page.profiles.moveVisibleWidgetInPanel(parent.modelData.id, 1, page.layout)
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
