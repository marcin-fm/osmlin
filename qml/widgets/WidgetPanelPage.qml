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
    property AverageSpeed averageSpeed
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

    Connections {
        target: page.profiles
        function onActiveChanged() {
            ++addDialog.navigationGeneration
            averageDialog.reject()
            addDialog.close()
        }
    }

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

    AverageSpeedSettingsDialog {
        id: averageDialog
        profiles: page.profiles
        averageSpeed: page.averageSpeed
        onOptionsApplied: (profile, generation) => {
            if (page.profiles.active !== profile || averageDialog.editGeneration !== generation
                    || averageDialog.editingToken !== page.profiles.activeToken())
                return
            if (!page.profiles.setWidgetPlacement("average_speed", page.selectedPanel))
                return
            if (page.profiles.active !== profile || averageDialog.editGeneration !== generation
                    || averageDialog.editingToken !== page.profiles.activeToken())
                return
            page.profiles.setWidgetVisible("average_speed", true)
            addDialog.close()
        }
    }

    QQC.Dialog {
        id: addDialog
        property string selectedCategory: ""
        property real parentContentY: 0
        property bool searching: false
        property int navigationGeneration: 0
        readonly property var eligible: page.profiles.widgets.filter(widget =>
            widget.placement !== undefined && !widget.enabled
            && WidgetPanels.available(widget.panel, page.recordingAvailable, page.vehicleMetricsAvailable,
                                      page.externalSensorsAvailable, page.developmentAvailable))
        readonly property var groups: WidgetPanels.catalogGroups()
        readonly property string query: catalogSearch.text.trim().toLocaleLowerCase()
        function catalogRows() {
            const rows = []
            if (selectedCategory.length) {
                const group = groups.find(g => g.key === selectedCategory)
                return group ? eligible.filter(w => group.ids.includes(w.id))
                    .sort((a, b) => a.label.localeCompare(b.label))
                    .map(w => ({kind: "widget", widget: w})) : []
            }
            for (const group of groups) {
                const members = eligible.filter(w => group.ids.includes(w.id))
                if (members.length && (!query.length || group.title.toLocaleLowerCase().includes(query)))
                    rows.push({kind: "group", group: group, count: members.length})
            }
            for (const widget of eligible) {
                const grouped = groups.some(g => g.ids.includes(widget.id))
                if ((searching || !grouped)
                        && (!query.length || widget.label.toLocaleLowerCase().includes(query)))
                    rows.push({kind: "widget", widget: widget})
            }
            return rows.sort((a, b) => (a.kind === "group" ? a.group.title : a.widget.label)
                .localeCompare(b.kind === "group" ? b.group.title : b.widget.label))
        }
        function returnToCatalog() {
            selectedCategory = ""
            const generation = ++navigationGeneration
            Qt.callLater(() => {
                if (!opened || selectedCategory.length || generation !== navigationGeneration)
                    return
                catalogList.forceLayout()
                catalogList.contentY = Math.max(catalogList.originY,
                    Math.min(parentContentY, catalogList.originY + Math.max(0, catalogList.contentHeight - catalogList.height)))
                if (searching)
                    catalogSearch.forceActiveFocus()
            })
        }
        function navigateBack() {
            if (selectedCategory.length) {
                returnToCatalog()
            } else if (searching) {
                catalogSearch.clear()
                searching = false
                catalogSearch.focus = false
            } else {
                close()
            }
        }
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
            ++navigationGeneration
            selectedCategory = ""
            searching = false
            catalogSearch.clear()
            catalogList.positionViewAtBeginning()
        }
        standardButtons: QQC.Dialog.Close
        contentItem: ColumnLayout {
            Keys.priority: Keys.BeforeItem
            Keys.onEscapePressed: event => {
                addDialog.navigateBack()
                event.accepted = true
            }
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
                    id: groupBack
                    objectName: "widgetCatalogGroupBack"
                    visible: addDialog.selectedCategory.length > 0 || addDialog.searching
                    icon.name: "go-previous"
                    Accessible.name: qsTr("All widget groups")
                    onClicked: addDialog.navigateBack()
                }
                QQC.TextField {
                    id: catalogSearch
                    objectName: "widgetCatalogSearch"
                    Layout.fillWidth: true
                    visible: !addDialog.selectedCategory.length
                    placeholderText: qsTr("Search widgets")
                    onActiveFocusChanged: if (activeFocus) addDialog.searching = true
                    onTextChanged: {
                        ++addDialog.navigationGeneration
                        catalogList.positionViewAtBeginning()
                    }
                }
                QQC.ToolButton {
                    objectName: "widgetCatalogClear"
                    visible: !addDialog.selectedCategory.length
                    icon.name: "edit-clear"
                    Accessible.name: qsTr("Clear search")
                    enabled: catalogSearch.length > 0
                    onClicked: catalogSearch.clear()
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: addDialog.selectedCategory.length > 0
                text: addDialog.groups.find(group => group.key === addDialog.selectedCategory)?.title ?? ""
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
                model: addDialog.catalogRows()
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    objectName: modelData.kind === "group" ? "widgetCatalogGroup-" + modelData.group.key
                                                          : "addPanelWidget-" + modelData.widget.id
                    text: modelData.kind === "group" ? qsTr("%1 (%2)").arg(modelData.group.title).arg(modelData.count)
                                                      : modelData.widget.label
                    onClicked: {
                        if (modelData.kind === "group") {
                            addDialog.parentContentY = catalogList.contentY
                            addDialog.selectedCategory = modelData.group.key
                            catalogList.positionViewAtBeginning()
                            groupBack.forceActiveFocus()
                        } else {
                        const id = modelData.widget.id
                        if (id === "average_speed") {
                            averageDialog.openFor(modelData.widget)
                        } else {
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
